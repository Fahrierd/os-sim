//
//  metrics.c
//  os-sim
//
//  TANIMLAR (sınavda da sorulur)
//  Turnaround time = bitiş - varış        → işlemin sistemde geçirdiği toplam süre
//  Waiting time    = turnaround - burst   → bu sürenin CPU'da OLMADAN geçen kısmı
//                                           (hazır kuyruğunda + page fault beklerken)
//  Response time   = ilk çalışma - varış  → kullanıcının ilk tepkiyi görene kadar beklemesi
//  CPU kullanımı   = CPU'nun dolu olduğu süre / toplam süre
//  Throughput      = biten işlem sayısı / toplam süre (birim zamanda kaç iş bitti)
//
//  Round Robin'de quantum KÜÇÜLÜNCE: response time iyileşir ama bağlam değişimi artar.
//  Quantum BÜYÜYÜNCE: RR, FCFS'e (ilk gelen ilk çalışır) benzemeye başlar.
//

#include <stdio.h>
#include "metrics.h"
#include "process.h"
#include "scheduler.h"
#include "memory.h"

void metrics_report(void) {
    int    done = 0;
    double sum_tat = 0, sum_wt = 0, sum_rt = 0;

    printf("--- İşlem bazında (normal biten işlemler) ---\n");
    printf("%-4s %-10s %5s %5s %5s %10s %7s %8s %4s\n",
           "PID", "AD", "BURST", "VARIS", "BITIS", "TURNAROUND", "WAITING", "RESPONSE", "PF");

    for (int i = 0; i < proc_total(); i++) {
        PCB *p = proc_at(i);
        if (p->state != TERMINATED || p->killed) continue;   // sadece normal bitenler

        int tat = p->finish - p->arrival;
        int wt  = tat - p->burst;
        int rt  = p->first_run - p->arrival;

        printf("%-4d %-10s %5d %5d %5d %10d %7d %8d %4d\n",
               p->pid, p->name, p->burst, p->arrival, p->finish, tat, wt, rt, p->page_faults);
        sum_tat += tat;
        sum_wt  += wt;
        sum_rt  += rt;
        done++;
    }

    if (done == 0) {
        printf("(Henüz normal biten işlem yok.)\n");
    } else {
        printf("Ortalama: turnaround=%.2f  waiting=%.2f  response=%.2f  (%d işlem)\n",
               sum_tat / done, sum_wt / done, sum_rt / done, done);
    }

    int clock = sched_clock();
    int busy  = sched_busy_ticks();
    long acc, faults, evict;
    mem_get_stats(&acc, &faults, &evict);

    // Sıfıra bölmemek için koşullu hesap: (koşul) ? doğruysa : yanlışsa
    double util       = clock > 0 ? 100.0 * busy / clock : 0.0;
    double throughput = clock > 0 ? (double)done / clock : 0.0;
    double fault_rate = acc   > 0 ? 100.0 * faults / acc : 0.0;

    printf("--- Sistem ---\n");
    printf("Geçen süre         : %d tick\n", clock);
    printf("CPU kullanımı      : %%%.1f  (%d tick dolu, %d tick boşta)\n", util, busy, clock - busy);
    printf("Throughput         : %.3f işlem/tick\n", throughput);
    printf("Bağlam değişimi    : %d\n", sched_context_switches());
    printf("Quantum            : %d   page fault bekleme: %d tick\n",
           sched_get_quantum(), sched_get_pf_delay());
    printf("Bellek erişimi     : %ld   page fault: %ld (%%%.1f)   sayfa atma: %ld   algoritma: %s\n",
           acc, faults, fault_rate, evict, mem_algo_name());
}
