//
//  memory.c
//  os-sim
//
//  DEMAND PAGING (talep üzerine sayfalama)
//  İşlem oluşturulunca sayfaları sadece "geçerli" (valid) diye işaretlenir,
//  belleğe HİÇBİR ŞEY yüklenmez. Bir sayfaya ilk kez erişildiğinde PAGE FAULT olur
//  ve sayfa ancak o zaman bir çerçeveye yüklenir. Böylece hiç kullanılmayan
//  sayfalar boşuna bellek işgal etmez.
//
//  SAYFA DEĞİŞTİRME
//  Boş çerçeve kalmadıysa, mevcut sayfalardan biri "kurban" seçilip atılır.
//  Kurbanın üstüne yazılmışsa (dirty) içeriği önce SWAP alanına (diske) kaydedilir,
//  ki tekrar lazım olunca oradan geri okunabilsin.
//

#include <stdio.h>
#include <stdlib.h>   // calloc, free
#include <string.h>   // memset, memcpy
#include "memory.h"

/* ========================== FİZİKSEL BELLEK ========================== */

// Bir çerçevenin (fiziksel bellekteki 4 KB'lık yerin) kim tarafından kullanıldığı.
// Buna "çerçeve tablosu" (frame table) denir; işletim sisteminde tek bir tane vardır.
typedef struct {
    int      used;        // 1 = dolu
    int      pid;         // hangi işlemin sayfası duruyor
    uint32_t vpn;         // o işlemin hangi sanal sayfası
    long     load_time;   // ne zaman yüklendi   (FIFO bunu kullanır)
    long     last_used;   // en son ne zaman erişildi (LRU bunu kullanır)
} Frame;

static uint8_t phys_mem[NUM_FRAMES * PAGE_SIZE];   // gerçek bayt'lar burada (64 KB)
static Frame   frames[NUM_FRAMES];

// Swap alanı: diskte, bellekten atılan sayfaların saklandığı yer
static uint8_t swap_area[SWAP_SLOTS][PAGE_SIZE];
static int     swap_used[SWAP_SLOTS];

static ReplaceAlgo algo = ALGO_FIFO;

// access_clock her bellek erişiminde 1 artar. "Zaman" yerine bunu kullanıyoruz,
// çünkü aynı tick içinde birden çok erişim olabilir ve LRU'nun sırayı bilmesi gerekir.
static long access_clock   = 0;
static long stat_accesses  = 0;
static long stat_faults    = 0;
static long stat_evictions = 0;

void mem_init(void) {
    memset(frames, 0, sizeof frames);
    memset(swap_used, 0, sizeof swap_used);
}

void mem_set_algo(ReplaceAlgo a) { algo = a; }
const char *mem_algo_name(void)  { return algo == ALGO_FIFO ? "FIFO" : "LRU"; }

void mem_get_stats(long *accesses, long *faults, long *evictions) {
    *accesses  = stat_accesses;
    *faults    = stat_faults;
    *evictions = stat_evictions;
}

/* ========================= SAYFA TABLOSU İŞLEMLERİ ========================= */

// Bir sanal adresin sayfa tablosu satırını (PTE) bulur.
// create = 1 ise ve o bölgenin sayfa tablosu yoksa, yenisini oluşturur.
static PageTableEntry *lookup_pte(PageDirectory *pd, uint32_t vaddr, int create) {
    if (pd == NULL) return NULL;

    // 1. seviye: sayfa dizininden doğru sayfa tablosunu bul
    PageTable *pt = pd->tables[DIR_INDEX(vaddr)];

    if (pt == NULL) {
        if (!create) return NULL;   // bu 4 MB'lık bölgede hiç sayfa yok
        // calloc: belleği ayırır VE sıfırlar (malloc sadece ayırır)
        pt = calloc(1, sizeof(PageTable));
        if (pt == NULL) return NULL;
        for (int i = 0; i < ENTRIES; i++) pt->entries[i].swap_slot = -1;  // 0 geçerli bir yuva, -1 = yok
        pd->tables[DIR_INDEX(vaddr)] = pt;
    }

    // 2. seviye: sayfa tablosundan doğru satırı döndür
    return &pt->entries[TABLE_INDEX(vaddr)];
}

// vaddr'dan başlayarak n sayfayı işlemin adres alanına ekler (sadece işaretler, yüklemez)
static int map_pages(PCB *p, uint32_t vaddr, int n) {
    for (int i = 0; i < n; i++) {
        PageTableEntry *e = lookup_pte(p->pgdir, vaddr + (uint32_t)i * PAGE_SIZE, 1);
        if (e == NULL) return 0;
        e->valid     = 1;
        e->present   = 0;    // henüz bellekte değil → ilk erişimde page fault
        e->frame     = -1;
        e->dirty     = 0;
        e->swap_slot = -1;
    }
    return 1;
}

// Tek bir sayfayı adres alanından çıkarır; tuttuğu çerçeveyi ve swap yuvasını boşaltır
static void unmap_page(PCB *p, uint32_t vaddr) {
    PageTableEntry *e = lookup_pte(p->pgdir, vaddr, 0);
    if (e == NULL || !e->valid) return;
    if (e->present)         frames[e->frame].used = 0;
    if (e->swap_slot >= 0)  swap_used[e->swap_slot] = 0;
    e->valid = e->present = e->dirty = 0;
    e->frame = -1;
    e->swap_slot = -1;
}

/* ========================== İŞLEM YAŞAM DÖNGÜSÜ ========================== */

int mem_setup_process(PCB *p) {
    p->pgdir = calloc(1, sizeof(PageDirectory));   // 1024 işaretçi, hepsi NULL
    if (p->pgdir == NULL) return 0;

    // Kod bölgesini ayır: CODE_BASE'den itibaren code_pages kadar sayfa
    if (!map_pages(p, CODE_BASE, p->code_pages)) {
        mem_release_process(p);
        return 0;
    }
    return 1;
}

void mem_release_process(PCB *p) {
    if (p->pgdir == NULL) return;

    // Bütün sayfa tablolarını gez: dolu çerçeveleri ve swap yuvalarını boşalt
    for (int d = 0; d < ENTRIES; d++) {
        PageTable *pt = p->pgdir->tables[d];
        if (pt == NULL) continue;
        for (int t = 0; t < ENTRIES; t++) {
            PageTableEntry *e = &pt->entries[t];
            if (!e->valid) continue;
            if (e->present)        frames[e->frame].used = 0;
            if (e->swap_slot >= 0) swap_used[e->swap_slot] = 0;
        }
        free(pt);   // calloc ile aldığımızı free ile geri veriyoruz
    }
    free(p->pgdir);
    p->pgdir = NULL;
}

/* ============================ ÇERÇEVE YÖNETİMİ ============================ */

static int find_free_frame(void) {
    for (int f = 0; f < NUM_FRAMES; f++) {
        if (!frames[f].used) return f;
    }
    return -1;
}

static int alloc_swap_slot(void) {
    for (int s = 0; s < SWAP_SLOTS; s++) {
        if (!swap_used[s]) { swap_used[s] = 1; return s; }
    }
    return -1;
}

// Bellek doluyken hangi çerçevenin boşaltılacağını seçer
static int choose_victim(void) {
    int  victim = -1;
    long best   = 0;
    for (int f = 0; f < NUM_FRAMES; f++) {
        if (!frames[f].used) continue;
        // FIFO: en küçük load_time  = en eski gelen
        // LRU : en küçük last_used  = en uzun süredir dokunulmayan
        long key = (algo == ALGO_FIFO) ? frames[f].load_time : frames[f].last_used;
        if (victim == -1 || key < best) {
            victim = f;
            best   = key;
        }
    }
    return victim;
}

// f numaralı çerçevedeki sayfayı bellekten atar
static int evict(int f) {
    Frame *fr    = &frames[f];
    PCB   *owner = proc_find(fr->pid);
    PageTableEntry *e = owner ? lookup_pte(owner->pgdir, fr->vpn << 12, 0) : NULL;

    if (e != NULL) {
        if (e->dirty) {
            // Üstüne yazılmış: içerik kaybolmasın diye swap'a kaydet.
            // Daha önce swap'ta yeri varsa aynı yere yaz, yoksa yeni yuva al.
            if (e->swap_slot < 0) {
                e->swap_slot = alloc_swap_slot();
                if (e->swap_slot < 0) {
                    printf("        -> HATA: swap alanı dolu!\n");
                    return 0;
                }
            }
            memcpy(swap_area[e->swap_slot], &phys_mem[f * PAGE_SIZE], PAGE_SIZE);
        }
        // Temiz (dirty=0) sayfayı kaydetmeye gerek yok: ya hiç yazılmadı (içi sıfır)
        // ya da swap'taki kopyası zaten güncel.
        printf("        -> çerçeve %d boşaltıldı (%s): P%d işleminin 0x%05X sayfası atıldı%s\n",
               f, mem_algo_name(), fr->pid, fr->vpn, e->dirty ? ", swap'a yazıldı" : "");
        e->present = 0;
        e->frame   = -1;
        e->dirty   = 0;
    }

    fr->used = 0;
    stat_evictions++;
    return 1;
}

// PAGE FAULT işleyicisi: sayfayı bir çerçeveye yükler
static int load_page(PCB *p, PageTableEntry *e, uint32_t vaddr) {
    int f = find_free_frame();
    if (f < 0) {                 // boş çerçeve yok → birini kurban et
        f = choose_victim();
        if (f < 0 || !evict(f)) return 0;
    }

    uint8_t *dst = &phys_mem[f * PAGE_SIZE];
    if (e->swap_slot >= 0)
        memcpy(dst, swap_area[e->swap_slot], PAGE_SIZE);   // swap'tan geri oku
    else
        memset(dst, 0, PAGE_SIZE);                         // ilk kez: sıfırlarla doldur

    frames[f].used      = 1;
    frames[f].pid       = p->pid;
    frames[f].vpn       = VPN(vaddr);
    frames[f].load_time = access_clock;
    frames[f].last_used = access_clock;

    e->present = 1;
    e->frame   = f;
    e->dirty   = 0;
    return 1;
}

/* ============================== ERİŞİM ============================== */

// Bütün bellek erişimlerinin geçtiği tek kapı. Gerçek bilgisayarda bunu
// donanım (MMU = Memory Management Unit) yapar; page fault'u işletim sistemi yakalar.
MemResult mem_access(PCB *p, uint32_t vaddr, int is_write, uint32_t *paddr) {
    access_clock++;
    stat_accesses++;

    PageTableEntry *e = lookup_pte(p->pgdir, vaddr, 0);
    if (e == NULL || !e->valid) return MEM_SEGFAULT;   // işleme ait olmayan adres

    MemResult result = MEM_OK;
    if (!e->present) {
        stat_faults++;
        p->page_faults++;
        if (!load_page(p, e, vaddr)) return MEM_NO_MEMORY;
        result = MEM_PAGE_FAULT;
    }

    frames[e->frame].last_used = access_clock;   // LRU için "şimdi kullanıldı"
    if (is_write) e->dirty = 1;                  // yazıldı → atılırken swap'a kaydedilecek

    // Fiziksel adres = çerçeve numarası x sayfa boyutu + offset
    if (paddr) *paddr = (uint32_t)e->frame * PAGE_SIZE + PAGE_OFFSET(vaddr);
    return result;
}

MemResult mem_read(PCB *p, uint32_t vaddr, uint8_t *out) {
    uint32_t pa;
    MemResult r = mem_access(p, vaddr, 0, &pa);
    if (r == MEM_OK || r == MEM_PAGE_FAULT) *out = phys_mem[pa];
    return r;
}

MemResult mem_write(PCB *p, uint32_t vaddr, uint8_t value) {
    uint32_t pa;
    MemResult r = mem_access(p, vaddr, 1, &pa);
    if (r == MEM_OK || r == MEM_PAGE_FAULT) phys_mem[pa] = value;
    return r;
}

/* =========================== ALLOC / FREE =========================== */

uint32_t mem_alloc(PCB *p, uint32_t bytes) {
    if (bytes == 0) return 0;

    // Kaç sayfa lazım? Yukarı yuvarlama hilesi: (bytes + 4095) / 4096
    // Örn. 5000 bayt → 2 sayfa. Sayfanın bir kısmı boş kalır (iç parçalanma).
    uint32_t pages = (bytes + PAGE_SIZE - 1) / PAGE_SIZE;
    if (pages > MAX_ALLOC_PAGES) {
        printf("Hata: tek seferde en fazla %d sayfa (%u bayt) ayrılabilir.\n",
               MAX_ALLOC_PAGES, MAX_ALLOC_PAGES * PAGE_SIZE);
        return 0;
    }

    int slot = -1;
    for (int i = 0; i < MAX_ALLOCS; i++) {
        if (p->allocs[i].pages == 0) { slot = i; break; }
    }
    if (slot < 0) {
        printf("Hata: P%d en fazla %d ayrı blok tutabilir.\n", p->pid, MAX_ALLOCS);
        return 0;
    }

    uint32_t vaddr = p->heap_next;
    if (!map_pages(p, vaddr, (int)pages)) return 0;

    p->allocs[slot].vaddr = vaddr;
    p->allocs[slot].pages = (int)pages;
    p->heap_next += pages * PAGE_SIZE;   // bir sonraki alloc bunun hemen arkasından başlar
    return vaddr;
}

int mem_free(PCB *p, uint32_t vaddr) {
    for (int i = 0; i < MAX_ALLOCS; i++) {
        Allocation *a = &p->allocs[i];
        if (a->pages > 0 && a->vaddr == vaddr) {
            for (int k = 0; k < a->pages; k++)
                unmap_page(p, vaddr + (uint32_t)k * PAGE_SIZE);
            a->pages = 0;
            return 1;
        }
    }
    return 0;   // bu adresle başlayan bir blok yok
}

/* ============================== YAZDIRMA ============================== */

void mem_translate_verbose(PCB *p, uint32_t vaddr) {
    // Bu fonksiyon SADECE gösterir; hiçbir şeyi değiştirmez (page fault tetiklemez).
    printf("Sanal adres 0x%08X  (P%d)\n", vaddr, p->pid);
    printf("  dizin indeksi  (bit 31-22) = %u\n", DIR_INDEX(vaddr));
    printf("  tablo indeksi  (bit 21-12) = %u\n", TABLE_INDEX(vaddr));
    printf("  offset         (bit 11-0)  = 0x%03X (%u)\n", PAGE_OFFSET(vaddr), PAGE_OFFSET(vaddr));

    PageTable *pt = p->pgdir ? p->pgdir->tables[DIR_INDEX(vaddr)] : NULL;
    if (pt == NULL) {
        printf("  -> sayfa dizini[%u] boş: bu bölgede sayfa tablosu yok → GEÇERSİZ ADRES (segfault)\n",
               DIR_INDEX(vaddr));
        return;
    }
    printf("  -> sayfa dizini[%u] bir sayfa tablosunu gösteriyor\n", DIR_INDEX(vaddr));

    PageTableEntry *e = &pt->entries[TABLE_INDEX(vaddr)];
    if (!e->valid) {
        printf("  -> sayfa tablosu[%u] geçersiz → işleme ait değil (segfault)\n", TABLE_INDEX(vaddr));
        return;
    }
    if (!e->present) {
        printf("  -> sayfa tablosu[%u]: sayfa bellekte DEĞİL → erişilirse PAGE FAULT olur (%s)\n",
               TABLE_INDEX(vaddr), e->swap_slot >= 0 ? "swap'tan okunacak" : "ilk kez yüklenecek");
        return;
    }
    uint32_t pa = (uint32_t)e->frame * PAGE_SIZE + PAGE_OFFSET(vaddr);
    printf("  -> sayfa tablosu[%u]: çerçeve %d (bellekte%s)\n",
           TABLE_INDEX(vaddr), e->frame, e->dirty ? ", dirty" : "");
    printf("  Fiziksel adres = %d x %u + 0x%03X = 0x%08X\n",
           e->frame, PAGE_SIZE, PAGE_OFFSET(vaddr), pa);
}

void mem_print_frames(void) {
    int used = 0;
    printf("Fiziksel bellek: %d çerçeve x %u bayt = %u KB   algoritma: %s\n",
           NUM_FRAMES, PAGE_SIZE, NUM_FRAMES * PAGE_SIZE / 1024, mem_algo_name());
    printf("%-7s %-6s %-12s %-9s %-9s\n", "ÇERÇEVE", "SAHİP", "SANAL SAYFA", "YÜKLENME", "SON ERİŞİM");
    for (int f = 0; f < NUM_FRAMES; f++) {
        if (frames[f].used) {
            used++;
            printf("%-7d P%-5d 0x%05X      %-9ld %-9ld\n",
                   f, frames[f].pid, frames[f].vpn, frames[f].load_time, frames[f].last_used);
        } else {
            printf("%-7d -      (boş)\n", f);
        }
    }
    int swap_n = 0;
    for (int s = 0; s < SWAP_SLOTS; s++) swap_n += swap_used[s];
    printf("Dolu çerçeve: %d/%d   swap kullanımı: %d/%d yuva\n", used, NUM_FRAMES, swap_n, SWAP_SLOTS);
}

void mem_print_process(PCB *p) {
    if (p->pgdir == NULL) {
        printf("P%d işleminin bellek alanı yok (işlem bitmiş).\n", p->pid);
        return;
    }
    printf("P%d (%s) sayfa tablosu — sadece geçerli sayfalar:\n", p->pid, p->name);
    printf("%-12s %-8s %-8s %-6s %-5s\n", "SANAL ADRES", "BELLEKTE", "ÇERÇEVE", "DIRTY", "SWAP");
    int count = 0;
    for (int d = 0; d < ENTRIES; d++) {
        PageTable *pt = p->pgdir->tables[d];
        if (pt == NULL) continue;
        for (int t = 0; t < ENTRIES; t++) {
            PageTableEntry *e = &pt->entries[t];
            if (!e->valid) continue;
            // Dizin ve tablo indeksinden sanal adresi geri oluştur (makroların tersi)
            uint32_t va = ((uint32_t)d << 22) | ((uint32_t)t << 12);

            // Çerçeve sütunu: bellekteyse numarası, değilse "-".
            // Sayıyı metne çevirmek için snprintf ile küçük bir diziye yazıyoruz.
            char frame_txt[8] = "-";
            if (e->present) snprintf(frame_txt, sizeof frame_txt, "%d", e->frame);

            printf("0x%08X   %-8s %-8s %-6s %-5s\n", va,
                   e->present ? "evet" : "hayır",
                   frame_txt,
                   e->dirty ? "evet" : "-",
                   e->swap_slot >= 0 ? "var" : "-");
            count++;
        }
    }
    printf("Toplam %d geçerli sayfa, %d page fault\n", count, p->page_faults);
}
