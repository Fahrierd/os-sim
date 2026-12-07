# Sanal İşletim Sistemi Simülatörü (os-sim)

Komut satırından yönetilen, C ile yazılmış bir işletim sistemi simülatörü.
İçerdikleri:

- Round Robin ile işlem zamanlama ve 5 durumlu işlem modeli
- 32-bit sanal adresleme ve iki seviyeli sayfalama
- Demand paging, FIFO/LRU sayfa değiştirme ve swap
- Blok tabanlı dosya sistemi
- Kaynak tahsisi, deadlock tespiti ve kurtarma
- Performans ölçütleri

---

## 1. Dosyalar ve görevleri

| Dosya | Ne yapar | Ders konusu |
|---|---|---|
| `common.h` | Bütün sabitler (bellek boyutu, quantum…) ve ortak tipler | — |
| `process.c/.h` | PCB yapısı ve işlem tablosu | İşlem kavramı, PCB |
| `scheduler.c/.h` | Round Robin, hazır kuyruğu, durum geçişleri, simülasyon saati | CPU zamanlama |
| `memory.c/.h` | Sayfa tabloları, adres çevirme, page fault, FIFO/LRU, swap | Bellek yönetimi, sanal bellek |
| `fs.c/.h` | Sanal disk, blok bitmap'i, inode'lar, klasörler | Dosya sistemleri |
| `resource.c/.h` | Kaynak isteme/bırakma, deadlock tespiti ve kurtarma | Deadlock |
| `metrics.c/.h` | Turnaround, waiting, response, CPU kullanımı, throughput | Performans ölçütleri |
| `shell.c/.h` | Komutları okuyup ilgili modüle yönlendirir | Kabuk |
| `main.c` | Alt sistemleri başlatır (boot), kabuğu açar | — |
| `senaryolar/*.txt` | Hazır demo komut dizileri | Sunum için |

**Okuma sırası önerisi:** `common.h` → `process.h` → `scheduler.c` → `memory.h` → `memory.c` → `resource.c` → `fs.c` → `shell.c`

## 2. Bileşenler nasıl birbirine bağlı (entegrasyon)

```
                     ┌──────────── shell.c (komutlar) ────────────┐
                     ▼              ▼              ▼              ▼
              scheduler.c      memory.c         fs.c         resource.c
                  │  ▲             ▲                              │  ▲
   her tick'te    │  │ page fault  │                              │  │
   komut okuma ───┘  └─ WAITING(IO)┘                              │  │
                  │                                               │  │
   işlem bitince ─┴─► mem_release_process + res_release_all ──────┘  │
                                         kaynak boşalınca bekleyen ──┘
                                         işlem uyanır (sched_wakeup)
```

1. **CPU ↔ Bellek:** Çalışan işlem her tick'te program sayacının (PC) gösterdiği adresten komut okur. Sayfa bellekte yoksa PAGE FAULT olur: sayfa yüklenir, işlem `pfdelay` tick boyunca WAITING(IO) olur ve CPU sıradakine geçer.
2. **CPU ↔ Kaynak:** Kaynak isteyen işlem, kaynak boşta değilse WAITING(KAYNAK) olur ve CPU'yu bırakır. Biri kaynağı bırakınca otomatik uyanır.
3. **İşlem bitişi:** Çerçeveleri, swap yuvaları ve kaynakları geri verilir. Bu sayede başkaları uyanabilir.
4. **Dosya sistemi:** Dosyaların oluşturulma zamanı simülasyon saatinden alınır.

## 3. Xcode'da çalıştırma

1. `os-sim.xcodeproj` dosyasını açın, **⌘R** ile çalıştırın. Komutlar alttaki konsola yazılır.
2. **Senaryo dosyalarını çalıştırmak için çalışma klasörünü ayarlayın:**
   Product → Scheme → Edit Scheme → Run → **Options** sekmesi → *Working Directory* → "Use custom working directory" → proje klasörünü seçin (`~/Developer/os-sim`).
   Sonra konsolda: `source senaryolar/1_round_robin.txt`
3. (İsteğe bağlı) Program açılır açılmaz bir senaryo çalışsın istiyorsanız: Edit Scheme → Run → **Arguments** → "Arguments Passed On Launch" kısmına `senaryolar/5_hepsi_bir_arada.txt` ekleyin.

### Projeyi GitHub'dan almak

- **Mac + Xcode:** Xcode'un açılış ekranında **Clone…** butonuna basın, `https://github.com/Fahrierd/os-sim` adresini yapıştırın. Sonra `os-sim.xcodeproj` açılır.
- **Terminal (Mac/Linux/WSL):**
  ```
  git clone https://github.com/Fahrierd/os-sim.git
  cd os-sim
  make
  ./ossim senaryolar/1_round_robin.txt
  ```
- **Windows:** WSL (Ubuntu) kurup yukarıdaki terminal komutlarını kullanın. `make debug` bellek hatalarını yakalayan sürümü derler.

## 4. Komutlar

| Grup | Komut | Açıklama |
|---|---|---|
| İşlem | `create <ad> <süre> [sayfa]` | Yeni işlem (süre: CPU tick, sayfa: kod boyutu, varsayılan 4) |
| | `ps` | İşlem tablosu |
| | `tick` / `run [n]` | 1 tick / n tick / herkes bitene kadar çalıştır |
| | `kill <pid>` | İşlemi sonlandır |
| | `quantum <n>` | Round Robin zaman dilimi |
| | `pfdelay <n>` | Page fault'ta beklenen tick (0 = bekleme yok) |
| Bellek | `mem [pid]` | Fiziksel çerçeveler / işlemin sayfa tablosu |
| | `alloc <pid> <bayt>` / `free <pid> <adres>` | Bellek ayır / geri ver |
| | `translate <pid> <adres>` | Sanal → fiziksel çeviriyi adım adım göster |
| | `memwrite <pid> <adres> <0-255>` / `memread <pid> <adres>` | Bayt yaz / oku |
| | `memalgo fifo\|lru` | Sayfa değiştirme algoritması |
| Dosya | `ls`, `pwd`, `df` | Listele, bulunulan yer, disk durumu |
| | `mkdir`, `cd`, `touch`, `rm` | Klasör/dosya işlemleri |
| | `write <ad> <metin>` / `append <ad> <metin>` / `cat <ad>` | Yaz, ekle, oku |
| Kaynak | `res` / `res add <ad> <adet>` | Kaynak durumu + tahsis grafiği / yeni kaynak |
| | `request <pid> <kaynak> <n>` / `release …` | Kaynak iste / bırak |
| | `deadlock` / `recover` | Tespit algoritması / kurban seçerek çöz |
| Diğer | `stats` | Performans ölçütleri |
| | `source <dosya>` | Komutları dosyadan çalıştır |

Adresler onaltılık (`0x10000010`) ya da onluk yazılabilir.

## 5. Önemli tasarım kararları (raporda da yazılabilir)

- **Sayfa boyutu 4 KB, adres bölünmesi 10/10/12:** x86 mimarisindeki gibi. Tek seviyeli tablo işlem başına 2²⁰ satır (~4 MB) olurdu. İki seviyede sadece kullanılan bölgelerin tablosu oluşturulur.
- **Fiziksel bellek bilerek küçük (16 çerçeve = 64 KB):** Bellek dolsun ve sayfa değiştirme görülebilsin diye.
- **Demand paging:** İşlem oluşturulunca hiçbir sayfa yüklenmez, ilk erişimde yüklenir.
- **Dirty bit:** Sadece üzerine yazılmış sayfalar atılırken swap'a kaydedilir. Temiz sayfalar diske tekrar yazılmaz.
- **Deadlock'ta tespit + kurtarma** seçildi (önleme/kaçınma değil). Kurban, en çok kaynak tutan işlemdir.
- **Bağlam değişimi:** CPU'ya önceki işlemden farklı bir işlem çıktığında sayılır.

## 6. 5 kişilik iş bölümü önerisi

| Kişi | Sorumlu olduğu dosyalar | Savunmada anlatacağı |
|---|---|---|
| 1 | `shell.c`, `main.c`, `common.h` | Komut akışı, entegrasyon, senaryolar |
| 2 | `process.c`, `scheduler.c` | Round Robin, durum geçişleri, quantum etkisi |
| 3 | `memory.c` | Adres çevirme, page fault, FIFO/LRU, swap |
| 4 | `fs.c` | Inode, blok, bitmap, klasör yapısı |
| 5 | `resource.c`, `metrics.c` | Deadlock tespiti, kurtarma, metrik formülleri |

## 7. Savunmada sorulabilecek sorular

1. **Quantum çok küçük/büyük olursa ne olur?** Küçükse response time iyileşir ama bağlam değişimi artar (CPU zamanı boşa gider). Büyükse Round Robin, FCFS'e dönüşür.
2. **0x10000010 adresi nasıl çevrilir?** Dizin = üst 10 bit = 64, tablo = orta 10 bit = 0, offset = 0x010. Sayfa dizini[64] → sayfa tablosu[0] → çerçeve numarası. Fiziksel adres = çerçeve × 4096 + offset. (`translate` komutu bunu gösterir.)
3. **Page fault olunca ne oluyor?** MMU sayfanın bellekte olmadığını görür (present=0). İşletim sistemi boş çerçeve arar, yoksa FIFO/LRU ile kurban seçer (dirty ise swap'a yazar). Sayfayı yükler, PTE'yi günceller. İşlem bu sırada WAITING(IO) olur.
4. **FIFO ile LRU farkı?** FIFO en eski yükleneni atar, sık kullanılan bir sayfayı da atabilir. LRU en uzun süredir kullanılmayanı atar, genelde daha az page fault yapar ama her erişimde zaman kaydı gerekir.
5. **Deadlock'un 4 koşulu?** Karşılıklı dışlama, tut ve bekle, kesilemezlik (no preemption), döngüsel bekleme. Senaryo 4'te dördü de var.
6. **Tespit algoritması nasıl çalışır?** Work = Available. İsteği Work ile karşılanabilen işlemi "bitti" say, kaynaklarını Work'e ekle, tekrarla. Sonunda bitemeyenler deadlock'tadır.
7. **Waiting time neden page fault'ta da artıyor?** Waiting = turnaround − burst. İşlemin CPU'da olmadığı her an (kuyrukta ya da I/O beklerken) bu süreye girer.
8. **Dosya silinince veri gerçekten siliniyor mu?** Hayır, sadece bitmap'te bloklar boş işaretlenir ve inode serbest kalır. Silinen dosyalar bu yüzden kurtarılabilir.
