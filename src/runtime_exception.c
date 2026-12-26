// SPDX-FileCopyrightText: Copyright 2026 LuminesRecomp contributors
// SPDX-License-Identifier: GPL-2.0-or-later
/* sceKernelInstallExceptionHandler / sceKernelRaiseException (libkernel_unity): Unity stops threads
 * with them while the garbage collector scans their stacks. The handler runs on the raised thread,
 * on its own stack, with the registers it was stopped with in a FreeBSD ucontext (the game's
 * PS4Util.prx reads the stack pointer at +0xf8). */
#define _GNU_SOURCE
#include "runtime.h"
#ifdef _WIN32
#include <windows.h>
#endif
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ucontext.h>
#define ERR(n) ((int32_t)(UINT32_C(0x80020000)|(n)))
#define SIGNALS 128
#ifndef _WIN32
#define HOST_SIGNAL (SIGRTMIN+6)
#endif
typedef void (ABI *Handler)(int signal, void *context);
static Handler installed[SIGNALS];

typedef struct {
    uint64_t mask[8];                      /* sigset and padding: mcontext is at +0x40 */
    uint64_t onstack, rdi, rsi, rdx, rcx, r8, r9, rax, rbx, rbp, r10, r11, r12, r13, r14, r15;
    uint64_t trap, address, flags, error, rip, cs, rflags, rsp, ss;
    uint64_t rest[128];
} GuestContext;
_Static_assert(offsetof(GuestContext,rdi)==0x48 && offsetof(GuestContext,rip)==0xe0 && offsetof(GuestContext,rsp)==0xf8,"FreeBSD mcontext");

#ifndef _WIN32
static void deliver(int host, siginfo_t *info, void *context) {
    (void)host;
    const int number=info->si_value.sival_int;
    if (runtime_critical.depth) { runtime_critical.pending=number; return; }
    const Handler handler=number>0 && number<SIGNALS ? installed[number] : NULL;
    if (!handler) return;
    const int32_t saved=*runtime_errno();
    greg_t *r=((ucontext_t *)context)->uc_mcontext.gregs;
    GuestContext c;
    memset(&c,0,sizeof(c));
#define COPY(field,reg) c.field=(uint64_t)r[reg]
    COPY(rdi,REG_RDI); COPY(rsi,REG_RSI); COPY(rdx,REG_RDX); COPY(rcx,REG_RCX); COPY(r8,REG_R8); COPY(r9,REG_R9);
    COPY(rax,REG_RAX); COPY(rbx,REG_RBX); COPY(rbp,REG_RBP); COPY(r10,REG_R10); COPY(r11,REG_R11); COPY(r12,REG_R12);
    COPY(r13,REG_R13); COPY(r14,REG_R14); COPY(r15,REG_R15); COPY(rip,REG_RIP); COPY(rflags,REG_EFL); COPY(rsp,REG_RSP);
#undef COPY
    handler(number,&c);
    *runtime_errno()=saved;
}
static void deliver_pending(int number) {
    const union sigval value={.sival_int=number};
    pthread_sigqueue(pthread_self(),HOST_SIGNAL,value);
}
static int host_start(void) {
    struct sigaction action={0};
    action.sa_sigaction=deliver; action.sa_flags=SA_SIGINFO|SA_RESTART;
    sigemptyset(&action.sa_mask);
    return sigaction(HOST_SIGNAL,&action,NULL)==0;
}
static int host_raise(void *thread, pthread_t host, int number) {
    (void)thread;
    const union sigval value={.sival_int=number};
    return pthread_sigqueue(host,HOST_SIGNAL,value)==0;
}
#else
/* Windows has no signals to run a handler on another thread, and one asleep in the system would not
 * get to it. A helper suspends the thread and runs the handler in its place: to the game it is that
 * thread (its handle, its TLS), and it runs on that thread's stack, below what is in use, where the
 * collector looks for what the thread holds. The handler returns when the collector is done, and
 * the thread goes on. One helper per stopped thread, kept for the next time. */
typedef struct Helper { HANDLE wake; void *thread; HANDLE host; int number; CONTEXT *registers; struct Helper *next; } Helper;
static pthread_mutex_t helpers_lock=PTHREAD_MUTEX_INITIALIZER;
static Helper *idle_helpers;
static void from_context(GuestContext *c, const CONTEXT *r) {
    memset(c,0,sizeof(*c));
    c->rdi=r->Rdi; c->rsi=r->Rsi; c->rdx=r->Rdx; c->rcx=r->Rcx; c->r8=r->R8; c->r9=r->R9; c->rax=r->Rax;
    c->rbx=r->Rbx; c->rbp=r->Rbp; c->r10=r->R10; c->r11=r->R11; c->r12=r->R12; c->r13=r->R13; c->r14=r->R14;
    c->r15=r->R15; c->rip=r->Rip; c->rflags=r->EFlags; c->rsp=r->Rsp;
}
static void handle_for(void *argument) {
    Helper *h=argument;
    CONTEXT all __attribute__((aligned(16)));
    memcpy(&all,h->registers,sizeof(all)); /* on the stack the collector reads, the vectors too */
    GuestContext c;
    from_context(&c,&all);
    runtime_thread_impersonate(h->thread);
    installed[h->number](h->number,&c);
    runtime_thread_impersonate(NULL);
    __asm__ volatile("" : : "r"(&all) : "memory");
}
/* Stopped in the game's code, or asleep: elsewhere it may hold a lock of the system's (its heap)
 * that the collector needs before it lets the thread go on. Runs until one of them is true. */
static int stop_safely(Helper *h, CONTEXT *r) {
    uint64_t rip=0, rsp=0; int same=0;
    for (int tries=0;;++tries) {
        if (SuspendThread(h->host)==(DWORD)-1) return 0; /* ended meanwhile */
        memset(r,0,sizeof(*r)); r->ContextFlags=CONTEXT_FULL;
        if (!GetThreadContext(h->host,r)) { ResumeThread(h->host); return 0; } /* waits until it has stopped */
        if (runtime_in_image(r->Rip)) return 1;
        same=r->Rip==rip && r->Rsp==rsp ? same+1 : 0;
        if (same>=3 || tries>=2000) return 1;
        rip=r->Rip; rsp=r->Rsp;
        ResumeThread(h->host);
        LARGE_INTEGER from, now, rate;
        QueryPerformanceFrequency(&rate); QueryPerformanceCounter(&from);
        do { SwitchToThread(); QueryPerformanceCounter(&now); } while ((now.QuadPart-from.QuadPart)*20000<rate.QuadPart); /* 50 us */
    }
}
static void stop_and_handle(Helper *h) {
    CONTEXT r __attribute__((aligned(16)));
    uint32_t id;
    while (!(id=runtime_thread_host_id(h->thread))) Sleep(1); /* created, not running yet */
    h->host=OpenThread(THREAD_SUSPEND_RESUME|THREAD_GET_CONTEXT|THREAD_QUERY_INFORMATION,FALSE,id);
    if (!h->host || !stop_safely(h,&r)) {
        printf("Runtime: thread %p (%u) could not be stopped: error %lu\n",h->thread,id,GetLastError());
        if (h->host) CloseHandle(h->host);
        return;
    }
    RuntimeCritical *critical=runtime_thread_critical(h->thread);
    if (critical->depth) {
        critical->pending=h->number; /* it runs the handler itself when it leaves */
    } else if (installed[h->number]) {
        h->registers=&r;
        void *low; size_t bytes;
        unsigned char *top=(unsigned char *)(uintptr_t)((r.Rsp-256)&~UINT64_C(63));
        if (runtime_thread_stack(h->thread,&low,&bytes) && top>(unsigned char *)low+64*1024 &&
            top<(unsigned char *)low+bytes) bb_run_on_stack(handle_for,h,low,top);
        else handle_for(h);
    }
    ResumeThread(h->host);
    CloseHandle(h->host);
}
static DWORD WINAPI helper_main(void *argument) {
    Helper *h=argument;
    for (;;) {
        WaitForSingleObject(h->wake,INFINITE);
        stop_and_handle(h);
        pthread_mutex_lock(&helpers_lock); h->next=idle_helpers; idle_helpers=h; pthread_mutex_unlock(&helpers_lock);
    }
    return 0;
}
static void deliver_pending(int number) {
    const Handler handler=installed[number];
    if (!handler) return;
    const int32_t saved=*runtime_errno();
    CONTEXT r __attribute__((aligned(16)));
    RtlCaptureContext(&r);
    GuestContext c;
    from_context(&c,&r);
    handler(number,&c);
    *runtime_errno()=saved;
}
static int host_start(void) { return 1; }
static int host_raise(void *thread, pthread_t host, int number) {
    (void)host;
    pthread_mutex_lock(&helpers_lock);
    Helper *h=idle_helpers;
    if (h) idle_helpers=h->next;
    pthread_mutex_unlock(&helpers_lock);
    if (!h) {
        if (!(h=calloc(1,sizeof(*h)))) return 0;
        h->wake=CreateEventW(NULL,FALSE,FALSE,NULL);
        HANDLE own=h->wake ? CreateThread(NULL,256*1024,helper_main,h,0,NULL) : NULL;
        if (!own) { if (h->wake) CloseHandle(h->wake); free(h); return 0; }
        CloseHandle(own);
    }
    h->thread=thread; h->number=number;
    return SetEvent(h->wake)!=0;
}
#endif
static ABI int32_t install(int number, Handler handler) {
    if (number<=0 || number>=SIGNALS || !handler) return ERR(22);
    if (installed[number]) return ERR(35);
    if (!host_start()) return ERR(22);
    installed[number]=handler; runtime_critical_deliver=deliver_pending;
    printf("Runtime: exception handler %d installed\n",number);
    return 0;
}
static ABI int32_t remove_handler(int number) {
    if (number<=0 || number>=SIGNALS) return ERR(22);
    installed[number]=NULL; return 0;
}
static ABI int32_t raise_on(void *thread, int number) {
    pthread_t host;
    if (number<=0 || number>=SIGNALS) return ERR(22);
    if (!runtime_thread_host(thread,&host)) return ERR(3);
    static _Atomic unsigned raised; const unsigned n=++raised;
    if (getenv("LM_GC_TRACE")) printf("GC: raise %u on %p host %lx\n",n,thread,(unsigned long)host);
    return host_raise(thread,host,number) ? 0 : ERR(3);
}
static const RuntimeExport exports[]={
    {"sceKernelInstallExceptionHandler",install}, {"sceKernelRemoveExceptionHandler",remove_handler},
    {"sceKernelRaiseException",raise_on},
};
uintptr_t runtime_exception_resolve(const char *name) { return RUNTIME_LOOKUP(exports,name); }
