// SPDX-FileCopyrightText: Copyright 2026 bbport contributors
// SPDX-License-Identifier: GPL-2.0-or-later
/* Kernel semaphores: 32-bit IDs, counted tokens and FIFO waiters.
 * Priority-ordered semaphores are approximated by FIFO order. */
#define _GNU_SOURCE
#include "runtime.h"
#include "../gpu/shim/bb_env.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include <errno.h>
#include <time.h>
#define ERR(n) ((int32_t)(UINT32_C(0x80020000)|(n)))
typedef struct Waiter {
    int32_t need, result;
    int done;
    pthread_cond_t event;
    struct Waiter *next;
} Waiter;
/* Each semaphore has its own lock and its lookup takes none: Unity's garbage collector signals one
 * from threads it stopped anywhere, also inside another semaphore's calls. An id is a slot of the
 * table and the slot's use count; the objects are reused, never freed. */
typedef struct Sema {
    pthread_mutex_t lock;
    uint32_t id, attr; /* id 0: not in use */
    int32_t count, initial, maximum;
    unsigned active, uses;
    Waiter *first;
    struct Sema *next; /* of the unused ones */
} Sema;
enum { SLOT_BITS=16, SLOTS=1<<SLOT_BITS };
static _Atomic(Sema *) table[SLOTS];
static pthread_mutex_t unused_lock=PTHREAD_MUTEX_INITIALIZER;
static Sema *unused, **unused_tail=&unused;
static uint32_t slot_count;
static _Atomic size_t created, deleted, acquired, signaled, timed_out;
/* The semaphore, locked, or NULL. */
static Sema *hold(uint32_t id) {
    Sema *s=table[id&(SLOTS-1)];
    if (!id || !s) return NULL;
    pthread_mutex_lock(&s->lock);
    if (s->id==id) return s;
    pthread_mutex_unlock(&s->lock);
    return NULL;
}
static void retire(Sema *s) { /* its lock released */
    runtime_shared_lock(&unused_lock);
    s->next=NULL; *unused_tail=s; unused_tail=&s->next;
    runtime_shared_unlock(&unused_lock);
}
static void host_check(int e) {
    if (e) { fprintf(stderr,"STOP: semaphore host error %d\n",e); exit(21); }
}
static uint64_t now_ns(void) {
    struct timespec t;
    if (clock_gettime(RUNTIME_COND_CLOCK,&t)) { perror("clock_gettime"); exit(1); }
    return (uint64_t)t.tv_sec*1000000000+(uint64_t)t.tv_nsec;
}
static ABI int32_t sem_create(uint32_t *out,const char *name,uint32_t attr,
                              int32_t initial,int32_t maximum,const void *options) {
    if (!out || !name || attr>2 || initial<0 || maximum<=0 || initial>maximum) return ERR(22);
    if (options) { fputs("STOP: semaphore options are not implemented\n",stderr); exit(21); }
    runtime_shared_lock(&unused_lock);
    Sema *s=unused; uint32_t slot=0;
    if (s) { unused=s->next; if (!unused) unused_tail=&unused; }
    else if (slot_count<SLOTS-1) slot=++slot_count;
    runtime_shared_unlock(&unused_lock);
    if (!s && !slot) return ERR(28);
    if (!s) {
        s=calloc(1,sizeof(*s));
        if (!s) return ERR(12);
        pthread_mutex_init(&s->lock,NULL);
        s->id=slot; table[slot]=s;
    } else slot=s->attr;
    pthread_mutex_lock(&s->lock);
    s->uses=(s->uses+1)&0x7fff; /* ids stay positive */
    s->id=s->uses<<SLOT_BITS|slot; s->attr=attr; s->count=s->initial=initial; s->maximum=maximum; s->first=NULL;
    *out=s->id; ++created;
    pthread_mutex_unlock(&s->lock);
    if (bb_env("BB_TRACE_SEMA")) printf("Runtime: semaphore id=%u '%s', attr=%u, initial=%d, max=%d\n",*out,name,attr,initial,maximum);
    return 0;
}
static int32_t wait_count(uint32_t id,int32_t need,uint32_t *timeout,int block) {
    Sema *s=hold(id);
    int32_t result=0;
    if (!s) result=ERR(3);
    else if (need<=0 || need>s->maximum) result=ERR(22);
    else if (s->count>=need) { s->count-=need; ++acquired; }
    else if (!block) result=ERR(16);
    else if (timeout && !*timeout) { result=ERR(60); ++timed_out; }
    else {
        /* Priority-ordered semaphores (attr 2) are served FIFO: there is no
           PS4 priority scheduler, host threads run at equal priority. */
        if (bb_env("BB_TRACE_SEMA")) fprintf(stderr,"Runtime: blocking wait on semaphore %u (need %d, count %d)\n",id,need,s->count); /* deadlock diagnosis */
        Waiter w={.need=need};
        pthread_condattr_t attr;
        host_check(pthread_condattr_init(&attr));
        host_check(pthread_condattr_setclock(&attr,RUNTIME_COND_CLOCK));
        host_check(pthread_cond_init(&w.event,&attr));
        host_check(pthread_condattr_destroy(&attr));
        Waiter **tail=&s->first;
        while (*tail) tail=&(*tail)->next;
        *tail=&w; ++s->active;
        const uint64_t wait_start=runtime_wait_clock();
        uint64_t deadline=timeout ? now_ns()+(uint64_t)*timeout*1000 : 0;
        struct timespec end={.tv_sec=(time_t)(deadline/1000000000),.tv_nsec=(long)(deadline%1000000000)};
        while (!w.done) {
            int e=timeout ? pthread_cond_timedwait(&w.event,&s->lock,&end) : pthread_cond_wait(&w.event,&s->lock);
            if (e==ETIMEDOUT && !w.done) {
                Waiter **p=&s->first;
                while (*p!=&w) p=&(*p)->next;
                *p=w.next; w.result=ERR(60); w.done=1; ++timed_out;
            } else if (e!=ETIMEDOUT) host_check(e);
        }
        runtime_wait_note(2,runtime_wait_clock()-wait_start);
        result=w.result;
        if (!result) ++acquired;
        if (timeout) {
            uint64_t now=now_ns();
            *timeout=result ? 0 : (uint32_t)(now>=deadline ? 0 : (deadline-now)/1000);
        }
        host_check(pthread_cond_destroy(&w.event));
        if (!--s->active && s->id!=id) { /* deleted meanwhile, this was its last waiter */
            s->attr=id&(SLOTS-1);
            pthread_mutex_unlock(&s->lock); retire(s);
            return result;
        }
    }
    if (s) pthread_mutex_unlock(&s->lock);
    return result;
}
static ABI int32_t sem_wait(uint32_t id,int32_t need,uint32_t *timeout) { return wait_count(id,need,timeout,1); }
static ABI int32_t sem_poll(uint32_t id,int32_t need) { return wait_count(id,need,NULL,0); }
static ABI int32_t sem_signal(uint32_t id,int32_t count) {
    Sema *s=hold(id);
    int32_t result=0;
    if (!s) result=ERR(3);
    else if (count<=0 || count>s->maximum-s->count) result=ERR(22);
    else {
        s->count+=count; ++signaled;
        Waiter **p=&s->first;
        while (*p) {
            Waiter *w=*p;
            if (w->need>s->count) { p=&w->next; continue; }
            s->count-=w->need; *p=w->next; w->done=1;
            host_check(pthread_cond_signal(&w->event));
        }
    }
    if (s) pthread_mutex_unlock(&s->lock);
    return result;
}
static int32_t wake_all(Sema *s,int32_t result) {
    int32_t count=0;
    while (s->first) {
        Waiter *w=s->first; s->first=w->next;
        w->result=result; w->done=1; ++count;
        host_check(pthread_cond_signal(&w->event));
    }
    return count;
}
static ABI int32_t sem_cancel(uint32_t id,int32_t count,int32_t *waiters) {
    Sema *s=hold(id);
    int32_t result=0;
    if (!s) result=ERR(3);
    else if (count>s->maximum) result=ERR(22);
    else {
        int32_t n=wake_all(s,ERR(85));
        if (waiters) *waiters=n;
        s->count=count<0 ? s->initial : count;
    }
    if (s) pthread_mutex_unlock(&s->lock);
    return result;
}
static ABI int32_t sem_delete(uint32_t id) {
    Sema *s=hold(id);
    if (!s) return ERR(3);
    s->id=0; ++deleted;
    wake_all(s,ERR(13));
    const int last=!s->active;
    if (last) s->attr=id&(SLOTS-1); /* the slot, for its next use */
    pthread_mutex_unlock(&s->lock);
    if (last) retire(s);
    return 0;
}
/* Read-only test/diagnostic snapshot, not exposed to guest code. */
unsigned runtime_sema_waiters(uint32_t id) {
    Sema *s=hold(id); unsigned n=0;
    if (s) { for (Waiter *w=s->first;w;w=w->next) ++n; pthread_mutex_unlock(&s->lock); }
    return n;
}
uintptr_t runtime_sema_resolve(const char *name) {
    if (runtime_nid_is(name, "188x57JYp0g")) return (uintptr_t)sem_create;
    if (runtime_nid_is(name, "Zxa0VhQVTsk")) return (uintptr_t)sem_wait;
    if (runtime_nid_is(name, "4czppHBiriw")) return (uintptr_t)sem_signal;
    if (runtime_nid_is(name, "12wOHk8ywb0")) return (uintptr_t)sem_poll;
    if (runtime_nid_is(name, "4DM06U2BNEY")) return (uintptr_t)sem_cancel;
    if (runtime_nid_is(name, "R1Jvn8bSCW8")) return (uintptr_t)sem_delete;
    return 0;
}
void runtime_sema_report(void) {
    printf("Runtime: semaphores created=%zu, deleted=%zu, acquired=%zu, signals=%zu, timeouts=%zu\n",
           created,deleted,acquired,signaled,timed_out);
}
