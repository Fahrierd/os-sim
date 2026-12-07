//
//  memory.h
//  os-sim
//
//  Bellek yönetimi: 32-bit sanal adresleme, iki seviyeli sayfalama (paging),
//  demand paging, sayfa değiştirme (FIFO / LRU) ve swap alanı.
//
//  TEMEL FİKİR
//  Her işlem kendini 4 GB'lık bir belleğin tek sahibi sanır (sanal adres alanı).
//  Gerçekte fiziksel bellek çok küçüktür (bizde 64 KB) ve herkes onu paylaşır.
//  Aradaki çeviriyi SAYFA TABLOLARI yapar:
//
//     sanal adres ──(sayfa tablosu)──> fiziksel adres
//
//  Bellek 4 KB'lık parçalara bölünür: sanal tarafta bunlara SAYFA (page),
//  fiziksel tarafta ÇERÇEVE (frame) denir. Sayfa tablosu "hangi sayfa hangi çerçevede"
//  bilgisini tutar.
//

#ifndef MEMORY_H
#define MEMORY_H

#include "process.h"

/* ---------- Adresi parçalarına ayıran makrolar ----------
 *
 * Örnek: 0x00401A23
 *   ikilik: 0000000001 0000000001 101000100011
 *           \_dizin=1_/ \_tablo=1_/ \_offset=0xA23_/
 *
 * >> (sağa kaydırma) istenmeyen alt bitleri atar,
 * &  (VE / maskeleme) istenmeyen üst bitleri sıfırlar.
 * 0x3FF = ikilikte 10 tane 1  → son 10 biti alır
 * 0xFFF = ikilikte 12 tane 1  → son 12 biti alır
 */
#define DIR_INDEX(v)    (((v) >> 22) & 0x3FF)   // bit 31-22: sayfa dizinindeki sıra
#define TABLE_INDEX(v)  (((v) >> 12) & 0x3FF)   // bit 21-12: sayfa tablosundaki sıra
#define PAGE_OFFSET(v)  ((v) & 0xFFF)           // bit 11-0 : sayfanın içindeki konum
#define VPN(v)          ((v) >> 12)             // sanal sayfa numarası (20 bit)

// Sayfa tablosundaki bir satır (Page Table Entry). Gerçek donanımda bu bilgiler
// tek bir 32-bit sayının bitlerine sığdırılır; biz okunabilsin diye ayrı alanlar yaptık.
typedef struct {
    int valid;      // 1 = bu sayfa işlemin adres alanına ait (ayrılmış). 0 = geçersiz adres
    int present;    // 1 = şu an fiziksel bellekte (bir çerçevede). 0 = bellekte değil
    int frame;      // present=1 ise hangi çerçevede
    int dirty;      // 1 = belleğe yüklendikten sonra üstüne yazıldı (swap'a kaydedilmeli)
    int swap_slot;  // swap alanında kopyası varsa hangi yuvada (-1 = yok)
} PageTableEntry;

// İkinci seviye: 1024 satırlık sayfa tablosu (4 MB'lık sanal alanı kapsar)
typedef struct {
    PageTableEntry entries[ENTRIES];
} PageTable;

// Birinci seviye: sayfa dizini. 1024 tane sayfa tablosuna işaretçi.
// İşaretçi NULL ise o 4 MB'lık bölgede hiç sayfa ayrılmamış demektir.
//
// NEDEN İKİ SEVİYE? Tek seviyeli tabloda 2^20 = 1 milyon satır olurdu
// (işlem başına ~4 MB, kullanılsın kullanılmasın!). İki seviyede sadece
// gerçekten kullanılan bölgelerin tablosu oluşturulur → çok az yer kaplar.
typedef struct PageDirectory {
    PageTable *tables[ENTRIES];
} PageDirectory;

// Bir bellek erişiminin sonucu
typedef enum {
    MEM_OK,          // sayfa zaten bellekteydi
    MEM_PAGE_FAULT,  // sayfa bellekte yoktu, yüklendi (yavaş yol)
    MEM_SEGFAULT,    // geçersiz adres: işleme ait olmayan bir yere erişildi
    MEM_NO_MEMORY    // sayfa yüklenecek yer bulunamadı (swap dolu)
} MemResult;

// Bellek dolunca hangi sayfanın atılacağını seçen algoritma
typedef enum {
    ALGO_FIFO,   // en ESKİ yükleneni at
    ALGO_LRU     // en UZUN süredir kullanılmayanı at
} ReplaceAlgo;

void mem_init(void);

// İşlem yaşam döngüsü
int  mem_setup_process(PCB *p);     // sayfa dizini oluştur + kod sayfalarını ayır
void mem_release_process(PCB *p);   // her şeyi geri ver

// Kullanıcı komutları
uint32_t  mem_alloc(PCB *p, uint32_t bytes);   // ayrılan adresi döner, hata = 0
int       mem_free(PCB *p, uint32_t vaddr);    // başarılı = 1
MemResult mem_access(PCB *p, uint32_t vaddr, int is_write, uint32_t *paddr);
MemResult mem_read(PCB *p, uint32_t vaddr, uint8_t *out);
MemResult mem_write(PCB *p, uint32_t vaddr, uint8_t value);

// Ekrana yazdırma
void mem_translate_verbose(PCB *p, uint32_t vaddr);   // adres çevirisini adım adım göster
void mem_print_frames(void);                          // fiziksel belleğin durumu
void mem_print_process(PCB *p);                       // bir işlemin sayfa tablosu

// Ayar ve istatistik
void        mem_set_algo(ReplaceAlgo a);
const char *mem_algo_name(void);
void        mem_get_stats(long *accesses, long *faults, long *evictions);

#endif
