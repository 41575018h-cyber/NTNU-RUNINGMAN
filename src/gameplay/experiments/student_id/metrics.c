#include <windows.h>
#include <psapi.h>

double processMs(void);
double workingMiB(void);

// 核心態加使用者態，含行程內的驅動工作執行緒。多核心加總可大於實際經過時間。
double processMs(void)
{
    FILETIME created,ended,kernel,user;
    ULARGE_INTEGER k,u;
    if(!GetProcessTimes(GetCurrentProcess(),&created,&ended,&kernel,&user)) return -1;
    k.LowPart=kernel.dwLowDateTime; k.HighPart=kernel.dwHighDateTime;
    u.LowPart=user.dwLowDateTime; u.HighPart=user.dwHighDateTime;
    return (double)(k.QuadPart+u.QuadPart)/10000;
}

double workingMiB(void)
{
    PROCESS_MEMORY_COUNTERS counters;
    if(!GetProcessMemoryInfo(GetCurrentProcess(),&counters,sizeof counters)) return -1;
    return (double)counters.WorkingSetSize/1048576;
}
