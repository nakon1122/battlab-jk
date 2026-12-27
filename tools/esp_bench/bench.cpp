#include <LovyanGFX.hpp>
#include "io.h"
#pragma GCC optimize("O2")
#include SVC_UI
#include <new>
namespace lgfx { inline namespace v1 { unsigned long millis(){return 0;} unsigned long micros(){return 0;} void delay(unsigned long){} void delayMicroseconds(unsigned){} void gpio_hi(uint32_t){} void gpio_lo(uint32_t){} bool gpio_in(uint32_t){return 0;} void pinMode(int_fast16_t,pin_mode_t){} }}
using namespace svc;
#include "scene.h"
#ifndef ONLY
#define ONLY -1
#endif
static Gfx g; static uint8_t strip[480*40*3]; static uint16_t o[480*8]; static SvcData d; static uint32_t old[Gfx::NY][Gfx::NX];
static double ms(unsigned ticks){return ticks*25.0/240000.0;} // instructions at 240 MHz, one per cycle
static int tiles; static long px;
static void run(const char*n,int page,bool force){
  unsigned a=0,b=~0u; for(int q=0;q<4;q++){unsigned s=cc(); g.measure(); render(g,d,page); unsigned e=cc()-s; if(e<b)b=e;} unsigned pt=0,ct=0; tiles=0; px=0; uint32_t h[Gfx::NY][Gfx::NX]; memcpy(h,g.hash,sizeof h);
  for(int j=0;j<Gfx::NY;j++) for(int l=0;l<Gfx::NX;){ if(!force&&h[j][l]==old[j][l]){l++;continue;} int r=l; for(int i=l+1;i<Gfx::NX&&i-r<4;i++) if(force||h[j][i]!=old[j][i]) r=i;
    int x0=l*Gfx::TW,x1=(r+1)*Gfx::TW; tiles+=r-l+1; px+=(x1-x0)*Gfx::TH; for(int half=0;half<2;half++){ const int R=Gfx::TH/2,y=j*Gfx::TH+half*R; // two strips a tile row, like the board
    unsigned best=~0u; for(int q=0;q<3;q++){unsigned s=cc(); g.paint(strip,y,R,x0,x1); if(g.listed())g.replay(); else render(g,d,page); unsigned e=cc()-s; if(e<best)best=e;} pt+=best; best=~0u; for(int q=0;q<3;q++){unsigned t=cc();
    for(int k=0;k<R;k++) Gfx::to565(strip+(k*480+x0)*3,o,x0,y+k,x1-x0); unsigned e=cc()-t; if(e<best)best=e;} ct+=best; } l=r+1; }
  memcpy(old,h,sizeof h);
  out("%s tiles %d measure %d paint %d conv %d bus40 %d\n",n,tiles,int(ms(b-a)*10),int(ms(pt)*10),int(ms(ct)*10),int(px*16/40000.0*10));
}
struct Chk{int v;Chk(){v=77;}} static chk; extern "C" void (*__init_array_start[])(); extern "C" void (*__init_array_end[])();
int main(){ if(chk.v!=77) for(auto p=__init_array_start;p!=__init_array_end;p++) (*p)();  *(volatile uint32_t*)0x600C0000=1; *(volatile uint32_t*)0x600C0000=5; 
  out("START\n"); static uint32_t mem[4096]; g.room(mem,sizeof mem); fontsInit(); out("fonts\n"); 
  for(int q=0;q<SCENES;q++){ if(ONLY>=0&&q!=ONLY) continue; d=SvcData(); int p=scene(d,q); run(SCENE[q],p,true); for(int i=0;i<5;i++){d.t+=40; run("   idle",p,false);} d.pageAt=d.t; d.prevTab=5; run("   new",p,false); for(int i=0;i<4;i++){d.t+=60; run("     in",p,false);} }
  out("END\n"); return 0; }
