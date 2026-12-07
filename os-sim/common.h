//
//  common.h
//  os-sim
//
//  Bütün modüllerin ortak kullandığı sabitler ve tipler.
//  Bir sayıyı değiştirmek isterseniz (örneğin fiziksel bellek boyutu)
//  sadece buradan değiştirmeniz yeterli; bütün program ona uyar.
//

#ifndef COMMON_H          // "include guard": bu dosya iki kez include edilirse
#define COMMON_H          // ikinci seferde içeriği atlanır, böylece tanımlar çakışmaz.

#include <stdint.h>       // uint32_t, uint8_t gibi boyutu kesin belli tipler için.
                          // uint32_t = tam olarak 32 bit, işaretsiz → 32-bit adres için ideal.

/* ============================== GENEL ============================== */

#define MAX_PROCS   64    // işlem tablosunda en fazla kaç işlem tutulabilir
#define NAME_LEN    32    // işlem / kaynak adlarının en fazla uzunluğu

/* ======================= İŞLEM / ZAMANLAMA ======================== */

#define DEFAULT_QUANTUM     3    // Round Robin'de bir işlemin üst üste çalışabileceği tick sayısı
#define DEFAULT_PF_DELAY    2    // page fault olunca işlemin "diskten sayfa okunuyor" diye
                                 // WAITING durumunda bekleyeceği tick sayısı
#define DEFAULT_CODE_PAGES  4    // 'create' komutunda sayfa sayısı verilmezse işlemin kod boyutu
#define PC_STEP          1024    // Her tick'te program sayacı (PC) kaç bayt ilerler.
                                 // 4096 / 1024 = 4 → işlem her 4 tick'te bir yeni sayfaya geçer,
                                 // böylece page fault'ları ekranda görebiliriz.

/* ============================== BELLEK ============================== */
//
// 32-bit sanal adres = 4 GB'lık adres alanı (2^32 bayt).
// Sayfa boyutu 4 KB (2^12) → adresin son 12 biti sayfa içindeki konum (offset).
// Geri kalan 20 bit sayfa numarası; bunu x86'daki gibi 10 + 10 olarak ikiye bölüyoruz:
//
//   31            22 21            12 11               0
//   +---------------+----------------+-----------------+
//   | dizin (10 bit)| tablo (10 bit) |  offset (12 bit)|
//   +---------------+----------------+-----------------+
//
#define PAGE_SIZE     4096u      // 'u' = unsigned; işaretsiz sayılarla hesap yaparken uyarıyı önler
#define OFFSET_BITS   12
#define ENTRIES       1024       // 2^10: bir sayfa dizininde / sayfa tablosunda kaç girdi var

#define NUM_FRAMES    16         // Fiziksel bellek = 16 çerçeve x 4 KB = 64 KB.
                                 // Bilerek küçük tuttuk ki bellek dolsun ve
                                 // sayfa değiştirme (FIFO/LRU) gerçekten çalışsın.
#define SWAP_SLOTS    256        // Disk üzerindeki takas (swap) alanı: 256 sayfa = 1 MB

#define CODE_BASE     0x00400000u   // İşlemin kodunun başladığı sanal adres (Linux'taki gibi)
#define HEAP_BASE     0x10000000u   // 'alloc' ile ayrılan belleğin başladığı sanal adres
#define MAX_ALLOCS    16            // Bir işlem en fazla kaç ayrı 'alloc' bloğu tutabilir
#define MAX_ALLOC_PAGES 64          // Tek bir 'alloc' en fazla 64 sayfa (256 KB) olabilir

/* ============================= KAYNAKLAR ============================ */

#define MAX_RES       5          // en fazla kaç farklı kaynak tipi olabilir (yazıcı, disk...)

/* =========================== DOSYA SİSTEMİ ========================== */

#define BLOCK_SIZE       512     // diskin bir bloğu kaç bayt
#define DISK_BLOCKS      128     // sanal disk = 128 blok x 512 bayt = 64 KB
#define MAX_INODES        64     // en fazla kaç dosya + klasör olabilir
#define BLOCKS_PER_FILE    8     // bir dosya en fazla 8 blok → en fazla 4 KB
#define FILE_NAME_LEN     28     // dosya adı en fazla uzunluğu

/* ============================== TİPLER ============================== */

// İşlem durumları (ders kitabındaki 5 durumlu model).
// enum = sayılara isim vermek. Arka planda NEW=0, READY=1, ... diye sayıdır.
typedef enum {
    NEW,        // yeni oluşturuldu, henüz hazır kuyruğunda değil
    READY,      // CPU'yu bekliyor (hazır kuyruğunda)
    RUNNING,    // şu an CPU'da çalışıyor
    WAITING,    // bir şey bekliyor (sayfa yüklenmesi ya da kaynak), CPU'ya çıkamaz
    TERMINATED  // işi bitti ya da öldürüldü
} ProcState;

// WAITING durumundaki bir işlemin NEYİ beklediği
typedef enum {
    WAIT_NONE,      // beklemiyor
    WAIT_IO,        // page fault oldu, sayfanın diskten okunmasını bekliyor (süreli)
    WAIT_RESOURCE   // istediği kaynak (yazıcı vb.) boşta değil, birinin bırakmasını bekliyor
} WaitReason;

// Durumun ekrana yazılacak adı (process.c içinde tanımlı)
const char *state_name(ProcState s);

#endif
