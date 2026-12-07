//
//  shell.c
//  os-sim
//
//  Komut satırı (kabuk). Görevi:
//    1) Kullanıcıdan bir satır oku
//    2) Kelimelere böl (ilk kelime komut, gerisi argüman)
//    3) Argümanları kontrol et, ilgili modülün fonksiyonunu çağır
//  Kabuk kendisi hiçbir "işletim sistemi işi" yapmaz; sadece yönlendirir.
//  Gerçek sistemlerde de bash, zsh gibi kabuklar çekirdeğin parçası değildir.
//

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include "shell.h"
#include "process.h"
#include "scheduler.h"
#include "memory.h"
#include "fs.h"
#include "resource.h"
#include "metrics.h"

#define LINE_LEN     512
#define MAX_ARGS     8
#define MAX_RUN      10000   // 'run' sonsuz döngüye girmesin diye üst sınır
#define MAX_SOURCE   5       // iç içe 'source' derinliği sınırı (dosya kendini çağırırsa)

static int source_depth = 0;

/* =========================== YARDIMCILAR =========================== */

// Metni tam sayıya çevirir. Başarılıysa 1 döner, sonucu *out'a yazar.
// atoi yerine strtol kullanıyoruz çünkü atoi "abc"yi sessizce 0 yapar;
// strtol ise nerede durduğunu söyler (end), böylece hatalı girişi yakalarız.
static int parse_int(const char *s, int *out) {
    if (s == NULL || *s == '\0') return 0;
    char *end;
    long v = strtol(s, &end, 10);
    if (*end != '\0') return 0;   // sayıdan sonra fazladan karakter var → hata
    *out = (int)v;
    return 1;
}

// Adresi çevirir. Taban 0 = otomatik: "0x1000" onaltılık, "4096" onluk okunur.
static int parse_addr(const char *s, uint32_t *out) {
    if (s == NULL || *s == '\0') return 0;
    char *end;
    unsigned long v = strtoul(s, &end, 0);
    if (*end != '\0' || v > 0xFFFFFFFFul) return 0;
    *out = (uint32_t)v;
    return 1;
}

// pid metninden YAŞAYAN bir işlem bulur; bulamazsa hata yazıp NULL döner
static PCB *get_alive_proc(const char *s) {
    int pid;
    PCB *p = NULL;
    if (!parse_int(s, &pid) || (p = proc_find(pid)) == NULL) {
        printf("Hata: böyle bir işlem yok.\n");
        return NULL;
    }
    if (p->state == TERMINATED) {
        printf("Hata: P%d bitmiş.\n", pid);
        return NULL;
    }
    return p;
}

// Satırın ilk n kelimesini atlayıp kalan kısmı döndürür.
// 'write not.txt merhaba dünya' → n=2 ile "merhaba dünya" elde ederiz.
static const char *skip_words(const char *s, int n) {
    for (int k = 0; k < n; k++) {
        while (*s && isspace((unsigned char)*s)) s++;    // boşlukları geç
        while (*s && !isspace((unsigned char)*s)) s++;   // kelimeyi geç
    }
    while (*s && isspace((unsigned char)*s)) s++;
    return s;
}

static void print_mem_result(MemResult r) {
    if (r == MEM_PAGE_FAULT) printf("  (PAGE FAULT oldu: sayfa belleğe yüklendi)\n");
    if (r == MEM_SEGFAULT)   printf("Hata: SEGMENTATION FAULT, bu adres işleme ait değil.\n");
    if (r == MEM_NO_MEMORY)  printf("Hata: sayfa yüklenemedi (bellek/swap dolu).\n");
}

/* ============================== YARDIM ============================== */

static void cmd_help(void) {
    printf("İŞLEM / ZAMANLAMA\n");
    printf("  create <ad> <süre> [sayfa]   yeni işlem (süre = CPU tick, sayfa = kod boyutu, vars. %d)\n", DEFAULT_CODE_PAGES);
    printf("  ps                           işlem tablosu\n");
    printf("  tick                         saati 1 birim ilerlet\n");
    printf("  run [n]                      n tick çalıştır (n yoksa herkes bitene kadar)\n");
    printf("  kill <pid>                   işlemi sonlandır\n");
    printf("  quantum <n>                  Round Robin zaman dilimi\n");
    printf("  pfdelay <n>                  page fault'ta beklenen tick (0 = beklemesiz)\n");
    printf("BELLEK\n");
    printf("  mem [pid]                    fiziksel çerçeveler / işlemin sayfa tablosu\n");
    printf("  alloc <pid> <bayt>           işleme bellek ayır\n");
    printf("  free <pid> <adres>           ayrılan belleği geri ver\n");
    printf("  translate <pid> <adres>      sanal → fiziksel çeviriyi adım adım göster\n");
    printf("  memwrite <pid> <adres> <0-255>  bir bayt yaz\n");
    printf("  memread <pid> <adres>        bir bayt oku\n");
    printf("  memalgo fifo|lru             sayfa değiştirme algoritması\n");
    printf("DOSYA SİSTEMİ\n");
    printf("  ls | pwd | df                listele / bulunulan yer / disk durumu\n");
    printf("  mkdir <ad> | cd <ad|..|/>    klasör oluştur / klasör değiştir\n");
    printf("  touch <ad>                   boş dosya\n");
    printf("  write <ad> <metin...>        dosyaya yaz (üzerine)\n");
    printf("  append <ad> <metin...>       dosyanın sonuna ekle\n");
    printf("  cat <ad> | rm <ad>           oku / sil\n");
    printf("KAYNAK / DEADLOCK\n");
    printf("  res                          kaynaklar ve tahsis grafiği\n");
    printf("  res add <ad> <adet>          yeni kaynak tipi\n");
    printf("  request <pid> <kaynak> <n>   kaynak iste\n");
    printf("  release <pid> <kaynak> <n>   kaynak bırak\n");
    printf("  deadlock                     tespit algoritmasını çalıştır\n");
    printf("  recover                      deadlock'u kurban seçerek çöz\n");
    printf("DİĞER\n");
    printf("  stats                        performans ölçütleri\n");
    printf("  source <dosya>               komutları dosyadan çalıştır (senaryo)\n");
    printf("  help | exit\n");
}

/* ========================= İŞLEM KOMUTLARI ========================= */

static void cmd_create(int argc, char **argv) {
    int burst, pages = DEFAULT_CODE_PAGES;
    if (argc < 3 || !parse_int(argv[2], &burst) || burst <= 0 ||
        (argc >= 4 && (!parse_int(argv[3], &pages) || pages <= 0 || pages > 256))) {
        printf("Kullanım: create <ad> <süre> [sayfa 1-256]   örn: create A 5\n");
        return;
    }
    PCB *p = proc_create(argv[1], burst, pages, sched_clock());
    if (p == NULL) return;
    sched_admit(p);   // NEW → READY: hazır kuyruğuna gir
    printf("P%d (%s) oluşturuldu: süre=%d, kod=%d sayfa (0x%08X-0x%08X), durum=%s\n",
           p->pid, p->name, p->burst, pages,
           CODE_BASE, CODE_BASE + (uint32_t)pages * PAGE_SIZE - 1, state_name(p->state));
}

static void cmd_run(int argc, char **argv) {
    int n;
    if (argc >= 2) {
        if (!parse_int(argv[1], &n) || n <= 0) { printf("Kullanım: run [tick sayısı]\n"); return; }
        for (int i = 0; i < n; i++) sched_tick();
        return;
    }
    // Argüman yoksa: bütün işlemler bitene kadar.
    // Herkes kaynak bekliyorsa saat ilerlese de bir şey değişmez → dur ve uyar.
    int steps = 0;
    while (proc_count_alive() > 0 && steps < MAX_RUN) {
        if (sched_is_stuck()) {
            printf("!! Yaşayan bütün işlemler KAYNAK bekliyor, hiçbiri ilerleyemiyor.\n");
            printf("!! Bu bir DEADLOCK olabilir: 'deadlock' ile kontrol edin, 'recover' ile çözün.\n");
            return;
        }
        sched_tick();
        steps++;
    }
    if (proc_count_alive() == 0) printf("Tüm işlemler bitti.\n");
}

/* ========================= BELLEK KOMUTLARI ========================= */

static void cmd_mem(int argc, char **argv) {
    if (argc < 2) { mem_print_frames(); return; }
    PCB *p = get_alive_proc(argv[1]);
    if (p) mem_print_process(p);
}

static void cmd_alloc(int argc, char **argv) {
    int bytes;
    if (argc < 3 || !parse_int(argv[2], &bytes) || bytes <= 0) {
        printf("Kullanım: alloc <pid> <bayt>\n");
        return;
    }
    PCB *p = get_alive_proc(argv[1]);
    if (p == NULL) return;
    uint32_t v = mem_alloc(p, (uint32_t)bytes);
    if (v) {
        uint32_t pages = ((uint32_t)bytes + PAGE_SIZE - 1) / PAGE_SIZE;
        printf("P%d için %d bayt ayrıldı → %u sayfa, adres 0x%08X-0x%08X\n",
               p->pid, bytes, pages, v, v + pages * PAGE_SIZE - 1);
        printf("  (Sayfalar henüz fiziksel bellekte değil; ilk erişimde yüklenecek.)\n");
    }
}

static void cmd_free(int argc, char **argv) {
    uint32_t v;
    if (argc < 3 || !parse_addr(argv[2], &v)) { printf("Kullanım: free <pid> <adres>\n"); return; }
    PCB *p = get_alive_proc(argv[1]);
    if (p == NULL) return;
    if (mem_free(p, v)) printf("0x%08X adresindeki blok serbest bırakıldı.\n", v);
    else printf("Hata: P%d işleminde 0x%08X ile başlayan bir blok yok (alloc'un verdiği adresi kullanın).\n", p->pid, v);
}

static void cmd_translate(int argc, char **argv) {
    uint32_t v;
    if (argc < 3 || !parse_addr(argv[2], &v)) { printf("Kullanım: translate <pid> <adres>\n"); return; }
    PCB *p = get_alive_proc(argv[1]);
    if (p) mem_translate_verbose(p, v);
}

static void cmd_memwrite(int argc, char **argv) {
    uint32_t v;
    int val;
    if (argc < 4 || !parse_addr(argv[2], &v) || !parse_int(argv[3], &val) || val < 0 || val > 255) {
        printf("Kullanım: memwrite <pid> <adres> <0-255>\n");
        return;
    }
    PCB *p = get_alive_proc(argv[1]);
    if (p == NULL) return;
    MemResult r = mem_write(p, v, (uint8_t)val);
    if (r == MEM_OK || r == MEM_PAGE_FAULT) printf("P%d: [0x%08X] = %d yazıldı.\n", p->pid, v, val);
    print_mem_result(r);
}

static void cmd_memread(int argc, char **argv) {
    uint32_t v;
    if (argc < 3 || !parse_addr(argv[2], &v)) { printf("Kullanım: memread <pid> <adres>\n"); return; }
    PCB *p = get_alive_proc(argv[1]);
    if (p == NULL) return;
    uint8_t val = 0;
    MemResult r = mem_read(p, v, &val);
    if (r == MEM_OK || r == MEM_PAGE_FAULT) printf("P%d: [0x%08X] = %d\n", p->pid, v, val);
    print_mem_result(r);
}

/* ========================= KAYNAK KOMUTLARI ========================= */

static void cmd_res(int argc, char **argv) {
    int n;
    if (argc >= 2 && strcmp(argv[1], "add") == 0) {
        if (argc < 4 || !parse_int(argv[3], &n) || n <= 0) { printf("Kullanım: res add <ad> <adet>\n"); return; }
        if (res_add(argv[2], n) >= 0) printf("Kaynak eklendi: %s x%d\n", argv[2], n);
        return;
    }
    res_print();
}

// request ve release aynı argümanları alır; is_request ile hangisi olduğunu ayırıyoruz
static void cmd_req_rel(int argc, char **argv, int is_request) {
    int n;
    if (argc < 4 || !parse_int(argv[3], &n)) {
        printf("Kullanım: %s <pid> <kaynak adı veya no> <adet>\n", argv[0]);
        return;
    }
    PCB *p = get_alive_proc(argv[1]);
    if (p == NULL) return;
    int r = res_lookup(argv[2]);
    if (r < 0) { printf("Hata: '%s' adında kaynak yok ('res' ile bakın).\n", argv[2]); return; }

    if (is_request) res_request(p, r, n);
    else            res_release(p, r, n);
}

/* ============================== SOURCE ============================== */

static int exec_line(char *line);   // aşağıda tanımlı; cmd_source onu çağırıyor

static void cmd_source(const char *path) {
    if (source_depth >= MAX_SOURCE) { printf("Hata: çok fazla iç içe 'source'.\n"); return; }

    FILE *f = fopen(path, "r");   // "r" = okuma modunda aç
    if (f == NULL) {
        printf("Hata: '%s' açılamadı.\n", path);
        printf("  Xcode'da çalıştırıyorsanız: Edit Scheme > Run > Options > Working Directory\n");
        printf("  ayarını proje klasörü yapın ya da tam yol yazın (README'ye bakın).\n");
        return;
    }

    char buf[LINE_LEN];
    int  prev_comment = 1;   // önceki satır yorum muydu? (yorumların önüne boş satır koymak için)
    source_depth++;
    while (fgets(buf, sizeof buf, f) != NULL) {
        buf[strcspn(buf, "\r\n")] = '\0';   // satır sonu karakterini sil

        const char *s = buf;
        while (isspace((unsigned char)*s)) s++;
        if (*s == '\0') continue;   // boş satır

        if (*s == '#') {            // yorum satırı: açıklama olarak göster, çalıştırma
            if (!prev_comment) printf("\n");
            printf("%s\n", s);
            prev_comment = 1;
            continue;
        }
        prev_comment = 0;

        printf("os-sim> %s\n", buf);   // ekranda kullanıcı yazmış gibi görünsün
        if (!exec_line(buf)) break;    // dosyada 'exit' varsa sadece dosyayı bitir
    }
    source_depth--;
    fclose(f);
}

/* ========================= KOMUT YÖNLENDİRİCİ ========================= */

// Bir satırı çalıştırır. 'exit' gelirse 0, diğer her durumda 1 döner.
static int exec_line(char *line) {
    // 'write' gibi komutlar metnin tamamını (boşluklarıyla) istiyor.
    // strtok orijinal satırı bozduğu için önce bir kopyasını saklıyoruz.
    char raw[LINE_LEN];
    strncpy(raw, line, LINE_LEN - 1);
    raw[LINE_LEN - 1] = '\0';

    // Satırı kelimelere böl: argv[0] = komut, argv[1..] = argümanlar.
    // (main fonksiyonunun argc/argv'si ile aynı mantık)
    char *argv[MAX_ARGS];
    int   argc = 0;
    char *tok  = strtok(line, " \t\r\n");
    while (tok != NULL && argc < MAX_ARGS) {
        argv[argc++] = tok;
        tok = strtok(NULL, " \t\r\n");
    }
    if (argc == 0) return 1;   // boş satır

    const char *cmd = argv[0];
    int n;

    /* --- işlem --- */
    if      (strcmp(cmd, "help") == 0)    cmd_help();
    else if (strcmp(cmd, "exit") == 0)    return 0;
    else if (strcmp(cmd, "create") == 0)  cmd_create(argc, argv);
    else if (strcmp(cmd, "ps") == 0)      proc_print_table();
    else if (strcmp(cmd, "tick") == 0)    sched_tick();
    else if (strcmp(cmd, "run") == 0)     cmd_run(argc, argv);
    else if (strcmp(cmd, "kill") == 0) {
        PCB *p = (argc >= 2) ? get_alive_proc(argv[1]) : NULL;
        if (p) { sched_kill(p); printf("P%d sonlandırıldı.\n", p->pid); }
        else if (argc < 2) printf("Kullanım: kill <pid>\n");
    }
    else if (strcmp(cmd, "quantum") == 0) {
        if (argc >= 2 && parse_int(argv[1], &n) && n > 0) { sched_set_quantum(n); printf("Quantum = %d\n", n); }
        else printf("Kullanım: quantum <n>   (şu an: %d)\n", sched_get_quantum());
    }
    else if (strcmp(cmd, "pfdelay") == 0) {
        if (argc >= 2 && parse_int(argv[1], &n) && n >= 0) { sched_set_pf_delay(n); printf("Page fault bekleme = %d tick\n", n); }
        else printf("Kullanım: pfdelay <n>   (şu an: %d)\n", sched_get_pf_delay());
    }
    /* --- bellek --- */
    else if (strcmp(cmd, "mem") == 0)       cmd_mem(argc, argv);
    else if (strcmp(cmd, "alloc") == 0)     cmd_alloc(argc, argv);
    else if (strcmp(cmd, "free") == 0)      cmd_free(argc, argv);
    else if (strcmp(cmd, "translate") == 0) cmd_translate(argc, argv);
    else if (strcmp(cmd, "memwrite") == 0)  cmd_memwrite(argc, argv);
    else if (strcmp(cmd, "memread") == 0)   cmd_memread(argc, argv);
    else if (strcmp(cmd, "memalgo") == 0) {
        if (argc >= 2 && strcmp(argv[1], "fifo") == 0)     { mem_set_algo(ALGO_FIFO); printf("Algoritma: FIFO\n"); }
        else if (argc >= 2 && strcmp(argv[1], "lru") == 0) { mem_set_algo(ALGO_LRU);  printf("Algoritma: LRU\n"); }
        else printf("Kullanım: memalgo fifo|lru   (şu an: %s)\n", mem_algo_name());
    }
    /* --- dosya sistemi --- */
    else if (strcmp(cmd, "ls") == 0)    fs_ls();
    else if (strcmp(cmd, "pwd") == 0)   fs_pwd();
    else if (strcmp(cmd, "df") == 0)    fs_df();
    else if (strcmp(cmd, "mkdir") == 0) { if (argc >= 2) fs_mkdir(argv[1]); else printf("Kullanım: mkdir <ad>\n"); }
    else if (strcmp(cmd, "cd") == 0)    { if (argc >= 2) fs_cd(argv[1]);    else fs_cd("/"); }
    else if (strcmp(cmd, "touch") == 0) { if (argc >= 2) fs_touch(argv[1]); else printf("Kullanım: touch <ad>\n"); }
    else if (strcmp(cmd, "cat") == 0)   { if (argc >= 2) fs_cat(argv[1]);   else printf("Kullanım: cat <ad>\n"); }
    else if (strcmp(cmd, "rm") == 0)    { if (argc >= 2) fs_rm(argv[1]);    else printf("Kullanım: rm <ad>\n"); }
    else if (strcmp(cmd, "write") == 0 || strcmp(cmd, "append") == 0) {
        const char *text = skip_words(raw, 2);   // komut ve dosya adından sonrası
        if (argc < 3) printf("Kullanım: %s <dosya> <metin...>\n", cmd);
        else if (cmd[0] == 'w') fs_write(argv[1], text);
        else                    fs_append(argv[1], text);
    }
    /* --- kaynak / deadlock --- */
    else if (strcmp(cmd, "res") == 0)      cmd_res(argc, argv);
    else if (strcmp(cmd, "request") == 0)  cmd_req_rel(argc, argv, 1);
    else if (strcmp(cmd, "release") == 0)  cmd_req_rel(argc, argv, 0);
    else if (strcmp(cmd, "deadlock") == 0) deadlock_check();
    else if (strcmp(cmd, "recover") == 0)  deadlock_recover();
    /* --- diğer --- */
    else if (strcmp(cmd, "stats") == 0)  metrics_report();
    else if (strcmp(cmd, "source") == 0) { if (argc >= 2) cmd_source(argv[1]); else printf("Kullanım: source <dosya>\n"); }
    else printf("Bilinmeyen komut: %s  ('help' yazın)\n", cmd);

    return 1;
}

/* ============================ ANA DÖNGÜ ============================ */

void shell_source(const char *path) {
    cmd_source(path);
}

void shell_banner(void) {
    printf("=== Sanal İşletim Sistemi Simülatörü ===\n");
    printf("CPU: Round Robin (quantum=%d) | Bellek: %d çerçeve x 4 KB, 32-bit sanal adres | Disk: %d KB\n",
           sched_get_quantum(), NUM_FRAMES, DISK_BLOCKS * BLOCK_SIZE / 1024);
    printf("'help' yazarak komutları görebilirsiniz.\n\n");
}

void shell_run(void) {
    char line[LINE_LEN];

    while (1) {
        printf("os-sim> ");
        fflush(stdout);   // çıktı tamponda beklemesin, istem hemen görünsün

        if (fgets(line, sizeof line, stdin) == NULL) break;   // giriş bitti (Ctrl+D)
        if (!exec_line(line)) break;                          // 'exit'
    }
    printf("Simülatör kapatıldı.\n");
}
