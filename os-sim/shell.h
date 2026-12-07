//
//  shell.h
//  os-sim
//
//  Komut satırı: kullanıcıdan komut okur ve ilgili modüle yönlendirir.
//

#ifndef SHELL_H
#define SHELL_H

void shell_banner(void);               // açılış mesajı
void shell_source(const char *path);   // bir senaryo dosyasındaki komutları çalıştır
void shell_run(void);                  // etkileşimli komut döngüsü

#endif
