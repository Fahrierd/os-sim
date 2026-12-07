//
//  resource.c
//  os-sim
//
//  Kullanılan veri yapıları (derste geçen matrisler):
//    total[r]          : r tipinden sistemde toplam kaç tane var
//    available[r]      : r tipinden şu an boşta kaç tane var
//    Allocation[i][r]  : i. işlemin elinde r'den kaç tane var   → PCB.alloc[r]
//    Request[i][r]     : i. işlem r'den kaç tane bekliyor        → PCB.request[r]
//
//  Matrisleri ayrı dizi olarak değil, her işlemin PCB'sinin içinde tutuyoruz.
//  Matrisin bir SATIRI = bir işlemin PCB'si.
//

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>    // strcasecmp: büyük/küçük harf duyarsız karşılaştırma
#include "resource.h"
#include "scheduler.h"

static char names[MAX_RES][NAME_LEN];
static int  total[MAX_RES];
static int  available[MAX_RES];
static int  res_n = 0;   // kaç kaynak tipi tanımlı

void res_init(void) {
    res_n = 0;
    // Demo kolaylığı için hazır kaynaklar. 'res add' ile yenileri eklenebilir.
    res_add("YAZICI",   1);
    res_add("TARAYICI", 1);
    res_add("DISK",     2);
}

int res_add(const char *name, int count) {
    if (res_n >= MAX_RES) {
        printf("Hata: en fazla %d kaynak tipi olabilir.\n", MAX_RES);
        return -1;
    }
    if (res_lookup(name) >= 0) {
        printf("Hata: '%s' adında bir kaynak zaten var.\n", name);
        return -1;
    }
    strncpy(names[res_n], name, NAME_LEN - 1);
    names[res_n][NAME_LEN - 1] = '\0';
    total[res_n]     = count;
    available[res_n] = count;   // başta hepsi boşta
    return res_n++;             // önce res_n'i döndür, SONRA bir artır
}

int res_lookup(const char *s) {
    // Önce sayı mı diye bak ("0", "1"...)
    char *end;
    long v = strtol(s, &end, 10);
    if (*s != '\0' && *end == '\0') return (v >= 0 && v < res_n) ? (int)v : -1;

    // Değilse isimle ara
    for (int r = 0; r < res_n; r++) {
        if (strcasecmp(names[r], s) == 0) return r;
    }
    return -1;
}

int         res_count(void)   { return res_n; }
const char *res_name(int r)   { return names[r]; }

/* ======================== İSTEME / BIRAKMA ======================== */

// p'nin bütün isteği şu an karşılanabiliyor mu?
static int can_grant(const PCB *p) {
    for (int r = 0; r < res_n; r++) {
        if (p->request[r] > available[r]) return 0;
    }
    return 1;
}

// p'nin isteğini karşıla: boştakinden düş, p'nin eline ekle
static void grant(PCB *p) {
    for (int r = 0; r < res_n; r++) {
        available[r] -= p->request[r];
        p->alloc[r]  += p->request[r];
        p->request[r] = 0;
    }
}

// Bir kaynak boşaldığında: o kaynağı bekleyen işlemlerden isteği artık
// karşılanabilenleri uyandır. (Tablo sırasıyla bakıyoruz = küçük pid önce.)
static void try_grant_waiting(void) {
    for (int i = 0; i < proc_total(); i++) {
        PCB *p = proc_at(i);
        if (p->state == WAITING && p->wait_reason == WAIT_RESOURCE && can_grant(p)) {
            grant(p);
            sched_wakeup(p);
            printf("        -> P%d beklediği kaynağı aldı, tekrar READY\n", p->pid);
        }
    }
}

void res_request(PCB *p, int r, int n) {
    if (p->state == TERMINATED) { printf("Hata: P%d bitmiş.\n", p->pid); return; }
    if (p->state == WAITING)    { printf("Hata: P%d zaten bir şey bekliyor.\n", p->pid); return; }
    if (n <= 0)                 { printf("Hata: adet pozitif olmalı.\n"); return; }

    // Sistemde hiç olmayacak kadar isterse asla karşılanamaz; baştan reddet.
    if (p->alloc[r] + n > total[r]) {
        printf("Hata: sistemde toplam %d %s var, P%d zaten %d tutuyor; %d daha istenemez.\n",
               total[r], names[r], p->pid, p->alloc[r], n);
        return;
    }

    p->request[r] = n;
    if (can_grant(p)) {
        grant(p);
        printf("P%d %d adet %s aldı. (boşta kalan: %d)\n", p->pid, n, names[r], available[r]);
    } else {
        // Yeterli yok: işlem beklemeye alınır, CPU'yu bırakır.
        // Kaynak boşalınca try_grant_waiting() onu uyandıracak.
        sched_block(p, WAIT_RESOURCE, 0);
        printf("Boşta yeterli %s yok (boşta: %d). P%d WAITING(KAYNAK) durumuna geçti.\n",
               names[r], available[r], p->pid);
    }
}

void res_release(PCB *p, int r, int n) {
    if (n <= 0 || n > p->alloc[r]) {
        printf("Hata: P%d işleminin elinde %d %s var, %d bırakamaz.\n", p->pid, p->alloc[r], names[r], n);
        return;
    }
    p->alloc[r]  -= n;
    available[r] += n;
    printf("P%d %d adet %s bıraktı. (boşta: %d)\n", p->pid, n, names[r], available[r]);
    try_grant_waiting();
}

void res_release_all(PCB *p) {
    int any = 0;
    for (int r = 0; r < res_n; r++) {
        if (p->alloc[r] > 0) {
            available[r] += p->alloc[r];
            p->alloc[r] = 0;
            any = 1;
        }
        p->request[r] = 0;   // beklerken öldürüldüyse isteği de iptal
    }
    if (any) {
        printf("        -> P%d işleminin kaynakları serbest bırakıldı\n", p->pid);
        try_grant_waiting();
    }
}

/* ============================ YAZDIRMA ============================ */

void res_print(void) {
    printf("%-3s %-10s %6s %6s\n", "NO", "KAYNAK", "TOPLAM", "BOŞTA");
    for (int r = 0; r < res_n; r++)
        printf("%-3d %-10s %6d %6d\n", r, names[r], total[r], available[r]);

    // Kaynak Tahsis Grafiği'nin (Resource Allocation Graph) kenarlarını yazı olarak göster:
    //   kaynak → işlem : "tahsis kenarı" (işlem tutuyor)
    //   işlem → kaynak : "istek kenarı"  (işlem bekliyor)
    printf("Tahsis grafiği:\n");
    int edges = 0;
    for (int i = 0; i < proc_total(); i++) {
        PCB *p = proc_at(i);
        if (p->state == TERMINATED) continue;
        for (int r = 0; r < res_n; r++) {
            if (p->alloc[r] > 0)   { printf("  %s --(%d)--> P%d   (tutuyor)\n",   names[r], p->alloc[r], p->pid); edges++; }
            if (p->request[r] > 0) { printf("  P%d --(%d)--> %s   (bekliyor)\n", p->pid, p->request[r], names[r]); edges++; }
        }
    }
    if (edges == 0) printf("  (kimse kaynak tutmuyor / beklemiyor)\n");
}

// Her kaynak sütunu 5 karakter genişliğinde; başlıkta kaynak adının ilk 4 harfi yazılır.
// "%-5.4s" = en fazla 4 karakter al, 5 karakterlik alana sola yaslı yaz.
static void print_matrices(void) {
    int width = res_n * 5;   // bir matrisin toplam genişliği

    printf("%-6s%-*s | %s\n", "", width, "Allocation (tutulan)", "Request (beklenen)");
    printf("%-6s", "");
    for (int r = 0; r < res_n; r++) printf("%-5.4s", names[r]);
    printf(" | ");
    for (int r = 0; r < res_n; r++) printf("%-5.4s", names[r]);
    printf("\n");

    for (int i = 0; i < proc_total(); i++) {
        PCB *p = proc_at(i);
        if (p->state == TERMINATED) continue;
        printf("P%-5d", p->pid);
        for (int r = 0; r < res_n; r++) printf("%-5d", p->alloc[r]);
        printf(" | ");
        for (int r = 0; r < res_n; r++) printf("%-5d", p->request[r]);
        printf("\n");
    }
    printf("Available: ");
    for (int r = 0; r < res_n; r++) printf("%s=%d ", names[r], available[r]);
    printf("\n");
}

/* ========================= DEADLOCK TESPİTİ =========================
 *
 * Algoritma (her kaynaktan birden çok örnek olabilen durum için):
 *
 *   Work   = Available            (şu an elimizde boşta olanlar)
 *   Finish[i] = false             (bütün yaşayan işlemler için)
 *
 *   Tekrarla:
 *     Finish[i] == false VE Request[i] <= Work olan bir i bul.
 *     → Bu işlemin isteği karşılanabilir, demek ki eninde sonunda BİTER
 *       ve elindekileri bırakır: Work += Allocation[i], Finish[i] = true
 *   Böyle bir i kalmayınca dur.
 *
 *   Sonunda Finish[i] hâlâ false olan işlemler DEADLOCK'tadır.
 *
 * Not: Hiçbir şey beklemeyen (READY/RUNNING) işlemlerin Request'i 0'dır,
 * bu yüzden ilk turda hemen "biter" sayılırlar. Doğru: onlar takılı değil.
 */
static int detect(int out_pids[], int verbose) {
    int work[MAX_RES];
    int finish[MAX_PROCS];
    int n = proc_total();

    for (int r = 0; r < res_n; r++) work[r] = available[r];
    for (int i = 0; i < n; i++) finish[i] = (proc_at(i)->state == TERMINATED);

    int changed = 1;
    int steps   = 0;   // kaç işlem "bitebilir" bulundu (sadece ekrana yazmak için)
    while (changed) {
        changed = 0;
        for (int i = 0; i < n; i++) {
            if (finish[i]) continue;
            PCB *p = proc_at(i);

            int ok = 1;   // Request[i] <= Work mü?
            for (int r = 0; r < res_n; r++) {
                if (p->request[r] > work[r]) { ok = 0; break; }
            }
            if (!ok) continue;

            for (int r = 0; r < res_n; r++) work[r] += p->alloc[r];
            finish[i] = 1;
            changed = 1;
            steps++;
            if (verbose) {
                printf("  P%d: isteği karşılanabilir → bitebilir, kaynaklarını bırakır. Work = [", p->pid);
                for (int r = 0; r < res_n; r++) printf("%d%s", work[r], r + 1 < res_n ? " " : "");
                printf("]\n");
            }
        }
    }

    int count = 0;
    for (int i = 0; i < n; i++) {
        if (!finish[i]) out_pids[count++] = proc_at(i)->pid;
    }

    if (verbose && steps == 0) {
        if (count > 0) printf("  Hiçbir işlemin isteği mevcut boş kaynaklarla (Work) karşılanamıyor.\n");
        else           printf("  (Yaşayan işlem yok.)\n");
    }
    return count;
}

void deadlock_check(void) {
    int dl[MAX_PROCS];
    print_matrices();
    printf("Tespit algoritması:\n");
    int n = detect(dl, 1);
    if (n == 0) {
        printf("Sonuç: DEADLOCK YOK. Bütün işlemler eninde sonunda bitebilir.\n");
        return;
    }
    printf("Sonuç: DEADLOCK VAR! Kilitlenen işlemler: ");
    for (int i = 0; i < n; i++) printf("P%d ", dl[i]);
    printf("\n'recover' komutu ile kurban seçilerek çözülebilir.\n");
}

/* ========================= DEADLOCK KURTARMA =========================
 * Yöntem: kilitlenen işlemlerden birini sonlandır (kurban), kaynaklarını
 * diğerlerine ver. Deadlock bitene kadar tekrarla.
 * Kurban seçimi: EN ÇOK kaynak tutan işlem → en fazla kaynağı boşaltır,
 * böylece genelde tek kurbanla çözülür. (Başka ölçütler de seçilebilir:
 * en az çalışmış, en düşük öncelikli vb. Raporda tartışılabilir.)
 */
void deadlock_recover(void) {
    int dl[MAX_PROCS];
    int victims = 0;

    while (1) {
        int n = detect(dl, 0);
        if (n == 0) break;

        PCB *victim = NULL;
        int  best   = -1;
        for (int i = 0; i < n; i++) {
            PCB *p = proc_find(dl[i]);
            int held = 0;
            for (int r = 0; r < res_n; r++) held += p->alloc[r];
            if (held > best) { best = held; victim = p; }
        }
        printf("Kurban seçildi: P%d (%d kaynak tutuyor). Sonlandırılıyor...\n", victim->pid, best);
        sched_kill(victim);   // terminate → res_release_all → bekleyenler uyanır
        victims++;
    }

    if (victims == 0) printf("Deadlock yok, kurtarmaya gerek yok.\n");
    else printf("Deadlock çözüldü (%d kurban).\n", victims);
}
