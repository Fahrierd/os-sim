//
//  fs.c
//  os-sim
//

#include <stdio.h>
#include <string.h>
#include "common.h"
#include "fs.h"
#include "scheduler.h"   // dosyanın oluşturulma zamanını simülasyon saatinden almak için

typedef struct {
    int  used;                       // 1 = bu inode kullanımda
    int  is_dir;                     // 1 = klasör, 0 = dosya
    char name[FILE_NAME_LEN];
    int  parent;                     // içinde bulunduğu klasörün inode numarası
    int  size;                       // bayt cinsinden boyut (klasörde 0)
    int  blocks[BLOCKS_PER_FILE];    // içeriğin durduğu blok numaraları (doğrudan bloklar)
    int  nblocks;                    // kaç blok kullanıyor
    int  created;                    // oluşturulduğu simülasyon zamanı
} Inode;

static Inode inodes[MAX_INODES];
static char  disk[DISK_BLOCKS][BLOCK_SIZE];   // sanal disk (64 KB)
static int   block_bitmap[DISK_BLOCKS];       // 1 = dolu, 0 = boş
static int   cwd = 0;                         // şu an bulunulan klasör (current working directory)

void fs_init(void) {
    memset(inodes, 0, sizeof inodes);
    memset(block_bitmap, 0, sizeof block_bitmap);

    // 0 numaralı inode = kök klasör "/". Kendi kendisinin ebeveyni.
    inodes[0].used   = 1;
    inodes[0].is_dir = 1;
    strcpy(inodes[0].name, "/");
    inodes[0].parent = 0;
    cwd = 0;
}

/* =========================== YARDIMCILAR =========================== */

// Bulunulan klasörde 'name' adlı öğeyi arar; inode numarasını ya da -1 döner.
// NOT: Gerçek dosya sistemlerinde klasörün içeriği (ad → inode listesi) kendi
// bloklarında saklanır. Biz sadelik için bütün inode'ları gezip ebeveyni
// bulunulan klasör olanlara bakıyoruz. Sonuç aynı, kod daha kısa.
static int find_in_cwd(const char *name) {
    for (int i = 1; i < MAX_INODES; i++) {
        if (inodes[i].used && inodes[i].parent == cwd && strcmp(inodes[i].name, name) == 0)
            return i;
    }
    return -1;
}

static int valid_name(const char *name) {
    if (name == NULL || name[0] == '\0') return 0;
    if (strlen(name) >= FILE_NAME_LEN) {
        printf("Hata: ad en fazla %d karakter olabilir.\n", FILE_NAME_LEN - 1);
        return 0;
    }
    if (strchr(name, '/') || strcmp(name, ".") == 0 || strcmp(name, "..") == 0) {
        printf("Hata: geçersiz ad.\n");
        return 0;
    }
    return 1;
}

// Boş bir inode bulup doldurur; numarasını ya da -1 döner
static int new_inode(const char *name, int is_dir) {
    if (!valid_name(name)) return -1;
    if (find_in_cwd(name) >= 0) {
        printf("Hata: '%s' zaten var.\n", name);
        return -1;
    }
    for (int i = 1; i < MAX_INODES; i++) {
        if (!inodes[i].used) {
            memset(&inodes[i], 0, sizeof(Inode));
            inodes[i].used    = 1;
            inodes[i].is_dir  = is_dir;
            strcpy(inodes[i].name, name);   // uzunluğu valid_name'de kontrol ettik
            inodes[i].parent  = cwd;
            inodes[i].created = sched_clock();
            return i;
        }
    }
    printf("Hata: inode kalmadı (en fazla %d dosya/klasör).\n", MAX_INODES - 1);
    return -1;
}

static int count_free_blocks(void) {
    int n = 0;
    for (int b = 0; b < DISK_BLOCKS; b++) if (!block_bitmap[b]) n++;
    return n;
}

static int alloc_block(void) {
    for (int b = 0; b < DISK_BLOCKS; b++) {
        if (!block_bitmap[b]) { block_bitmap[b] = 1; return b; }
    }
    return -1;
}

static void free_blocks(Inode *in) {
    for (int i = 0; i < in->nblocks; i++) block_bitmap[in->blocks[i]] = 0;
    in->nblocks = 0;
    in->size    = 0;
}

// 'data'nın 'len' baytını dosyaya yazar (eski içeriğin yerine)
static void store(int id, const char *data, int len) {
    Inode *in = &inodes[id];
    free_blocks(in);   // eski bloklar geri verilir

    // Gerekli blok sayısı: yukarı yuvarlamalı bölme
    int need = (len + BLOCK_SIZE - 1) / BLOCK_SIZE;
    for (int i = 0; i < need; i++) {
        int b = alloc_block();
        in->blocks[i] = b;
        in->nblocks++;
        int chunk = len - i * BLOCK_SIZE;          // kalan bayt
        if (chunk > BLOCK_SIZE) chunk = BLOCK_SIZE; // bir bloğa en fazla 512
        memcpy(disk[b], data + i * BLOCK_SIZE, chunk);
    }
    in->size = len;
}

// Yazmadan önce: sığar mı? (dosyanın eski bloklarını da boş sayarak)
static int fits(int id, int len) {
    int need = (len + BLOCK_SIZE - 1) / BLOCK_SIZE;
    if (need > BLOCKS_PER_FILE) {
        printf("Hata: dosya en fazla %d bayt olabilir.\n", BLOCKS_PER_FILE * BLOCK_SIZE);
        return 0;
    }
    int old = (id >= 0) ? inodes[id].nblocks : 0;
    if (need > count_free_blocks() + old) {
        printf("Hata: diskte yer yok.\n");
        return 0;
    }
    return 1;
}

/* ============================ KOMUTLAR ============================ */

void fs_ls(void) {
    int n = 0;
    for (int i = 1; i < MAX_INODES; i++) {
        Inode *in = &inodes[i];
        if (!in->used || in->parent != cwd) continue;
        if (in->is_dir) {
            printf("  [KLASÖR] %s/\n", in->name);
        } else {
            printf("  [DOSYA]  %-20s %5d bayt  bloklar:", in->name, in->size);
            for (int b = 0; b < in->nblocks; b++) printf(" %d", in->blocks[b]);
            printf("  (t=%d)\n", in->created);
        }
        n++;
    }
    if (n == 0) printf("  (boş)\n");
}

void fs_pwd(void) {
    // Kökten bulunulan yere kadar olan zinciri bulmak için önce yukarı doğru çıkıyoruz
    // (cwd → ebeveyn → ebeveyn ... → kök), sonra ters sırada yazdırıyoruz.
    int chain[MAX_INODES];
    int n = 0;
    for (int id = cwd; id != 0; id = inodes[id].parent) chain[n++] = id;

    if (n == 0) { printf("/\n"); return; }
    for (int i = n - 1; i >= 0; i--) printf("/%s", inodes[chain[i]].name);
    printf("\n");
}

void fs_mkdir(const char *name) {
    if (new_inode(name, 1) >= 0) printf("Klasör oluşturuldu: %s\n", name);
}

void fs_cd(const char *name) {
    if (strcmp(name, "/") == 0)  { cwd = 0; return; }
    if (strcmp(name, "..") == 0) { cwd = inodes[cwd].parent; return; }

    int id = find_in_cwd(name);
    if (id < 0)               { printf("Hata: '%s' bulunamadı.\n", name); return; }
    if (!inodes[id].is_dir)   { printf("Hata: '%s' bir klasör değil.\n", name); return; }
    cwd = id;
}

void fs_touch(const char *name) {
    if (find_in_cwd(name) >= 0) return;   // varsa dokunma (Unix'teki gibi)
    if (new_inode(name, 0) >= 0) printf("Dosya oluşturuldu: %s\n", name);
}

void fs_write(const char *name, const char *text) {
    int id  = find_in_cwd(name);
    int len = (int)strlen(text);

    if (id >= 0 && inodes[id].is_dir) { printf("Hata: '%s' bir klasör.\n", name); return; }
    if (!fits(id, len)) return;
    if (id < 0) {                         // dosya yoksa oluştur
        id = new_inode(name, 0);
        if (id < 0) return;
    }
    store(id, text, len);
    printf("%s: %d bayt yazıldı (%d blok).\n", name, len, inodes[id].nblocks);
}

void fs_append(const char *name, const char *text) {
    int id = find_in_cwd(name);
    if (id < 0 || inodes[id].is_dir) { printf("Hata: '%s' adında dosya yok.\n", name); return; }

    // Eski içeriği bloklardan bir tampona topla, yeni metni sonuna ekle, hepsini yeniden yaz.
    char buf[BLOCKS_PER_FILE * BLOCK_SIZE + 1];
    Inode *in = &inodes[id];
    int old_len = in->size;
    int add_len = (int)strlen(text) + 1;   // +1: araya bir boşluk koyacağız

    if (!fits(id, old_len + add_len)) return;
    for (int i = 0; i < in->nblocks; i++) {
        int chunk = old_len - i * BLOCK_SIZE;
        if (chunk > BLOCK_SIZE) chunk = BLOCK_SIZE;
        memcpy(buf + i * BLOCK_SIZE, disk[in->blocks[i]], chunk);
    }
    buf[old_len] = ' ';
    memcpy(buf + old_len + 1, text, add_len - 1);

    store(id, buf, old_len + add_len);
    printf("%s: %d bayt eklendi, toplam %d bayt (%d blok).\n", name, add_len, in->size, in->nblocks);
}

void fs_cat(const char *name) {
    int id = find_in_cwd(name);
    if (id < 0)             { printf("Hata: '%s' bulunamadı.\n", name); return; }
    if (inodes[id].is_dir)  { printf("Hata: '%s' bir klasör.\n", name); return; }

    Inode *in = &inodes[id];
    // Blok blok oku. Son blok tam dolu olmayabilir, o yüzden kalan bayt kadar yaz.
    for (int i = 0; i < in->nblocks; i++) {
        int chunk = in->size - i * BLOCK_SIZE;
        if (chunk > BLOCK_SIZE) chunk = BLOCK_SIZE;
        fwrite(disk[in->blocks[i]], 1, chunk, stdout);   // printf değil: içerik '\0' içermiyor
    }
    printf("\n");
}

void fs_rm(const char *name) {
    int id = find_in_cwd(name);
    if (id < 0) { printf("Hata: '%s' bulunamadı.\n", name); return; }

    if (inodes[id].is_dir) {
        // Klasörün içinde bir şey var mı?
        for (int i = 1; i < MAX_INODES; i++) {
            if (inodes[i].used && inodes[i].parent == id) {
                printf("Hata: '%s' klasörü boş değil.\n", name);
                return;
            }
        }
    }
    free_blocks(&inodes[id]);   // blokları bitmap'te boş işaretle
    inodes[id].used = 0;        // inode'u boşa çıkar
    printf("Silindi: %s\n", name);
    // Not: Blokların İÇERİĞİ silinmez, sadece "boş" diye işaretlenir.
    // Gerçek diskte de böyledir; silinen dosyaların kurtarılabilmesinin sebebi bu.
}

void fs_df(void) {
    int used_blocks = DISK_BLOCKS - count_free_blocks();
    int used_inodes = 0;
    for (int i = 0; i < MAX_INODES; i++) used_inodes += inodes[i].used;

    printf("Disk: %d blok x %d bayt = %d KB\n", DISK_BLOCKS, BLOCK_SIZE, DISK_BLOCKS * BLOCK_SIZE / 1024);
    printf("Dolu blok: %d/%d   kullanılan inode: %d/%d\n", used_blocks, DISK_BLOCKS, used_inodes, MAX_INODES);
    printf("Blok bitmap'i (# = dolu, . = boş):\n");
    for (int b = 0; b < DISK_BLOCKS; b++) {
        putchar(block_bitmap[b] ? '#' : '.');
        if ((b + 1) % 64 == 0) putchar('\n');   // her 64 blokta alt satır
    }
}
