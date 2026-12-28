// sbmem_valve_test.c: Stellar Blade's memory (loader/runtime/sbmem.c, the file itself), on the PC: how much the texture streamer may load, by the memory that is left.
// gcc -g -O1 -w -fsanitize=address,undefined -I tools/bench/sbmem-stubs -I loader/runtime tools/bench/sbmem_valve_test.c -lpthread
#define NX2_LOADER
#define __SWITCH2__
#include <stdlib.h>
#include <sys/mman.h>
#include "../../loader/runtime/sbmem.c"
#include <assert.h>
u32 nx2_shown; u64 nx2_game_mapped(void){return 0;} u64 nx2_game_title_id,nx2_spare_cache_need; Nx2Module nx2_modules[1]; unsigned nx2_module_count;
const char*nx2_file(const char*n){return n;} void nx2_log(const char*f,...){(void)f;} static int lines_said; void nx2_log_async(const char*f,...){(void)f;lines_said++;}
void nx2_big_spare_left(u64*a,u64*b,u64*c){*a=*b=*c=0;} void*nx2_big_alloc(u64 s,int l){(void)s;(void)l;return 0;} void nx2_big_free(void*p){(void)p;} int nx2_spare_has(const void*p){(void)p;return 0;}
int main(void){
  assert(valve(2000,0)==100&&valve(650,0)==100&&valve(585,0)==67&&valve(452,0)==1&&valve(451,0)==0&&valve(450,0)==0&&valve(0,9999)==0);
  assert(valve(400,199)==0&&valve(400,200)==4&&valve(350,9999)==0&&valve(351,200)==4);
  image=(u64)mmap(0,0xf000000,3,MAP_PRIVATE|MAP_ANONYMOUS|MAP_NORESERVE,-1,0);
  s64*all=(s64*)(image+0xdf26800),*left=(s64*)(image+0xdf26fd8),*empty=(s64*)(image+0xdf26fe0); s32 cv[2]={100,100};
  valve_look(); assert(cv[0]==100);                       /* the variable isn't made yet */
  *(s32**)(image+0xeb316d8)=cv; valve_look(); assert(cv[0]==100); /* nor the page keeper */
  *all=5846ll<<20; *left=5000ll<<20; valve_look(); assert(cv[0]==100&&cv[1]==100);
  *left=3ll<<20; *empty=582ll<<20; valve_look(); assert(cv[0]==67);
  *empty=100ll<<20; for(int i=0;i<1000;i++) valve_look(); assert(cv[0]==0&&cv[1]==0);
  *empty=400ll<<20; valve_look(); assert(cv[0]==4);
  *empty=700ll<<20; valve_look(); assert(cv[0]==100);
  /* the wasteland: the menu in it: 300 MB of textures wanted, 350 MB of other things late, from 650 MB left */
  double room=650,want=300,other=350,low=1e9; int fl=0;
  for(int i=0;i<4000;i++){ int may=valve((s64)room,fl); fl=room<452?fl+1:0; double t=may<want?may:want; room-=t; want-=t; if(i>60){double o=other>5?5:other; room-=o; other-=o;} if(room<low)low=room; }
  printf("ok: at the least %.0f MB left, %.0f MB of textures put off, said %d\n",low,want,lines_said); assert(low>60); return 0; }
