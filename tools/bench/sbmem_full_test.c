// sbmem_full_test.c: Stellar Blade's memory (loader/runtime/sbmem.c, the file itself), on the PC: the same with little to lend: what finds no room goes to the game's own allocator.
// gcc -g -O1 -w -fsanitize=address,undefined -I tools/bench/sbmem-stubs -I loader/runtime tools/bench/sbmem_full_test.c -lpthread
#define NX2_LOADER
#define __SWITCH2__
#include <pthread.h>
#include <stdlib.h>
#include <malloc.h>
#include <sys/mman.h>
#include "../../loader/runtime/sbmem.c"
u32 nx2_shown; u64 nx2_game_mapped(void){return 0;} u64 nx2_game_title_id,nx2_spare_cache_need; Nx2Module nx2_modules[1]; unsigned nx2_module_count;
const char*nx2_file(const char*n){return n;} void nx2_log(const char*f,...){(void)f;} static unsigned bad; void nx2_log_async(const char*f,...){if(strstr(f,"no piece"))bad++;}
void nx2_big_spare_left(u64*a,u64*b,u64*c){*a=*b=*c=0;} void*nx2_big_alloc(u64 s,int l){return 0;} void nx2_big_free(void*p){} int nx2_spare_has(const void*p){return 0;}
static void*rm(void*s,u64 n,u32 a){return n>131072?memalign(a>4096?a:4096,n):a>16?memalign(a,n):malloc(n);} static void*rr(void*s,void*p,u64 n,u32 a){ if(n){void*q=rm(s,n,a);if(p){u64 h=malloc_usable_size(p);memcpy(q,p,h<n?h:n);free(p);}return q;} if(!n){free(p);return 0;} return realloc(p,n);} static void rf(void*s,void*p){free(p);} static u8 rs(void*s,void*p,u64*o){*o=malloc_usable_size(p);return 1;}
enum{N=300}; static int fail;
static void*run(void*x){unsigned sd=(unsigned)(u64)x*77+1; struct{unsigned char*p;u64 n;unsigned char v;}l[N]={0};
 for(int i=0;i<40000&&!fail;i++){int k=rand_r(&sd)%N; int big=rand_r(&sd)%4==0; u64 n=big?131072+rand_r(&sd)%900000:1+rand_r(&sd)%150000; u32 a=rand_r(&sd)%8?0:16u<<(rand_r(&sd)%10);
  int op=rand_r(&sd)%3;
  if(l[k].p&&(l[k].p[0]!=l[k].v||l[k].p[l[k].n/2]!=l[k].v||l[k].p[l[k].n-1]!=l[k].v)){fail=1;puts("BAD contents");}
  if(op==0){sb_free(0,l[k].p);l[k].p=0;continue;}
  u64 o=l[k].p?l[k].n:0; unsigned char v=l[k].v;
  if(op==1||!l[k].p){sb_free(0,l[k].p);l[k].p=sb_malloc(0,n,a);o=0;if(sb_has(&pool,(u64)l[k].p)&&(l[k].p[0]||l[k].p[n-1])){fail=1;puts("BAD not zero");}}
  else l[k].p=sb_realloc(0,l[k].p,n,a);
  if(!l[k].p){fail=1;puts("BAD null");break;} if(a&&(u64)l[k].p&(a-1)){fail=1;puts("BAD align");}
  u64 c=o<n?o:n; if(o){if(l[k].p[0]!=v||(o/2<c&&l[k].p[o/2]!=v)){fail=1;puts("BAD copy");}}
  u64 sz=0; if(!sb_size(0,l[k].p,&sz)||sz<n){fail=1;puts("BAD size");}
  l[k].n=n;l[k].v=rand_r(&sd);l[k].p[0]=l[k].p[n/2]=l[k].p[n-1]=l[k].v;
  if(i%500==0)nx2_sbmem_mapped((1ull<<40)+((u64)k<<27),4096,(u64)i<<18,0,0); }
 for(int k=0;k<N;k++)sb_free(0,l[k].p); return 0;}
int main(){real_malloc=rm;real_realloc=rr;real_free=rf;real_size=rs; u64 S=40u<<20; pool.base=(u64)aligned_alloc(65536,S);pool.size=S; watching=1; {static u8 low[1]; char*g=mmap(0,0x10000000,3,0x4022,-1,0); image=(u64)g; *(u64*)(g+0xe34cf60)=1ull<<40;}
 pthread_t t[4];for(u64 i=0;i<4;i++)pthread_create(t+i,0,run,(void*)i);for(int i=0;i<4;i++)pthread_join(t[i],0);
 printf("%s: most %lu MB lent, no room %u, left %u pieces %lu bytes; tally left %lu lent %lu live %u, missed %u, bad %u\n",fail?"FAIL":"ok",(unsigned long)(pool.most>>20),full,pool.count,(unsigned long)pool.in_use,(unsigned long)large_now,(unsigned long)lent_now,nlive,missed,bad); return fail;}
