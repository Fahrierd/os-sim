//
//  scheduler.c
//  os-sim
//
//  ROUND ROBIN NASIL ÇALIŞIR?
//  - Hazır kuyruğu FIFO'dur: ilk gelen ilk CPU'ya çıkar.
//  - CPU'daki işlem en fazla 'quantum' tick üst üste çalışır.
//  - Quantum dolunca ve kuyrukta bekleyen varsa, işlem kuyruğun SONUNA geri gider,
//    sıradaki işlem CPU'ya alınır. Böylece kimse CPU'yu tekeline alamaz (adil paylaşım).
//
//  ENTEGRASYON NOKTALARI (diğer modüllerle bağlantılar):
//  - Her tick'te çalışan işlem, program sayacının (PC) gösterdiği adresten "komut okur"
//    → bellek modülü adres çevirir → sayfa bellekte yoksa PAGE FAULT olur
//    → işlem WAITING(IO) olur, CPU başka işleme geçer.
//  - İşlem bitince/öldürülünce kaynakları ve belleği serbest bırakılır
//    → kaynak bekleyen başka işlemler uyanabilir.
//

#include <stdio.h>
#include "scheduler.h"
#include "memory.h"
#include "resource.h"

/* ==================== HAZIR KUYRUĞU (dairesel dizi) ====================
 *
 * Neden dairesel? Normal dizide baştan eleman çıkarınca bütün elemanları
 * bir sola kaydırmak gerekir. Dairesel dizide sadece 'q_head' bir ilerler;
 * sona gelince % (mod) ile başa döner.
 *
 *   ready_q: [ _ , P3, P1, P2, _ , _ ]
 *                  ^head        (q_count = 3)
 */
static PCB *ready_q[MAX_PROCS];
static int  q_head  = 0;   // kuyruğun ilk elemanının indeksi
static int  q_count = 0;   // kuyrukta kaç eleman var

static void q_push(PCB *p) {
    int tail = (q_head + q_count) % MAX_PROCS;   // son elemandan bir sonraki yer
    ready_q[tail] = p;
    q_count++;
}

static PCB *q_pop(void) {
    if (q_count == 0) return NULL;
    PCB *p = ready_q[q_head];
    q_head = (q_head + 1) % MAX_PROCS;
    q_count--;
    return p;
}

// Kuyruğun ortasından bir işlemi çıkarır (kill / block için gerekli).
// Yöntem: bütün elemanları sırayla çıkar, hedef olmayanları geri ekle → sıra bozulmaz.
static void q_remove(PCB *target) {
    int n = q_count;
    for (int i = 0; i < n; i++) {
        PCB *p = q_pop();
        if (p != target) q_push(p);
    }
}

/* ======================== ZAMANLAYICI DURUMU ======================== */

static int  clock_now  = 0;                 // simülasyon saati (tick)
static int  quantum    = DEFAULT_QUANTUM;
static int  pf_delay   = DEFAULT_PF_DELAY;
static PCB *running    = NULL;              // şu an CPU'daki işlem (NULL = CPU boş)
static int  slice_used = 0;                 // çalışan işlem bu dilimde kaç tick kullandı

// Performans sayaçları (metrics.c okur)
static int busy_ticks       = 0;   // CPU'nun dolu geçtiği tick sayısı
static int context_switches = 0;   // CPU'nun bir işlemden diğerine geçme sayısı
static int last_pid         = -1;  // CPU'ya en son çıkan işlemin pid'i

void sched_init(int q)            { quantum = q; }
void sched_set_quantum(int q)     { quantum = q; }
int  sched_get_quantum(void)      { return quantum; }
void sched_set_pf_delay(int t)    { pf_delay = t; }
int  sched_get_pf_delay(void)     { return pf_delay; }
int  sched_clock(void)            { return clock_now; }
int  sched_busy_ticks(void)       { return busy_ticks; }
int  sched_context_switches(void) { return context_switches; }

/* ========================= DURUM GEÇİŞLERİ ========================= */

void sched_admit(PCB *p) {
    p->state = READY;
    p->wait_reason = WAIT_NONE;
    q_push(p);
}

void sched_block(PCB *p, WaitReason why, int ticks) {
    // İşlem nerede duruyorsa oradan çıkar: CPU'daysa CPU boşalır,
    // kuyruktaysa kuyruktan alınır.
    if (p == running) running = NULL;
    else if (p->state == READY) q_remove(p);

    p->state       = WAITING;
    p->wait_reason = why;
    p->io_timer    = ticks;
}

void sched_wakeup(PCB *p) {
    if (p->state != WAITING) return;
    p->state       = READY;
    p->wait_reason = WAIT_NONE;
    q_push(p);   // uyanan işlem kuyruğun SONUNA girer (Round Robin kuralı)
}

// İşlem bittiğinde ya da öldürüldüğünde yapılacak temizlik.
// Gerçek işletim sistemlerinde de çekirdek bunu yapar; yapmasaydı
// bitmiş işlemler bellek ve kaynakları sonsuza kadar tutardı (sızıntı).
static void terminate(PCB *p, int killed) {
    if (p == running) running = NULL;
    else if (p->state == READY) q_remove(p);

    p->state       = TERMINATED;
    p->wait_reason = WAIT_NONE;
    p->finish      = clock_now;
    p->killed      = killed;

    res_release_all(p);       // elindeki kaynakları iade et (bekleyen biri varsa uyanır)
    mem_release_process(p);   // fiziksel çerçeveleri ve swap'ı boşalt
}

void sched_kill(PCB *p) {
    if (p->state == TERMINATED) return;
    terminate(p, 1);
}

/* ============================ TICK DÖNGÜSÜ ============================ */

// WAITING(IO) durumundaki işlemlerin sayacını azaltır; süresi dolanı uyandırır.
static void wake_io_waiters(void) {
    for (int i = 0; i < proc_total(); i++) {
        PCB *p = proc_at(i);
        if (p->state == WAITING && p->wait_reason == WAIT_IO) {
            p->io_timer--;
            if (p->io_timer <= 0) {
                sched_wakeup(p);
                printf("        -> P%d sayfası yüklendi, tekrar READY\n", p->pid);
            }
        }
    }
}

// Kuyruğun başındaki işlemi CPU'ya al ("dispatch")
static void dispatch(void) {
    running = q_pop();
    if (running == NULL) return;

    // Önceki işlemden farklı bir işlem CPU'ya çıktıysa bu bir bağlam değişimidir.
    // Gerçekte bu anda CPU register'ları kaydedilip yenisininkiler yüklenir (maliyetli!).
    if (last_pid != -1 && last_pid != running->pid) {
        context_switches++;
        printf("        -> bağlam değişimi: P%d CPU'ya alındı\n", running->pid);
    }
    last_pid = running->pid;

    running->state = RUNNING;
    slice_used = 0;
}

// Çalışan işlem bu tick'te bir komut okur (instruction fetch).
// Okuyabildiyse 1 döner; page fault yüzünden bloke olduysa 0 döner.
static int fetch_instruction(PCB *p) {
    uint32_t vaddr = CODE_BASE + p->pc;            // okunacak komutun sanal adresi
    MemResult r = mem_access(p, vaddr, 0, NULL);   // 0 = okuma (yazma değil)

    if (r == MEM_OK) return 1;   // sayfa zaten bellekte, sorun yok

    if (r == MEM_PAGE_FAULT) {
        // Sayfa bellekte değildi; bellek modülü onu bir çerçeveye yükledi.
        // Gerçekte bu yükleme diskten okuma demektir ve çok yavaştır,
        // o yüzden işlem bu sürede beklemeye alınır ve CPU başkasına verilir.
        if (pf_delay == 0) {
            printf("        -> P%d PAGE FAULT (0x%08X), bekleme süresi 0, devam\n", p->pid, vaddr);
            return 1;
        }
        printf("        -> P%d PAGE FAULT (0x%08X), %d tick sayfa yüklenmesini bekleyecek\n",
               p->pid, vaddr, pf_delay);
        sched_block(p, WAIT_IO, pf_delay);
        return 0;
    }

    // Geçersiz adres ya da bellek hiç kalmadı: işlem sonlandırılır.
    printf("        -> P%d bellek hatası, sonlandırılıyor\n", p->pid);
    terminate(p, 1);
    return 0;
}

void sched_tick(void) {
    // 1) Sayfasını bekleyen işlemlerin süresini işlet
    wake_io_waiters();

    // 2) CPU'ya çalışabilecek bir işlem bul.
    //    Seçilen işlem page fault yaşarsa bloke olur, döngü sıradakini dener.
    //    Döngü sonsuz olamaz: her turda ya çıkıyoruz ya da kuyruktan bir işlem eksiliyor.
    while (1) {
        if (running == NULL) dispatch();
        if (running == NULL) break;              // kuyruk boş
        if (fetch_instruction(running)) break;   // komut okundu, çalışmaya hazır
    }

    if (running == NULL) {
        printf("[t=%3d] CPU boşta\n", clock_now);
        clock_now++;
        return;
    }

    // 3) İşlemi 1 tick çalıştır
    PCB *p = running;
    // Response time için: işlemin GERÇEKTEN ilk çalıştığı an. (CPU'ya alınıp hemen
    // page fault yüzünden inen işlem henüz çalışmış sayılmaz, o yüzden burada.)
    if (p->first_run < 0) p->first_run = clock_now;
    p->remaining--;
    slice_used++;
    busy_ticks++;
    printf("[t=%3d] P%d (%s) çalışıyor   kalan=%d  dilim=%d/%d  PC=0x%08X\n",
           clock_now, p->pid, p->name, p->remaining, slice_used, quantum, CODE_BASE + p->pc);

    // Program sayacını ilerlet. Kodun sonuna gelince başa sar (% ile),
    // tıpkı bir döngünün başa dönmesi gibi.
    p->pc = (p->pc + PC_STEP) % (p->code_pages * PAGE_SIZE);
    clock_now++;

    // 4) Bu tick'in sonunda ne olacak?
    if (p->remaining == 0) {
        terminate(p, 0);
        printf("        -> P%d bitti (t=%d)\n", p->pid, clock_now);
    } else if (slice_used >= quantum) {
        if (q_count > 0) {
            // Quantum doldu ve sırada bekleyen var → kuyruğun sonuna git
            p->state = READY;
            q_push(p);
            running = NULL;
            printf("        -> P%d quantum doldu, kuyruğun sonuna gitti\n", p->pid);
        } else {
            slice_used = 0;   // sırada kimse yok, CPU'da devam etsin
        }
    }
}

int sched_is_stuck(void) {
    if (running != NULL || q_count > 0) return 0;   // ilerleyen biri var
    for (int i = 0; i < proc_total(); i++) {
        PCB *p = proc_at(i);
        // Sayfa bekleyen işlem birkaç tick sonra kendiliğinden uyanacak, takılma yok
        if (p->state == WAITING && p->wait_reason == WAIT_IO) return 0;
    }
    // Buraya geldiysek: yaşayan herkes KAYNAK bekliyor (ya da kimse yok)
    return proc_count_alive() > 0;
}
