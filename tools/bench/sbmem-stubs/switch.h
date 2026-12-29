#pragma once
#include <stdint.h>
#include <sched.h>
#define svcSleepThread(n) sched_yield()
typedef struct{uint64_t addr,size;uint32_t type,attr,perm;}MemoryInfo;
#define Perm_R 1
#define R_SUCCEEDED(x) ((x)==0)
#define R_FAILED(x) ((x)!=0)
static inline int svcQueryMemory(MemoryInfo*m,unsigned*p,uint64_t a){(void)m;(void)p;(void)a;return 1;}

#ifndef R_FAILED
#define R_FAILED(r) ((r)!=0)
#endif
typedef uint32_t Result; typedef struct{int x;} Thread;
static inline Result threadCreate(Thread*t,void(*f)(void*),void*a,void*s,unsigned long z,int p,int c){(void)t;(void)f;(void)a;(void)s;(void)z;(void)p;(void)c;return 0;}
static inline Result threadStart(Thread*t){(void)t;return 0;}
