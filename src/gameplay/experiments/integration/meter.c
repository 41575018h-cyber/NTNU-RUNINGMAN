#include "meter.h"
#include <windows.h>
#include <psapi.h>
#include <GL/gl.h>
#include <cpuid.h>

Memory ReadMemory(void)
{
    PROCESS_MEMORY_COUNTERS_EX m = {0};
    if (!GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS *)&m, sizeof m))
        return (Memory){-1,-1};
    return (Memory){m.WorkingSetSize/1048576., m.PrivateUsage/1048576.};
}

void Hardware(FILE *out, FILE *csv)
{
    unsigned brand[13] = {0};
    if (__get_cpuid_max(0x80000000, NULL) >= 0x80000004) {
        for (int i=0; i<12; i+=4)
            __cpuid(0x80000002+i/4,brand[i],brand[i+1],brand[i+2],brand[i+3]);
    }
    MEMORYSTATUSEX ram = {.dwLength=sizeof ram};
    GlobalMemoryStatusEx(&ram);
    const char *cpu = brand[0] ? (char *)brand : "NA";
    const char *gpu = (const char *)glGetString(GL_RENDERER);
    const char *version = (const char *)glGetString(GL_VERSION);
    if (!gpu) gpu="NA";
    if (!version) version="NA";
    fprintf(out,"CPU: %s\nGPU: %s\nOpenGL: %s\nRAM: %.2f GiB\n",cpu,gpu,version,ram.ullTotalPhys/1073741824.);
    fprintf(csv,"CPU,\"%s\"\nGPU,\"%s\"\nOpenGL,\"%s\"\nRAM_GiB,%.2f\n",
        cpu,gpu,version,ram.ullTotalPhys/1073741824.);
}

// Windows opengl32 只匯出 1.1，從目前的 3.3 context 查詢計時入口。
static GLuint query;
static void (APIENTRY *gen)(GLsizei,GLuint *);
static void (APIENTRY *begin)(GLenum,GLuint);
static void (APIENTRY *end)(GLenum);
static void (APIENTRY *result)(GLuint,GLenum,unsigned long long *);
static void (APIENTRY *release)(GLsizei,const GLuint *);

static int load(void *dest, const char *key)
{
    PROC proc = wglGetProcAddress(key);
    if ((UINT_PTR)proc <= 3 || (INT_PTR)proc == -1) return 0;
    memcpy(dest,&proc,sizeof proc);
    return 1;
}

void TimerInit(void)
{
    if (load(&gen,"glGenQueries") && load(&begin,"glBeginQuery") &&
        load(&end,"glEndQuery") && load(&result,"glGetQueryObjectui64v") &&
        load(&release,"glDeleteQueries")) gen(1,&query);
}

void TimerBegin(void)
{
    if (query) begin(0x88BF,query); // GL_TIME_ELAPSED
}

double TimerEnd(void)
{
    if (!query) { glFinish(); return -1; }
    unsigned long long ns = 0;
    end(0x88BF);
    result(query,0x8866,&ns); // GL_QUERY_RESULT
    return ns ? ns/1e6 : -1;
}

void TimerFree(void)
{
    if (query) release(1,&query);
    query=0;
}
