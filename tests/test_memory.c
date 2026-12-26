// SPDX-FileCopyrightText: Copyright 2026 LuminesRecomp contributors
// SPDX-License-Identifier: GPL-2.0-or-later
/* Direct memory as Windows has it (private regions the GPU keeps): the game frees and makes texture
 * heaps of other sizes at each new skin. Random ones, and what is written in each must stay. */
#define _GNU_SOURCE
#undef NDEBUG
#include "runtime.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void runtime_restart(void) { abort(); }
int runtime_main_stack(void **low, size_t *size) { (void)low; (void)size; return 0; }
void runtime_memory_set_guest_chunk_private(int (*import)(uint64_t, uint64_t, void *));
void runtime_memory_set_guest_chunk_allocator(int (*alloc)(uint64_t, uint64_t));

typedef int32_t (ABI *Allocate)(int64_t, int64_t, uint64_t, uint64_t, int, int64_t *);
typedef int32_t (ABI *Map)(void **, uint64_t, int, int, int64_t, uint64_t);
typedef int32_t (ABI *Release)(uint64_t, uint64_t);
#define MiB (UINT64_C(1)<<20)
static uint64_t imported;
static int import(uint64_t phys, uint64_t size, void *pointer) { (void)phys; (void)pointer; imported+=size; return 0; }

int main(void) {
    const Allocate allocate=(Allocate)runtime_memory_resolve("rTXw65xmLIA#p#J");
    const Map map=(Map)runtime_memory_resolve("L-Q3LEjIbgA#p#J");
    const Release release=(Release)runtime_memory_resolve("MBuItvba6z8#p#J");
    assert(allocate && map && release);
    runtime_memory_set_guest_chunk_private(import);
    struct { int64_t phys; uint64_t size; uint64_t *at; uint64_t mark; } live[24]={0};
    uint64_t in_use=0, most=0;
    srand(1);
    for (uint64_t step=1; step<=4000; ++step) {
        const int i=rand()%24;
        if (live[i].size) {
            for (uint64_t k=0;k<live[i].size/8;k+=MiB/32) assert(live[i].at[k]==live[i].mark+k);
            assert(!release((uint64_t)live[i].phys,live[i].size));
            in_use-=live[i].size; live[i].size=0;
            continue;
        }
        static const uint64_t sizes[]={2,4,16,16,16,28,28,40};
        live[i].size=sizes[rand()%8]*MiB; live[i].at=NULL; live[i].mark=step<<32;
        assert(!allocate(0,INT64_MAX,live[i].size,2*MiB,0,&live[i].phys));
        assert(!map((void **)&live[i].at,live[i].size,0x33,0,live[i].phys,2*MiB));
        assert(live[i].at && (uintptr_t)live[i].at%(2*MiB)==0);
        for (uint64_t k=0;k<live[i].size/8;k+=MiB/32) { assert(live[i].at[k]==0); live[i].at[k]=live[i].mark+k; }
        in_use+=live[i].size; if (in_use>most) most=in_use;
    }
    fprintf(stderr,"private regions: at most %llu MiB in use, %llu MiB given to the GPU\n",
            (unsigned long long)(most/MiB),(unsigned long long)(imported/MiB));
    assert(imported<=3*most);
    return 0;
}
