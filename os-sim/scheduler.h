//
//  scheduler.h
//  os-sim
//
//  Round Robin zamanlayıcı, simülasyon saati ve işlem durum geçişleri.
//
//  Durum geçişleri (hepsi bu modülde yapılır):
//
//     NEW --admit--> READY --dispatch--> RUNNING --bitti--> TERMINATED
//                      ^                   |   |
//                      |   quantum doldu   |   | page fault / kaynak yok
//                      +-------------------+   v
//                      +------wakeup------- WAITING
//

#ifndef SCHEDULER_H
#define SCHEDULER_H

#include "process.h"

void sched_init(int quantum);
void sched_set_quantum(int q);
int  sched_get_quantum(void);
void sched_set_pf_delay(int ticks);   // page fault'ta kaç tick beklensin
int  sched_get_pf_delay(void);
int  sched_clock(void);               // şu anki simülasyon zamanı

void sched_admit(PCB *p);                              // NEW -> READY
void sched_block(PCB *p, WaitReason why, int ticks);   // READY/RUNNING -> WAITING
void sched_wakeup(PCB *p);                             // WAITING -> READY
void sched_kill(PCB *p);                               // zorla TERMINATED
void sched_tick(void);                                 // saati 1 birim ilerlet

int  sched_is_stuck(void);   // yaşayan işlem var ama hiçbiri ilerleyemiyorsa 1 (deadlock şüphesi)

// Metrik modülünün okuduğu sayaçlar
int  sched_busy_ticks(void);
int  sched_context_switches(void);

#endif
