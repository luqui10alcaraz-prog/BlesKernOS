#!/usr/bin/env python3
"""Exercise the production rational frame clock, including wrap and stalls."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[2]
code = r'''
#include <stdint.h>
#include <stdbool.h>
#include <assert.h>
#include <stdio.h>
'''+(root/'system/services/vision_cadence.h').read_text()+r'''
static void continuous(uint32_t hz,uint32_t fps,uint32_t start){
 vision_cadence_t c={start,0};unsigned frames=0;uint32_t last=0;
 for(uint32_t tick=1;tick<=hz*120U;tick++){
  vision_cadence_update(&c,start+tick,hz,fps);
  if(vision_cadence_due(&c,hz)){
   /* No frame before its rational deadline; no drift over two minutes. */
   frames++;assert((uint64_t)tick*fps >= (uint64_t)frames*hz);
   assert(tick-last>=hz/fps);last=tick;c.credit%=hz;
  }
  uint32_t wait=vision_cadence_wait(&c,hz,fps);
  assert(wait>=1 && wait<=(hz+fps-1)/fps);
 }
 assert(frames==fps*120);
}
int main(void){
 uint32_t rates[]={50,100,250,300,1000};uint32_t fpss[]={20,30,60,100};
 for(unsigned i=0;i<5;i++)for(unsigned j=0;j<4;j++)if(fpss[j]<=rates[i]){
  continuous(rates[i],fpss[j],0);continuous(rates[i],fpss[j],0xfffffff0U);
 }
 vision_cadence_t c={0,0};unsigned loops=0,frames=0;uint32_t tick=0;
 /* Deadline waits replace one-tick polling during continuous damage. */
 while(tick<10000){
  uint32_t wait=vision_cadence_wait(&c,100,30);tick+=wait;loops++;
  vision_cadence_update(&c,tick,100,30);assert(vision_cadence_due(&c,100));
  frames++;c.credit%=100;
 }
 assert(tick==10000 && loops==3000 && frames==3000);
 /* A slow frame or a long idle leaves one due frame, never a catch-up burst. */
 vision_cadence_update(&c,tick+9123,100,30);assert(vision_cadence_due(&c,100));
 c.credit%=100;vision_cadence_update(&c,tick+9123,100,30);assert(!vision_cadence_due(&c,100));
 assert(vision_cadence_wait(&c,100,30)==1);
 /* Long durations use wide multiplication rather than overflowing tick*fps. */
 c=(vision_cadence_t){0,0};vision_cadence_update(&c,0xffffff00U,1000,100);
 assert(c.credit==1000U+(uint32_t)(((uint64_t)0xffffff00U*100U)%1000U));
 puts("PASS exact rates at 50/100/250/300/1000 Hz, counter wrap, long idle, slow frames and bounded deadline waits");
 puts("WORK: 100 Hz/30 FPS continuous dirty: 10000 -> 3000 deadline wakeups per 100 seconds (excluding input/IPC wakeups)");
}
'''
with tempfile.TemporaryDirectory(prefix='bk-vision-cadence-') as folder:
    p=Path(folder)
    (p/'test.c').write_text(code)
    subprocess.run(['gcc','-O2','-Wall','-Wextra','-Werror',
                    '-fsanitize=address,undefined',str(p/'test.c'),'-o',str(p/'test')],check=True)
    subprocess.run([str(p/'test')],check=True)
