// SPDX-FileCopyrightText: Copyright 2026 LuminesRecomp contributors
// SPDX-License-Identifier: GPL-2.0-or-later
/* The game's own modules (IL2CPP code and Unity plugins). They are linked into the image ahead of
 * time (scripts/link_modules.py); "loading" one runs its initializer once, and its functions are
 * found by the hash of their names in the export list the linker wrote (out/modules.txt). */
#define _GNU_SOURCE
#include "runtime.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#define ERR(n) ((int32_t)(UINT32_C(0x80020000)|(n)))
#define FIRST_HANDLE 0x10

typedef struct { uint64_t eh_hdr, eh_frame, eh_size, code, code_size; } Unwind;
typedef struct { uint64_t base, size, init; int started; Unwind unwind; char file[128]; } Module;
typedef struct { unsigned module; char nid[12]; uint64_t offset; } Export;
static Module modules[16];
static Unwind program;
static size_t module_count, export_count, export_capacity;
static Export *exports_found;
static unsigned char *image;
static pthread_mutex_t lock;

static int by_nid(const void *a, const void *b) {
    const Export *x=a, *y=b;
    return x->module!=y->module ? (x->module<y->module ? -1 : 1) : strcmp(x->nid,y->nid);
}
int runtime_modules_configure(const char *path, unsigned char *base) {
    pthread_mutexattr_t recursive;
    pthread_mutexattr_init(&recursive);
    pthread_mutexattr_settype(&recursive,PTHREAD_MUTEX_RECURSIVE); /* an initializer may load another */
    pthread_mutex_init(&lock,&recursive);
    image=base;
    FILE *f=fopen(path,"r");
    if (!f) return -1;
    char line[512];
    while (fgets(line,sizeof(line),f)) {
        unsigned number; int started;
        unsigned long long a,b,c,u[5];
        char text[128];
        if (sscanf(line,"P %llx %llx %llx %llx %llx",&u[0],&u[1],&u[2],&u[3],&u[4])==5)
            program=(Unwind){u[0],u[1],u[2],u[3],u[4]};
        else if (sscanf(line,"M %u %d %llx %llx %llx %llx %llx %llx %llx %llx %127s",&number,&started,&a,&b,&c,
                   &u[0],&u[1],&u[2],&u[3],&u[4],text)==11 && number<16) {
            modules[number]=(Module){a,b,c,started,{u[0],u[1],u[2],u[3],u[4]},""};
            snprintf(modules[number].file,sizeof(modules[number].file),"%s",text);
            if (number>=module_count) module_count=number+1;
        } else if (sscanf(line,"E %u %127s %llx",&number,text,&a)==3 && strlen(text)==11) {
            if (export_count==export_capacity) {
                export_capacity=export_capacity ? export_capacity*2 : 4096;
                Export *more=realloc(exports_found,export_capacity*sizeof(*more));
                if (!more) { fclose(f); return -1; }
                exports_found=more;
            }
            Export *e=&exports_found[export_count++];
            e->module=number; e->offset=a; memcpy(e->nid,text,12);
        }
    }
    fclose(f);
    if (export_count) qsort(exports_found,export_count,sizeof(*exports_found),by_nid);
    printf("Runtime: %zu linked modules, %zu exports\n",module_count,export_count);
    return module_count ? 0 : -1;
}

/* SHA-1 of a short text (one or two blocks). */
static uint32_t rol(uint32_t v,int n) { return v<<n|v>>(32-n); }
static void sha1(const unsigned char *data,size_t length,unsigned char out[20]) {
    uint32_t h[5]={0x67452301,0xEFCDAB89,0x98BADCFE,0x10325476,0xC3D2E1F0};
    const size_t blocks=(length+8)/64+1;
    for (size_t block=0;block<blocks;++block) {
        unsigned char m[64]={0};
        const size_t at=block*64;
        if (at<length) memcpy(m,data+at,length-at<64 ? length-at : 64);
        if (length>=at && length<at+64) m[length-at]=0x80;
        if (block==blocks-1) for (int i=0;i<8;++i) m[63-i]=(unsigned char)((uint64_t)length*8>>(8*i));
        uint32_t w[80];
        for (int i=0;i<16;++i) w[i]=(uint32_t)m[i*4]<<24|(uint32_t)m[i*4+1]<<16|(uint32_t)m[i*4+2]<<8|m[i*4+3];
        for (int i=16;i<80;++i) w[i]=rol(w[i-3]^w[i-8]^w[i-14]^w[i-16],1);
        uint32_t a=h[0],b=h[1],c=h[2],d=h[3],e=h[4];
        for (int i=0;i<80;++i) {
            const uint32_t f=i<20 ? (b&c)|(~b&d) : i<40 ? b^c^d : i<60 ? (b&c)|(b&d)|(c&d) : b^c^d;
            const uint32_t k=i<20 ? 0x5A827999 : i<40 ? 0x6ED9EBA1 : i<60 ? 0x8F1BBCDC : 0xCA62C1D6;
            const uint32_t t=rol(a,5)+f+e+k+w[i];
            e=d; d=c; c=rol(b,30); b=a; a=t;
        }
        h[0]+=a; h[1]+=b; h[2]+=c; h[3]+=d; h[4]+=e;
    }
    for (int i=0;i<20;++i) out[i]=(unsigned char)(h[i/4]>>(24-8*(i%4)));
}
/* The name's NID, as scripts/prepare.py nid(). */
void runtime_nid_of(const char *name, char nid[12]) {
    static const unsigned char salt[16]={0x51,0x8d,0x64,0xa6,0x35,0xde,0xd8,0xc1,0xe6,0xb0,0x39,0xb1,0xc3,0xe5,0x52,0x30};
    static const char digits[]="ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+-";
    unsigned char text[512], digest[20];
    size_t length=strlen(name);
    if (length>sizeof(text)-16) length=sizeof(text)-16;
    memcpy(text,name,length); memcpy(text+length,salt,16);
    sha1(text,length+16,digest);
    uint64_t v=0;
    for (int i=7;i>=0;--i) v=v<<8|digest[i];
    for (int i=0;i<10;++i) nid[i]=digits[v>>(58-6*i)&63];
    nid[10]=digits[(v&15)<<2]; nid[11]=0;
}
static Module *by_handle(int32_t handle) {
    return handle>=FIRST_HANDLE && (size_t)(handle-FIRST_HANDLE)<module_count ? &modules[handle-FIRST_HANDLE] : NULL;
}
static const char *base_name(const char *path) { const char *s=strrchr(path,'/'); return s ? s+1 : path; }

static ABI int32_t load_start(const char *path,uint64_t args,const void *argp,uint32_t flags,const void *option,int32_t *result) {
    (void)flags; (void)option;
    if (!path) return ERR(14);
    for (size_t i=0;i<module_count;++i) {
        Module *m=&modules[i];
        if (strcasecmp(base_name(path),base_name(m->file))) continue;
        pthread_mutex_lock(&lock);
        int32_t r=0;
        if (!m->started) {
            m->started=1;
            printf("Runtime: starting module %s\n",m->file);
            r=((int32_t (ABI *)(uint64_t,const void *,const void *))(image+m->init))(args,argp,NULL);
            printf("Runtime: module %s started (%d)\n",m->file,r);
        }
        pthread_mutex_unlock(&lock);
        if (result) *result=r;
        return FIRST_HANDLE+(int32_t)i;
    }
    printf("Runtime: module not found: %s\n",path);
    return ERR(2);
}
static ABI int32_t stop_unload(int32_t handle,uint64_t args,const void *argp,uint32_t flags,const void *option,int32_t *result) {
    (void)args; (void)argp; (void)flags; (void)option;
    if (!by_handle(handle)) return ERR(3);
    if (result) *result=0;
    return 0; /* linked into the image: it stays */
}
static ABI int32_t find_symbol(int32_t handle,const char *name,void **out) {
    Module *m=by_handle(handle);
    if (!m) return ERR(3);
    if (!name || !out) return ERR(14);
    Export key={.module=(unsigned)(m-modules)};
    runtime_nid_of(name,key.nid);
    const Export *e=bsearch(&key,exports_found,export_count,sizeof(key),by_nid);
    if (!e) { printf("Runtime: %s has no %s\n",m->file,name); return ERR(3); }
    *out=image+e->offset;
    return 0;
}
typedef struct { uint64_t size; char name[256]; uint64_t eh_frame_hdr, eh_frame, eh_frame_size, code, code_size; } UnwindInfo;
static ABI int32_t info_for_unwind(uint64_t address,int32_t flags,UnwindInfo *info) {
    if (!info) return ERR(14);
    if (flags<1 || flags>2 || info->size<sizeof(*info)) return ERR(22);
    const uint64_t offset=address-(uint64_t)(uintptr_t)image;
    const Unwind *u=offset-program.code<program.code_size ? &program : NULL;
    const char *name="eboot.bin";
    for (size_t i=0;!u && i<module_count;++i)
        if (offset-modules[i].unwind.code<modules[i].unwind.code_size) { u=&modules[i].unwind; name=base_name(modules[i].file); }
    if (!u) return ERR(3);
    const uint64_t base=(uint64_t)(uintptr_t)image;
    memset(info->name,0,sizeof(info->name));
    snprintf(info->name,sizeof(info->name),"%s",name);
    info->eh_frame_hdr=u->eh_hdr ? base+u->eh_hdr : 0; info->eh_frame=u->eh_frame ? base+u->eh_frame : 0;
    info->eh_frame_size=u->eh_size; info->code=base+u->code; info->code_size=u->code_size;
    return 0;
}
static const RuntimeExport exports[]={
    {"sceKernelLoadStartModule",load_start}, {"sceKernelStopUnloadModule",stop_unload},
    {"sceKernelDlsym",find_symbol}, {"sceKernelGetModuleInfoForUnwind",info_for_unwind},
};
uintptr_t runtime_modules_resolve(const char *name) { return RUNTIME_LOOKUP(exports,name); }
