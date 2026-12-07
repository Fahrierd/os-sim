//
//  main.c
//  os-sim
//
//  Created by Fahri Erdoğan on 6.12.2026.
//
//  Programın giriş noktası. "Bilgisayarı açmak" gibi düşünün:
//  önce bütün alt sistemler başlatılır (boot), sonra kabuk kullanıcıya açılır.
//

#include <stdlib.h>
#include "shell.h"
#include "scheduler.h"
#include "memory.h"
#include "fs.h"
#include "resource.h"

// argc = komut satırındaki kelime sayısı, argv = o kelimeler.
// "./ossim senaryo.txt" çalıştırılırsa argc=2, argv[1]="senaryo.txt" olur.
int main(int argc, const char *argv[]) {
    // 1) Alt sistemleri başlat
    mem_init();                  // fiziksel bellek ve swap boş
    fs_init();                   // disk boş, sadece kök klasör var
    res_init();                  // varsayılan kaynaklar (YAZICI, TARAYICI, DISK)
    sched_init(DEFAULT_QUANTUM);

    shell_banner();

    // 2) Komut satırında dosya verildiyse önce onları çalıştır
    //    (Xcode'da: Edit Scheme > Run > Arguments kısmından eklenebilir)
    for (int i = 1; i < argc; i++) shell_source(argv[i]);

    // 3) Etkileşimli kabuğu aç
    shell_run();
    return EXIT_SUCCESS;
}
