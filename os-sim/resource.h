//
//  resource.h
//  os-sim
//
//  Kaynak tahsisi ve deadlock (kilitlenme) tespiti.
//
//  KAYNAK nedir? Aynı anda sınırlı sayıda işlemin kullanabileceği şey:
//  yazıcı, tarayıcı, disk sürücüsü gibi. Her kaynak tipinin belli sayıda
//  "örneği" (instance) vardır, örn. 2 tane disk.
//
//  DEADLOCK nedir? İki (veya daha fazla) işlemin birbirinin elindekini
//  bekleyip sonsuza kadar takılması:
//      P1 yazıcıyı tutuyor, tarayıcıyı bekliyor
//      P2 tarayıcıyı tutuyor, yazıcıyı bekliyor   → ikisi de asla ilerleyemez.
//

#ifndef RESOURCE_H
#define RESOURCE_H

#include "process.h"

void        res_init(void);                         // varsayılan kaynakları oluşturur
int         res_add(const char *name, int count);   // yeni kaynak tipi; index ya da -1
int         res_lookup(const char *name_or_index);  // "YAZICI" veya "0" → index, yoksa -1
int         res_count(void);
const char *res_name(int r);

void res_request(PCB *p, int r, int n);   // p, r tipinden n tane istiyor
void res_release(PCB *p, int r, int n);   // p, r tipinden n tane bırakıyor
void res_release_all(PCB *p);             // işlem biterken hepsini bırak

void res_print(void);        // kaynak durumu + kim neyi tutuyor/bekliyor
void deadlock_check(void);   // tespit algoritmasını adım adım çalıştır, sonucu yaz
void deadlock_recover(void); // deadlock varsa kurban seçip öldürerek çöz

#endif
