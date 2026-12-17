#ifndef ROAD_AUDIT_H
#define ROAD_AUDIT_H
#include <stdio.h>
void AuditInit(void);
void AuditStartFrame(void);
void AuditSample(FILE *log,const char *stage,int frames,double seconds,double ms);
void AuditClean(void);
void AuditStable(void);
void AuditBaseline(void);
void AuditPhase(const char *phase);
void AuditChanges(void);
int AuditDraws(void);
int AuditTriangles(void);
long long AuditAllocations(void);
#endif
