// SPDX-FileCopyrightText: Copyright 2026 LuminesRecomp contributors
// SPDX-License-Identifier: GPL-2.0-or-later
/* What Unity's PS4 player and the game's plugins ask for beyond Bloodborne's calls. The console it
 * describes is offline and has no VR headset, camera, Move controller or 3D audio device: those
 * libraries answer with their own "not there" errors. Unknown functions still stop. */
#define _GNU_SOURCE
#include "runtime.h"
#include "../gpu/shim/bb_env.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <arpa/inet.h>
#include <sys/random.h>
#include <time.h>
#include <unistd.h>
#define ERR(n) ((int32_t)(UINT32_C(0x80020000)|(n)))

static int32_t failed(int guest_errno) { *runtime_errno()=guest_errno; return -1; }
static ABI int32_t ok(void) { return 0; }

/* ---- Absent devices and services ---- */
static ABI int32_t no_hmd(void) { return (int32_t)0x81110006; }        /* HMD: device disconnected */
static ABI int32_t no_hmd_dialog(void) { return (int32_t)0x80B80003; } /* dialog: not initialized */
static ABI int32_t no_tracker(void) { return (int32_t)0x81260801; }
static ABI int32_t no_camera(void) { return (int32_t)0x802E0001; }
static ABI int32_t camera_attached(int32_t index) { (void)index; return 0; }
static ABI int32_t no_move(void) { return (int32_t)0x80EE0001; }
static ABI int32_t no_audio3d(void) { return (int32_t)0x80EA0002; }
static ABI int32_t no_social(void) { return (int32_t)0x80B80003; }
static ABI int32_t no_network(void) { return (int32_t)0x80431063; }
static ABI int32_t signed_out(void) { return (int32_t)0x80550006; }
static ABI int32_t remoteplay_status(int32_t user,int32_t *status) { (void)user; if (status) *status=0; return 0; }
static ABI int32_t zero(void) { return 0; }
/* A PS4 Pro (BB_PRO_MODE=1): the game then draws in 3840x2160. */
static ABI int32_t neo_mode(void) { return bb_env_on("BB_PRO_MODE"); }
/* Memory pool statistics (network libraries): four sizes, nothing in use. */
static ABI int32_t pool_stats_1(uint64_t *stats) { if (stats) memset(stats,0,32); return 0; }
static ABI int32_t pool_stats_2(int32_t id,uint64_t *stats) { (void)id; return pool_stats_1(stats); }
static ABI int32_t parse_time(uint64_t *tick,const char *text) { (void)tick; (void)text; return (int32_t)0x80B50001; }

/* ---- Sockets: the network cable is out ---- */
static ABI int32_t no_socket(void) { return failed(50); } /* ENETDOWN */

/* ---- libkernel ---- */
static ABI uint32_t sleep_seconds(uint32_t seconds) { struct timespec t={seconds,0}; nanosleep(&t,NULL); return 0; }
typedef struct { int32_t minutes_west, dst; } Zone;
typedef struct { int64_t seconds; int32_t west_seconds, dst_seconds; } ZoneSeconds;
static long utc_offset(int64_t when,int *dst) {
    time_t t=(time_t)when; struct tm local;
    localtime_r(&t,&local);
    if (dst) *dst=local.tm_isdst>0;
    return (long)RUNTIME_TM_GMTOFF(local);
}
static ABI int32_t utc_to_local(int64_t utc,int64_t *local,ZoneSeconds *zone,int32_t *dst_seconds) {
    if (!local) return ERR(14);
    int dst=0; const long offset=utc_offset(utc,&dst);
    *local=utc+offset;
    if (zone) *zone=(ZoneSeconds){utc,(int32_t)-(offset-(dst ? 3600 : 0)),dst ? 3600 : 0};
    if (dst_seconds) *dst_seconds=dst ? 3600 : 0;
    return 0;
}
static ABI int32_t local_to_utc(int64_t local,int64_t unused,int64_t *utc,Zone *zone,int32_t *dst_seconds) {
    (void)unused;
    if (!utc) return ERR(14);
    int dst=0; long offset=utc_offset(local,&dst);
    offset=utc_offset(local-offset,&dst);
    *utc=local-offset;
    if (zone) *zone=(Zone){(int32_t)(-offset/60),dst};
    if (dst_seconds) *dst_seconds=dst ? 3600 : 0;
    return 0;
}
static ABI int32_t uuid_create(unsigned char *uuid) {
    if (!uuid) return ERR(22);
    if (getrandom(uuid,16,0)!=16) return ERR(5);
    uuid[7]=(unsigned char)((uuid[7]&0x0f)|0x40); uuid[8]=(unsigned char)((uuid[8]&0x3f)|0x80);
    return 0;
}
static ABI int64_t getdents_sce(int fd,char *buffer,uint64_t size) {
    int64_t base=0; const int64_t r=runtime_file_getdents(fd,buffer,size,&base);
    return r<0 ? ERR(runtime_guest_errno((int)-r)) : r;
}
static ABI int32_t file_control(int fd,int command,int64_t argument) {
    (void)fd; (void)argument;
    return command==3 || command==4 || command==1 || command==2 ? 0 : failed(22); /* flags: none */
}
static ABI int32_t segment_info(uint64_t info[2]) { if (!info) return ERR(14); info[0]=info[1]=0; return 0; }
static ABI int32_t nano_sleep(const struct timespec *want,struct timespec *left) { return nanosleep(want,left) ? failed(4) : 0; }
static ABI int32_t text_to_address(int family,const char *text,void *out) { return family==2 ? inet_pton(AF_INET,text,out) : family==28 ? inet_pton(AF_INET6,text,out) : failed(47); }
static ABI const char *address_to_text(int family,const void *in,char *out,uint32_t size) {
    return inet_ntop(family==28 ? AF_INET6 : AF_INET,in,out,size);
}

/* The tables libc's heaps list themselves in for memory tools. */
typedef struct { uint64_t size; uint32_t flags, segment_info; uint64_t *id_mask, *states; } HeapTrace;
static ABI void heap_trace(HeapTrace *info) {
    static uint64_t id_mask, states[64];
    if (!info) return;
    info->segment_info=0; info->id_mask=&id_mask; info->states=states;
}

/* ---- AppContent: temporary storage ---- */
static ABI int32_t temp_mount(uint32_t option,char *point) {
    (void)option;
    if (!point) return (int32_t)0x80D90002;
    memset(point,0,16); strcpy(point,"/temp0"); return 0;
}
static ABI int32_t space_kb(const char *point,uint64_t *kb) { (void)point; if (!kb) return (int32_t)0x80D90002; *kb=1048576; return 0; }

/* ---- UserService / SystemService ---- */
static ABI int32_t user_color(int32_t user,int32_t *color) { (void)user; if (!color) return (int32_t)0x80960005; *color=0; return 0; }
static ABI int32_t safe_area(float *info) {
    if (!info) return (int32_t)0x80A10003;
    memset(info,0,132); info[0]=1.0f; return 0; /* the whole screen */
}
static ABI int32_t load_exec(const char *path,char *const argv[]) {
    (void)argv; printf("Runtime: the game asked to start %s: quitting\n",path ? path : "?");
    runtime_report(); fflush(NULL); _exit(0);
}
static ABI int32_t abnormal(const void *info) { (void)info; fputs("Runtime: the game reported an abnormal termination\n",stderr); return 0; }

static const RuntimeExport exports[]={
    {"sceHmdInitialize315",no_hmd}, {"sceHmdTerminate",ok}, {"sceHmdOpen",no_hmd}, {"sceHmdClose",ok},
    {"sceHmdGetDeviceInformation",no_hmd}, {"sceHmdGetDeviceInformationByHandle",no_hmd}, {"sceHmdGetFieldOfView",no_hmd},
    {"sceHmdReprojectionClearUserEventStart",no_hmd}, {"sceHmdReprojectionFinalize",ok},
    {"sceHmdReprojectionInitialize",no_hmd}, {"sceHmdReprojectionQueryGarlicBuffAlign",zero},
    {"sceHmdReprojectionQueryGarlicBuffSize",zero}, {"sceHmdReprojectionQueryOnionBuffAlign",zero},
    {"sceHmdReprojectionQueryOnionBuffSize",zero}, {"sceHmdReprojectionSetDisplayBuffers",no_hmd},
    {"sceHmdReprojectionSetOutputMinColor",no_hmd}, {"sceHmdReprojectionSetUserEventEnd",no_hmd},
    {"sceHmdReprojectionSetUserEventStart",no_hmd}, {"sceHmdReprojectionStartMultilayer",no_hmd},
    {"sceHmdReprojectionStop",ok}, {"sceHmdReprojectionUnsetDisplayBuffers",ok},
    {"sceHmdSetupDialogInitialize",no_hmd_dialog}, {"sceHmdSetupDialogOpen",no_hmd_dialog},
    {"sceHmdSetupDialogClose",no_hmd_dialog}, {"sceHmdSetupDialogTerminate",no_hmd_dialog},
    {"sceHmdSetupDialogGetResult",no_hmd_dialog}, {"sceHmdSetupDialogUpdateStatus",zero},
    {"sceVrTrackerGetPlayAreaWarningInfo",no_tracker}, {"sceVrTrackerGetResult",no_tracker},
    {"sceVrTrackerGetTime",no_tracker}, {"sceVrTrackerGpuSubmit",no_tracker},
    {"sceVrTrackerGpuWaitAndCpuProcess",no_tracker}, {"sceVrTrackerInit",no_tracker},
    {"sceVrTrackerQueryMemory",no_tracker}, {"sceVrTrackerRecalibrate",no_tracker},
    {"sceVrTrackerRegisterDevice",no_tracker}, {"sceVrTrackerResetOrientationRelative",no_tracker},
    {"sceVrTrackerTerm",ok}, {"sceVrTrackerUnregisterDevice",no_tracker},
    {"sceVrTrackerUpdateMotionSensorData",no_tracker},
    {"sceCameraOpen",no_camera}, {"sceCameraClose",no_camera}, {"sceCameraStart",no_camera},
    {"sceCameraIsAttached",camera_attached}, {"sceCameraGetFrameData",no_camera},
    {"sceCameraIsValidFrameData",zero}, {"sceCameraSetConfig",no_camera}, {"sceCameraSetVideoSync",no_camera},
    {"sceMoveInit",no_move}, {"sceMoveTerm",ok}, {"sceMoveOpen",no_move}, {"sceMoveGetDeviceInfo",no_move},
    {"sceMoveReadStateRecent",no_move}, {"sceMoveSetLightSphere",no_move}, {"sceMoveSetVibration",no_move},
    {"sceAudio3dInitialize",no_audio3d}, {"sceAudio3dTerminate",ok}, {"sceAudio3dPortOpen",no_audio3d},
    {"sceAudio3dPortClose",no_audio3d}, {"sceAudio3dPortFlush",no_audio3d},
    {"sceAudio3dObjectReserve",no_audio3d}, {"sceAudio3dObjectSetAttributes",no_audio3d},
    {"sceSocialScreenInitialize",no_social}, {"sceSocialScreenTerminate",ok}, {"sceSocialScreenSetMode",no_social},
    {"sceSocialScreenOpenSeparateMode",no_social}, {"sceSocialScreenCloseSeparateMode",no_social},
    {"sceRemoteplayInitialize",ok}, {"sceRemoteplayApprove",ok}, {"sceRemoteplayProhibit",ok},
    {"sceRemoteplayProhibitStreaming",ok}, {"sceRemoteplayGetConnectionStatus",remoteplay_status},
    {"sceImeKeyboardOpen",no_social}, {"sceImeKeyboardClose",ok}, {"sceImeUpdate",ok},
    {"sceWebBrowserDialogInitialize",no_social}, {"sceWebBrowserDialogOpen",no_social},
    {"sceWebBrowserDialogTerminate",no_social}, {"sceWebBrowserDialogUpdateStatus",zero},
    {"sceHttpCreateConnection",no_network}, {"sceHttpCreateRequest",no_network}, {"sceHttpCreateRequest2",no_network},
    {"sceHttpGetAllResponseHeaders",no_network}, {"sceHttpSetAuthEnabled",ok}, {"sceHttpSetAuthInfoCallback",ok},
    {"sceHttpSetChunkedTransferEnabled",ok}, {"sceHttpSetRecvTimeOut",ok}, {"sceHttpSetRedirectCallback",ok},
    {"sceHttpSetSendTimeOut",ok}, {"sceHttpUriParse",no_network}, {"sceHttpsLoadCert",ok}, {"sceHttpsSetSslCallback",ok},
    {"sceNetCtlInit",ok}, {"sceNetGetSockInfo",no_network}, {"sceNpGetAccountIdA",signed_out},
    {"sceNpWebApiCreateContextA",signed_out}, {"sceNpWebApiSendRequest2",signed_out},
    {"accept",no_socket}, {"bind",no_socket}, {"connect",no_socket}, {"getpeername",no_socket}, {"getsockname",no_socket},
    {"getsockopt",no_socket}, {"listen",no_socket}, {"recv",no_socket}, {"recvfrom",no_socket}, {"recvmsg",no_socket},
    {"select",no_socket}, {"send",no_socket}, {"sendmsg",no_socket}, {"sendto",no_socket}, {"setsockopt",no_socket},
    {"shutdown",no_socket}, {"socket",no_socket},
    {"inet_pton",text_to_address}, {"inet_ntop",address_to_text}, {"_nanosleep",nano_sleep},
    {"sceUserServiceRegisterEventCallback",ok}, {"sceUserServiceUnregisterEventCallback",ok},
    {"sceRtcParseDateTime",parse_time},
    {"sceLibcHeapGetTraceInfo",heap_trace},
    {"sceKernelInternalMemoryGetModuleSegmentInfo",segment_info},
    {"fcntl",file_control}, {"chmod",ok}, {"sceKernelUtimes",ok}, {"sceKernelGetdents",getdents_sce},
    {"sceKernelSleep",sleep_seconds}, {"sceKernelUuidCreate",uuid_create},
    {"sceKernelConvertUtcToLocaltime",utc_to_local}, {"sceKernelConvertLocaltimeToUtc",local_to_utc},
    {"sceKernelIsNeoMode",neo_mode}, {"sceKernelGetCpumode",zero}, {"sceKernelIsAddressSanitizerEnabled",zero},
    {"sceKernelGetSanitizerMallocReplaceExternal",zero}, {"sceKernelGetSanitizerNewReplaceExternal",zero},
    {"sceKernelSetVirtualRangeName",ok}, {"_sceKernelRtldThreadAtexitIncrement",ok}, {"_sceKernelRtldThreadAtexitDecrement",ok},
    {"scePthreadCondattrInit",ok}, {"scePthreadCondattrDestroy",ok}, {"pthread_condattr_init",ok},
    {"pthread_condattr_destroy",ok}, {"pthread_mutexattr_setprotocol",ok},
    {"sceSysmoduleLoadModuleInternalWithArg",ok},
    {"sceAppContentTemporaryDataMount2",temp_mount}, {"sceAppContentTemporaryDataUnmount",ok},
    {"sceAppContentTemporaryDataGetAvailableSpaceKb",space_kb}, {"sceAppContentDownloadDataGetAvailableSpaceKb",space_kb},
    {"sceUserServiceGetUserColor",user_color}, {"sceSystemServiceGetDisplaySafeAreaInfo",safe_area},
    {"sceSystemServiceLoadExec",load_exec}, {"sceSystemServiceReportAbnormalTermination",abnormal},
    {"sceSystemServiceDisablePersonalEyeToEyeDistanceSetting",ok}, {"sceSystemServiceEnablePersonalEyeToEyeDistanceSetting",ok},
    {"scePadSetLightBar",ok}, {"scePadResetLightBar",ok}, {"sceAudioOutSetMixLevelPadSpk",ok},
};
uintptr_t runtime_unity_resolve(const char *name) { return RUNTIME_LOOKUP(exports,name); }

/* Every other call of the online libraries: asked last, so that anything with an implementation
 * keeps it. Taking things down works; everything that needs PSN says the user is signed out. */
uintptr_t runtime_offline_resolve(const char *nid) {
    static const char *const libraries[]={"sceNp","sceHttp","sceSsl","sceNetCtl","sceGameCustomDataDialog",
                                          "sceInvitationDialog","sceSigninDialog"};
    static const char *const harmless[]={"Terminate","Delete","Destroy","Unregister","Abort","Shutdown","UpdateStatus",
                                         "GetStatus","CheckCallback","PsStoreIcon","InGameMessageInitialize","DialogInitialize"};
    const char *name=runtime_symbol(nid);
    if (!name) return strstr(nid,"#libSceInvitationDialog") ? (uintptr_t)signed_out : 0;
    if (strstr(name,"MemoryPoolStat")) return !strncmp(name,"sceNpInGame",11) ? (uintptr_t)pool_stats_2 : (uintptr_t)pool_stats_1;
    int online=0;
    for (size_t i=0;i<sizeof(libraries)/sizeof(*libraries);++i) online|=!strncmp(name,libraries[i],strlen(libraries[i]));
    if (!online) return 0;
    if (strstr(name,"RegisterCallbackForNpToolkit") || strstr(name,"RegisterStateCallback")) return (uintptr_t)ok;
    for (size_t i=0;i<sizeof(harmless)/sizeof(*harmless);++i) if (strstr(name,harmless[i])) return (uintptr_t)ok;
    return (uintptr_t)signed_out;
}
