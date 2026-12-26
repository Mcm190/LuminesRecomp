// SPDX-FileCopyrightText: Copyright 2026 LuminesRecomp contributors
// SPDX-License-Identifier: GPL-2.0-or-later
/* sceKernelInstallExceptionHandler / sceKernelRaiseException (libkernel_unity): Unity stops threads
 * with them while the garbage collector scans their stacks. The handler runs on the raised thread,
 * on its own stack, with the registers it was stopped with in a FreeBSD ucontext (the game's
 * PS4Util.prx reads the stack pointer at +0xf8). */
#define _GNU_SOURCE
#include "runtime.h"
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ucontext.h>
#define ERR(n) ((int32_t)(UINT32_C(0x80020000)|(n)))
#define SIGNALS 128
#define HOST_SIGNAL (SIGRTMIN+6)
typedef void (ABI *Handler)(int signal, void *context);
static Handler installed[SIGNALS];

typedef struct {
    uint64_t mask[8];                      /* sigset and padding: mcontext is at +0x40 */
    uint64_t onstack, rdi, rsi, rdx, rcx, r8, r9, rax, rbx, rbp, r10, r11, r12, r13, r14, r15;
    uint64_t trap, address, flags, error, rip, cs, rflags, rsp, ss;
    uint64_t rest[128];
} GuestContext;
_Static_assert(offsetof(GuestContext,rdi)==0x48 && offsetof(GuestContext,rip)==0xe0 && offsetof(GuestContext,rsp)==0xf8,"FreeBSD mcontext");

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
static ABI int32_t install(int number, Handler handler) {
    if (number<=0 || number>=SIGNALS || !handler) return ERR(22);
    if (installed[number]) return ERR(35);
    struct sigaction action={0};
    action.sa_sigaction=deliver; action.sa_flags=SA_SIGINFO|SA_RESTART;
    sigemptyset(&action.sa_mask);
    if (sigaction(HOST_SIGNAL,&action,NULL)) return ERR(22);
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
    const union sigval value={.sival_int=number};
    return pthread_sigqueue(host,HOST_SIGNAL,value) ? ERR(3) : 0;
}
static const RuntimeExport exports[]={
    {"sceKernelInstallExceptionHandler",install}, {"sceKernelRemoveExceptionHandler",remove_handler},
    {"sceKernelRaiseException",raise_on},
};
uintptr_t runtime_exception_resolve(const char *name) { return RUNTIME_LOOKUP(exports,name); }
