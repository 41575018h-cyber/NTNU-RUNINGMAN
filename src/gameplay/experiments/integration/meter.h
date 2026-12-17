#ifndef GP_METER_H
#define GP_METER_H
#include <stdio.h>
typedef struct { double ws, privateMB; } Memory;
Memory ReadMemory(void);
void Hardware(FILE *out, FILE *csv);
void TimerInit(void);
void TimerBegin(void);
double TimerEnd(void);
void TimerFree(void);
#endif
