//
//  process.c
//  os-sim
//
//  İşlem tablosunun tutulduğu yer. Gerçek işletim sistemlerinde de
//  çekirdek, bütün PCB'leri böyle bir tabloda (ya da listede) saklar.
//

#include <stdio.h>
#include <string.h>
#include "process.h"
#include "memory.h"     // yeni işleme bellek alanı hazırlamak için

// 'static' global değişken = sadece bu dosyadan erişilebilir.
// Diğer dosyalar tabloya doğrudan dokunamaz, aşağıdaki fonksiyonları kullanmak zorunda.
// Buna "kapsülleme" denir; hataları bulmayı kolaylaştırır.
static PCB table[MAX_PROCS];
static int proc_count = 0;   // tabloda kaç işlem var
static int next_pid   = 1;   // sıradaki işleme verilecek pid (hiç tekrar kullanılmaz)

const char *state_name(ProcState s) {
    switch (s) {
        case NEW:        return "NEW";
        case READY:      return "READY";
        case RUNNING:    return "RUNNING";
        case WAITING:    return "WAITING";
        case TERMINATED: return "TERMINATED";
    }
    return "?";
}

PCB *proc_create(const char *name, int burst, int code_pages, int now) {
    if (proc_count >= MAX_PROCS) {
        printf("Hata: işlem tablosu dolu (en fazla %d işlem).\n", MAX_PROCS);
        return NULL;
    }

    // Tablodaki ilk boş yeri al. '&' ile o elemanın adresini alıyoruz,
    // böylece p üzerinden yaptığımız değişiklikler doğrudan tabloya yazılır.
    PCB *p = &table[proc_count];

    // memset: bütün yapıyı sıfırla. alloc[], request[], allocs[] gibi dizilerin
    // hepsi tek tek uğraşmadan 0 olur; pgdir de NULL olur.
    memset(p, 0, sizeof *p);

    p->pid = next_pid;
    strncpy(p->name, name, NAME_LEN - 1);
    p->name[NAME_LEN - 1] = '\0';   // strncpy uzun adlarda sonuna '\0' koymaz, biz koyuyoruz

    p->state       = NEW;
    p->wait_reason = WAIT_NONE;
    p->burst       = burst;
    p->remaining   = burst;
    p->arrival     = now;
    p->first_run   = -1;
    p->finish      = -1;

    p->code_pages  = code_pages;
    p->pc          = 0;
    p->heap_next   = HEAP_BASE;

    // İşlemin sanal adres alanını kur: sayfa dizini + kod sayfaları.
    // Bellek modülü burada sadece "bu sayfalar geçerli" diye işaretler,
    // fiziksel belleğe hiçbir şey yüklemez (demand paging, bkz. memory.c).
    if (!mem_setup_process(p)) {
        printf("Hata: işlem için bellek alanı oluşturulamadı.\n");
        return NULL;   // proc_count'u artırmadık, yani tablo yeri boşa gitmedi
    }

    proc_count++;
    next_pid++;
    return p;
}

PCB *proc_find(int pid) {
    for (int i = 0; i < proc_count; i++) {
        if (table[i].pid == pid) return &table[i];
    }
    return NULL;
}

PCB *proc_at(int index) {
    if (index < 0 || index >= proc_count) return NULL;
    return &table[index];
}

int proc_total(void) {
    return proc_count;
}

int proc_count_alive(void) {
    int n = 0;
    for (int i = 0; i < proc_count; i++) {
        if (table[i].state != TERMINATED) n++;
    }
    return n;
}

void proc_state_text(const PCB *p, char *buf, int size) {
    // snprintf: printf gibi ama ekrana değil bir diziye yazar; 'size'dan fazla yazmaz.
    if (p->state == WAITING && p->wait_reason == WAIT_IO)
        snprintf(buf, size, "WAITING(IO)");
    else if (p->state == WAITING && p->wait_reason == WAIT_RESOURCE)
        snprintf(buf, size, "WAITING(KAYNAK)");
    else if (p->state == TERMINATED && p->killed)
        snprintf(buf, size, "TERMINATED(kill)");
    else
        snprintf(buf, size, "%s", state_name(p->state));
}

void proc_print_table(void) {
    if (proc_count == 0) {
        printf("Henüz işlem yok. 'create <ad> <süre>' ile oluşturun.\n");
        return;
    }
    // %-4s: en az 4 karakter genişlikte, sola yaslı yaz. Tablo sütunlarını hizalar.
    printf("%-4s %-10s %-17s %5s %5s %6s %6s %4s\n",
           "PID", "AD", "DURUM", "BURST", "KALAN", "VARIS", "SAYFA", "PF");
    for (int i = 0; i < proc_count; i++) {
        PCB *p = &table[i];
        char st[32];
        proc_state_text(p, st, sizeof st);
        printf("%-4d %-10s %-17s %5d %5d %6d %6d %4d\n",
               p->pid, p->name, st, p->burst, p->remaining,
               p->arrival, p->code_pages, p->page_faults);
    }
}
