// 僅連入診斷程式。使用固定空間，避免量測器自己每幀配置。
#include "audit.h"
#include <windows.h>
#include <psapi.h>
#include <malloc.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

enum { CAP=65536 };
static struct { void *p; size_t n; void *caller; const char *phase; long long serial; } heap[CAP];
static const char *phase="init";
static long long serial;
void AuditPhase(const char *name){phase=name;}
static long long bytes,blocks,allocs,frees;
static int track;
static size_t slot(void *p)
{
    size_t i=((uintptr_t)p>>4)%CAP;
    for(int j=0;j<CAP;j++,i=(i+1)%CAP)
        if(!heap[i].p || heap[i].p==p) return i;
    abort();
}

static void remember(void *p,size_t n,void *caller)
{
    if(!track || !p) return;
    size_t i=slot(p);
    if(heap[i].p) abort();
    heap[i].p=p;
    heap[i].n=n;
    heap[i].caller=caller;
    heap[i].phase=phase;
    heap[i].serial=allocs+1;
    bytes+=n;
    blocks++;
    allocs++;
}

static void forget(void *p)
{
    if(!track || !p) return;
    size_t i=slot(p);
    if(!heap[i].p) return;
    bytes-=heap[i].n;
    blocks--;
    frees++;
    heap[i].p=NULL;
    // 刪除後重排同一探查鏈。
    for(i=(i+1)%CAP;heap[i].p;i=(i+1)%CAP){
        void *key=heap[i].p;
        heap[i].p=NULL;
        size_t dest=slot(key);
        heap[dest]=heap[i];
        heap[dest].p=key;
    }
}

void *__real_malloc(size_t);
void *__real_calloc(size_t,size_t);
void *__real_realloc(void *,size_t);
void __real_free(void *);
void *__wrap_malloc(size_t n)
{
    void *p=__real_malloc(n);
    remember(p,n,__builtin_return_address(0));
    return p;
}
void *__wrap_calloc(size_t n,size_t s)
{
    void *p=__real_calloc(n,s);
    remember(p,n*s,__builtin_return_address(0));
    return p;
}
void *__wrap_realloc(void *old,size_t n)
{
    void *p=__real_realloc(old,n);
    if(p || !n) forget(old);
    remember(p,n,__builtin_return_address(0));
    return p;
}
void __wrap_free(void *p)
{
    forget(p);
    __real_free(p);
}

enum { TEXTURES, BUFFERS, VAOS, FBOS, RBOS, PROGRAMS, SHADERS, TYPES };
static unsigned ids[TYPES][2048];
static int alive[TYPES];
static long long draws,tris;
static void add(int type,unsigned id)
{
    if(!id) return;
    if(alive[type]>=2048) abort();
    ids[type][alive[type]++]=id;
}
static void removeId(int type,unsigned id)
{
    for(int i=0;i<alive[type];i++) if(ids[type][i]==id){
        ids[type][i]=ids[type][--alive[type]];
        break;
    }
}

#define OBJECTS(name,type) \
    extern void (APIENTRY *glad_glGen##name)(int,unsigned *); \
    extern void (APIENTRY *glad_glDelete##name)(int,const unsigned *); \
    static void (APIENTRY *gen##name)(int,unsigned *); \
    static void (APIENTRY *del##name)(int,const unsigned *); \
    static void APIENTRY make##name(int n,unsigned *p){ \
        gen##name(n,p);for(int i=0;i<n;i++) add(type,p[i]); \
    } \
    static void APIENTRY drop##name(int n,const unsigned *p){ \
        del##name(n,p);for(int i=0;i<n;i++) removeId(type,p[i]); \
    }
OBJECTS(Textures,TEXTURES)
OBJECTS(Buffers,BUFFERS)
OBJECTS(VertexArrays,VAOS)
OBJECTS(Framebuffers,FBOS)
OBJECTS(Renderbuffers,RBOS)
typedef unsigned (APIENTRY *Create)(void);
typedef unsigned (APIENTRY *Compile)(unsigned);
typedef void (APIENTRY *Delete)(unsigned);
typedef void (APIENTRY *Arrays)(unsigned,int,int);
typedef void (APIENTRY *Elements)(unsigned,int,unsigned,const void *);
extern Create glad_glCreateProgram;
extern Compile glad_glCreateShader;
extern Delete glad_glDeleteProgram,glad_glDeleteShader;
extern Arrays glad_glDrawArrays;
extern Elements glad_glDrawElements;
static Create create;
static Compile compile;
static Delete release,discard;
static Arrays arrays;
static Elements elements;
static unsigned APIENTRY program(void){unsigned p=create();add(PROGRAMS,p);return p;}
static unsigned APIENTRY shader(unsigned t){unsigned p=compile(t);add(SHADERS,p);return p;}
static void APIENTRY delProgram(unsigned p){release(p);removeId(PROGRAMS,p);}
static void APIENTRY delShader(unsigned p){discard(p);removeId(SHADERS,p);}
static void APIENTRY countArrays(unsigned t,int first,int n)
{
    draws++;
    if(t==4) tris+=n/3;
    arrays(t,first,n);
}
static void APIENTRY countElements(unsigned t,int n,unsigned format,const void *p)
{
    draws++;
    if(t==4) tris+=n/3;
    elements(t,n,format,p);
}

void AuditInit(void)
{
#define INSTALL(name) \
    gen##name=glad_glGen##name;glad_glGen##name=make##name; \
    del##name=glad_glDelete##name;glad_glDelete##name=drop##name
    INSTALL(Textures);
    INSTALL(Buffers);
    INSTALL(VertexArrays);
    INSTALL(Framebuffers);
    INSTALL(Renderbuffers);
    create=glad_glCreateProgram;glad_glCreateProgram=program;
    compile=glad_glCreateShader;glad_glCreateShader=shader;
    release=glad_glDeleteProgram;glad_glDeleteProgram=delProgram;
    discard=glad_glDeleteShader;glad_glDeleteShader=delShader;
    arrays=glad_glDrawArrays;glad_glDrawArrays=countArrays;
    elements=glad_glDrawElements;glad_glDrawElements=countElements;
    track=1;
}

void AuditStartFrame(void){draws=tris=0;}
int AuditDraws(void){return draws;}
int AuditTriangles(void){return tris;}
long long AuditAllocations(void){return allocs;}

static long long heapBusy(void)
{
    HANDLE h=(HANDLE)_get_heap_handle();
    PROCESS_HEAP_ENTRY entry={0};
    long long total=0;
    if(!HeapLock(h)) return -1;
    while(HeapWalk(h,&entry)) if(entry.wFlags&PROCESS_HEAP_ENTRY_BUSY) total+=entry.cbData;
    if(GetLastError()!=ERROR_NO_MORE_ITEMS) total=-1;
    HeapUnlock(h);
    return total;
}

void AuditSample(FILE *file,const char *stage,int frames,double seconds,double ms)
{
    PROCESS_MEMORY_COUNTERS_EX m={0};
    if(!GetProcessMemoryInfo(GetCurrentProcess(),(PROCESS_MEMORY_COUNTERS *)&m,sizeof m)) abort();
    if(!ftell(file)) fprintf(file,"stage,frames,seconds,ms,ws,private,crt_busy,live_bytes,blocks,allocs,frees,tex,vbo,vao,fbo,rbo,program,shader,draws,tris\n");
    fprintf(file,"%s,%d,%.3f,%.5f,%zu,%zu,%lld,%lld,%lld,%lld,%lld",stage,frames,seconds,ms,
            (size_t)m.WorkingSetSize,(size_t)m.PrivateUsage,heapBusy(),bytes,blocks,allocs,frees);
    for(int i=0;i<TYPES;i++) fprintf(file,",%d",alive[i]);
    fprintf(file,",%lld,%lld\n",draws,tris);
    fflush(file);
}

static long long baseline,baseBlocks;
static int objects[TYPES];
void AuditBaseline(void)
{
    serial=allocs;
    baseline=bytes;
    baseBlocks=blocks;
    memcpy(objects,alive,sizeof alive);
}
// 保留異常取樣，持續追到卸載及關閉視窗；不將暫留配置直接判為洩漏。
void AuditChanges(void)
{
    if(!memcmp(objects,alive,sizeof alive) && bytes==baseline && blocks==baseBlocks) return;
    fprintf(stderr,"delta %lld bytes, %lld blocks\n",bytes-baseline,blocks-baseBlocks);
    for(int i=0;i<CAP;i++) if(heap[i].p && heap[i].serial>serial)
        fprintf(stderr,"allocation %lld: %s %zu bytes caller RVA %llx\n",heap[i].serial,
                heap[i].phase,heap[i].n,(unsigned long long)((uintptr_t)heap[i].caller-(uintptr_t)GetModuleHandle(NULL)));
}
void AuditStable(void)
{
    if(bytes!=baseline || blocks!=baseBlocks || memcmp(objects,alive,sizeof alive)){
        fprintf(stderr,"resource delta %lld bytes, %lld blocks\n",bytes-baseline,blocks-baseBlocks);
        exit(2);
    }
}
void AuditClean(void)
{
    baseline=baseBlocks=0;
    memset(objects,0,sizeof objects);
    AuditStable();
}
