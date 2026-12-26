// SPDX-FileCopyrightText: Copyright 2026 LuminesRecomp contributors
// SPDX-License-Identifier: GPL-2.0-or-later
/* Kernel event flags (64 bits, AND/OR waits, optional clearing) and POSIX semaphores. */
#define _GNU_SOURCE
#include "runtime.h"
#include <errno.h>
#include <limits.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define ERR(n) ((int32_t)(UINT32_C(0x80020000)|(n)))
enum { WAIT_AND=1, WAIT_OR=2, CLEAR_ALL=0x10, CLEAR_PATTERN=0x20, ATTR_SINGLE=0x10 };
typedef struct {
    pthread_mutex_t lock; pthread_cond_t changed;
    uint64_t bits;
    uint32_t attr, waiting, cancels;
    int deleted;
} EventFlag;

static void deadline_after(struct timespec *t,uint64_t usec) {
    clock_gettime(RUNTIME_COND_CLOCK,t);
    t->tv_sec+=(time_t)(usec/1000000); t->tv_nsec+=(long)(usec%1000000*1000);
    if (t->tv_nsec>=1000000000) { t->tv_nsec-=1000000000; ++t->tv_sec; }
}
static void cond_setup(pthread_cond_t *cond) {
    pthread_condattr_t a;
    pthread_condattr_init(&a); pthread_condattr_setclock(&a,RUNTIME_COND_CLOCK);
    pthread_cond_init(cond,&a); pthread_condattr_destroy(&a);
}
static ABI int32_t flag_create(EventFlag **out,const char *name,uint32_t attr,uint64_t bits,const void *option) {
    if (!out || !name || option) return ERR(22);
    EventFlag *f=calloc(1,sizeof(*f));
    if (!f) return ERR(12);
    pthread_mutex_init(&f->lock,NULL); cond_setup(&f->changed);
    f->bits=bits; f->attr=attr; *out=f;
    return 0;
}
static ABI int32_t flag_delete(EventFlag *f) {
    if (!f) return ERR(3);
    pthread_mutex_lock(&f->lock);
    f->deleted=1; pthread_cond_broadcast(&f->changed);
    while (f->waiting) pthread_cond_wait(&f->changed,&f->lock);
    pthread_mutex_unlock(&f->lock);
    pthread_cond_destroy(&f->changed); pthread_mutex_destroy(&f->lock); free(f);
    return 0;
}
static int take(EventFlag *f,uint64_t pattern,uint32_t mode,uint64_t *result) {
    const uint64_t hit=f->bits&pattern;
    if (mode&WAIT_AND ? hit!=pattern : !hit) return 0;
    if (result) *result=f->bits;
    if (mode&CLEAR_ALL) f->bits=0; else if (mode&CLEAR_PATTERN) f->bits&=~pattern;
    return 1;
}
static int valid(uint64_t pattern,uint32_t mode) {
    const uint32_t how=mode&0xf, clear=mode&0xf0;
    return pattern && (how==WAIT_AND || how==WAIT_OR) && (!clear || clear==CLEAR_ALL || clear==CLEAR_PATTERN);
}
static ABI int32_t flag_wait(EventFlag *f,uint64_t pattern,uint32_t mode,uint64_t *result,uint32_t *timeout) {
    if (!f) return ERR(3);
    if (!valid(pattern,mode)) return ERR(22);
    struct timespec end;
    if (timeout) deadline_after(&end,*timeout);
    int32_t r=0;
    pthread_mutex_lock(&f->lock);
    if (f->attr&ATTR_SINGLE && f->waiting) { pthread_mutex_unlock(&f->lock); return ERR(1); }
    const uint32_t cancels=f->cancels;
    ++f->waiting;
    while (!take(f,pattern,mode,result)) {
        if (f->deleted) { r=ERR(13); break; }
        if (f->cancels!=cancels) { r=ERR(85); break; }
        if ((timeout ? pthread_cond_timedwait(&f->changed,&f->lock,&end) : pthread_cond_wait(&f->changed,&f->lock))==ETIMEDOUT) {
            if (!take(f,pattern,mode,result)) { r=ERR(60); if (result) *result=f->bits; *timeout=0; }
            break;
        }
    }
    --f->waiting;
    if (f->deleted) pthread_cond_broadcast(&f->changed);
    pthread_mutex_unlock(&f->lock);
    return r;
}
static ABI int32_t flag_poll(EventFlag *f,uint64_t pattern,uint32_t mode,uint64_t *result) {
    if (!f) return ERR(3);
    if (!valid(pattern,mode)) return ERR(22);
    pthread_mutex_lock(&f->lock);
    const int hit=take(f,pattern,mode,result);
    if (!hit && result) *result=f->bits;
    pthread_mutex_unlock(&f->lock);
    return hit ? 0 : ERR(16);
}
static ABI int32_t flag_set(EventFlag *f,uint64_t bits) {
    if (!f) return ERR(3);
    pthread_mutex_lock(&f->lock);
    f->bits|=bits; pthread_cond_broadcast(&f->changed);
    pthread_mutex_unlock(&f->lock);
    return 0;
}
static ABI int32_t flag_clear(EventFlag *f,uint64_t keep) {
    if (!f) return ERR(3);
    pthread_mutex_lock(&f->lock); f->bits&=keep; pthread_mutex_unlock(&f->lock);
    return 0;
}
static ABI int32_t flag_cancel(EventFlag *f,uint64_t bits,int32_t *waiters) {
    if (!f) return ERR(3);
    pthread_mutex_lock(&f->lock);
    if (waiters) *waiters=(int32_t)f->waiting;
    f->bits=bits; ++f->cancels; pthread_cond_broadcast(&f->changed);
    pthread_mutex_unlock(&f->lock);
    return 0;
}

/* sem_t holds a pointer to this. */
typedef struct { pthread_mutex_t lock; pthread_cond_t posted; int32_t count; } Sem;
static int32_t failed(int e) { *runtime_errno()=runtime_guest_errno(e); return -1; }
static ABI int32_t sem_make(Sem **s,int32_t shared,uint32_t value) {
    (void)shared;
    if (!s || value>INT_MAX) return failed(EINVAL);
    Sem *n=calloc(1,sizeof(*n));
    if (!n) return failed(ENOSPC);
    pthread_mutex_init(&n->lock,NULL); cond_setup(&n->posted); n->count=(int32_t)value; *s=n;
    return 0;
}
static ABI int32_t sem_end(Sem **s) {
    if (!s || !*s) return failed(EINVAL);
    pthread_cond_destroy(&(*s)->posted); pthread_mutex_destroy(&(*s)->lock); free(*s); *s=NULL;
    return 0;
}
static ABI int32_t sem_give(Sem **s) {
    if (!s || !*s) return failed(EINVAL);
    pthread_mutex_lock(&(*s)->lock); ++(*s)->count; pthread_cond_signal(&(*s)->posted); pthread_mutex_unlock(&(*s)->lock);
    return 0;
}
static ABI int32_t sem_take(Sem **s) {
    if (!s || !*s) return failed(EINVAL);
    pthread_mutex_lock(&(*s)->lock);
    while (!(*s)->count) pthread_cond_wait(&(*s)->posted,&(*s)->lock);
    --(*s)->count; pthread_mutex_unlock(&(*s)->lock);
    return 0;
}
static ABI int32_t sem_try(Sem **s) {
    if (!s || !*s) return failed(EINVAL);
    pthread_mutex_lock(&(*s)->lock);
    const int got=(*s)->count>0;
    if (got) --(*s)->count;
    pthread_mutex_unlock(&(*s)->lock);
    return got ? 0 : failed(EAGAIN);
}
static const RuntimeExport exports[]={
    {"sceKernelCreateEventFlag",flag_create}, {"sceKernelDeleteEventFlag",flag_delete},
    {"sceKernelWaitEventFlag",flag_wait}, {"sceKernelPollEventFlag",flag_poll},
    {"sceKernelSetEventFlag",flag_set}, {"sceKernelClearEventFlag",flag_clear},
    {"sceKernelCancelEventFlag",flag_cancel},
    {"sem_init",sem_make}, {"sem_destroy",sem_end}, {"sem_post",sem_give}, {"sem_wait",sem_take}, {"sem_trywait",sem_try},
};
uintptr_t runtime_eventflag_resolve(const char *name) { return RUNTIME_LOOKUP(exports,name); }
