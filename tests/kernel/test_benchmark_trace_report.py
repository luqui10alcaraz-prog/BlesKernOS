#!/usr/bin/env python3
"""Exercise the production TXT exporter at the bounded trace's worst size."""
from pathlib import Path
import subprocess,tempfile
ROOT=Path(__file__).resolve().parents[2]
code=r'''
#include "programs/performance_monitor.c"
extern int puts(const char *);
uint8_t gui_display_color_depth(void){return 32U;}
static perf_state_t state;
static char report[PERF_REPORT_CAPACITY];
static bool contains(const char *text,const char *part){
 for(;*text;text++){uint32_t i=0;while(part[i]&&text[i]==part[i])i++;if(!part[i])return true;}
 return false;
}
int main(void){
 state.have_detailed=true;
 state.detailed.case_count=BK_BENCH_MAX_CASES;
 state.extended.trace_version=BK_BENCH_TRACE_VERSION;
 state.extended.trace_count=BK_BENCH_TRACE_RECORDS;
 for(uint32_t i=0;i<BK_BENCH_TRACE_RECORDS;i++){
  bk_bench_trace_record_t *r=&state.extended.trace[i];
  r->case_index=31;r->sample_index=30;r->lba=r->sectors=0xffffffffU;
  for(uint32_t j=0;j<BK_BENCH_TRACE_PHASES;j++)
   r->phase[j]=(bk_bench_phase_t){0xffffffffU,0xffffffffU,0xffffffffU,0xffffffffU,0xffffffffU};
 }
 perf_report_detailed(&state,report,sizeof(report));
 if(st_length(report)>=PERF_REPORT_CAPACITY-1U || !contains(report,"TRAZA POR MUESTRA V1") ||
    !contains(report,"31,30,4294967295,4294967295,block_lock,4294967295,4294967295,4294967295,4294967295,4294967295") ||
    !contains(report,"GUI ANIMADA") || !contains(report,"Profundidad GUI al exportar: 32"))return 1;
 // A legacy result must not export an appendix left from an unsupported ABI.
 state.extended.trace_version=0;report[0]=0;
 perf_report_detailed(&state,report,sizeof(report));
 if(contains(report,"TRAZA POR MUESTRA"))return 2;
 puts("PASS: production TXT exports all 320x12 worst-width phases without truncation, legacy appendix absent");
}
'''
with tempfile.TemporaryDirectory() as tmp:
 p=Path(tmp);(p/'test.c').write_text(code)
 subprocess.run(['gcc','-std=c11','-w','-ffunction-sections','-fdata-sections','-Wl,--gc-sections',
                 '-fsanitize=address,undefined','-fno-pie','-no-pie','-I',str(ROOT),
                 '-I',str(ROOT/'sdk/include'),str(p/'test.c'),'-o',str(p/'test')],check=True)
 subprocess.run([str(p/'test')],check=True,timeout=60)
