//
//  process.h
//  os-sim
//
//  İşlem yönetimi: PCB (Process Control Block) ve işlem tablosu.
//
//  PCB, işletim sisteminin bir işlem hakkında bildiği HER ŞEYİN tutulduğu yapıdır:
//  kimliği, durumu, ne kadar işi kaldığı, bellek bilgisi, elindeki kaynaklar...
//  Diğer bütün modüller (zamanlayıcı, bellek, kaynak) işlemle ilgili bilgiyi buradan okur.
//

#ifndef PROCESS_H
#define PROCESS_H

#include "common.h"

// "Forward declaration": PageDirectory'nin içi memory.h'de tanımlı.
// Burada sadece ona bir İŞARETÇİ (pointer) tutacağımız için içini bilmemize gerek yok.
// Böylece process.h ile memory.h birbirini include etmek zorunda kalmıyor.
struct PageDirectory;

// 'alloc' komutuyla ayrılmış bir bellek bloğunun kaydı
typedef struct {
    uint32_t vaddr;   // bloğun başladığı sanal adres
    int      pages;   // kaç sayfa; 0 ise bu kayıt boş (kullanılmıyor)
} Allocation;

typedef struct {
    /* ---------- Kimlik ve durum ---------- */
    int        pid;              // işlem numarası (1, 2, 3...)
    char       name[NAME_LEN];   // kullanıcının verdiği ad
    ProcState  state;            // NEW / READY / RUNNING / WAITING / TERMINATED
    WaitReason wait_reason;      // WAITING ise neyi bekliyor
    int        io_timer;         // WAIT_IO ise kaç tick daha bekleyecek

    /* ---------- CPU ---------- */
    int burst;       // toplam ihtiyaç duyduğu CPU süresi (tick)
    int remaining;   // kalan CPU süresi

    /* ---------- Performans ölçütleri için zaman damgaları ---------- */
    int arrival;     // sisteme geldiği an
    int first_run;   // CPU'ya ilk kez çıktığı an (-1 = henüz çıkmadı)
    int finish;      // bittiği an (-1 = henüz bitmedi)
    int killed;      // 1 = 'kill' ile zorla bitirildi (ortalamalara katılmaz)

    /* ---------- Bellek ---------- */
    struct PageDirectory *pgdir;   // bu işlemin sayfa dizini (kendi 4 GB'lık dünyası)
    int        code_pages;         // kod bölgesi kaç sayfa
    uint32_t   pc;                 // program sayacı: kod bölgesinin başından kaç bayt ileride
    uint32_t   heap_next;          // bir sonraki 'alloc'un verileceği sanal adres
    Allocation allocs[MAX_ALLOCS]; // ayrılmış bellek blokları
    int        page_faults;        // bu işlemin yaşadığı page fault sayısı

    /* ---------- Kaynaklar ---------- */
    int alloc[MAX_RES];     // alloc[r]   = r tipinden şu an elinde kaç tane var
    int request[MAX_RES];   // request[r] = r tipinden kaç tane bekliyor (WAITING ise)
} PCB;

// Yeni işlem oluşturur (bellek alanını da hazırlar). Başarısızsa NULL döner.
PCB *proc_create(const char *name, int burst, int code_pages, int now);

PCB *proc_find(int pid);       // pid ile bul, yoksa NULL
PCB *proc_at(int index);       // tablodaki index'inci işlem (döngüyle gezmek için)
int  proc_total(void);         // tabloda kaç işlem var (bitenler dahil)
int  proc_count_alive(void);   // bitmemiş işlem sayısı
void proc_print_table(void);   // "ps" komutunun çıktısı
void proc_state_text(const PCB *p, char *buf, int size); // "WAITING(IO)" gibi okunur metin

#endif
