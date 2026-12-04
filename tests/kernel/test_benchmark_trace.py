#!/usr/bin/env python3
"""Production trace hooks: owner isolation, bounded records and frozen v2 prefix."""
from pathlib import Path
import subprocess, tempfile
ROOT=Path(__file__).resolve().parents[2]
s=(ROOT/'kernel/sched/perfmon.c').read_text()
d=(ROOT/'kernel/sched/perfbench_detail.inc').read_text()
h=(ROOT/'kernel/include/perfmon.h').read_text()
def extract(source, sig):
    a=source.index(sig); return source[a:source.index('\n}',a)+2]+'\n'
enum=h[h.index('typedef enum {'):h.index('} perf_scope_id_t;')+len('} perf_scope_id_t;')]
stat=s[s.index('typedef struct {'):s.index('} perf_scope_stat_t;')+len('} perf_scope_stat_t;')]
code='''
#include <assert.h>
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include <string.h>
#include <stdio.h>
#include "sdk/include/bleskernos_benchmark.h"
'''+enum+'\n'+stat+'''
static bool g_enabled,g_reporting=true,g_tsc_supported=true,g_bench_trace_active;
static uint32_t g_bench_trace_tid,tid=7;
static uint64_t clock_value=100;
static perf_scope_stat_t g_bench_trace_scopes[PERF_SCOPE_COUNT];
static struct {perf_scope_stat_t scopes[PERF_SCOPE_COUNT];} g_stats;
static uint32_t task_current_tid(void){return tid;}
static uint64_t perfmon_read_tsc(void){clock_value+=100;return clock_value;}
static uint32_t perfmon_cycles_to_us(uint64_t n,uint32_t mhz){return mhz?(uint32_t)(n/mhz):0;}
#define kmemset memset
typedef struct {bk_perf_benchmark_extended_t *extended;uint32_t last_lba,last_sectors,mhz;} perfdetail_context_t;
'''
for sig in ['static bool perfmon_bench_trace_owner(', 'uint64_t perfmon_scope_begin(',
            'void perfmon_scope_end(', 'void perfmon_scope_note(']:code+=extract(s,sig)
for sig in ['static void perfdetail_trace_begin(', 'static void perfdetail_trace_end(']:code+=extract(d,sig)
code+='''
static bk_perf_benchmark_extended_t e;
int main(void){
 _Static_assert(offsetof(bk_perf_benchmark_extended_t,base)==0,"prefix");
 _Static_assert(offsetof(bk_perf_benchmark_extended_t,trace_version)==sizeof(bk_perf_benchmark_detail_t),"append only");
 perfdetail_context_t x={.extended=&e,.mhz=100,.last_lba=123,.last_sectors=8};
 assert(!perfmon_scope_begin());
 perfdetail_trace_begin(&x);
 uint64_t t=perfmon_scope_begin();assert(t);
 tid=9;assert(!perfmon_scope_begin());
 perfmon_scope_end(PERF_SCOPE_ATI_COPY_2D,t);
 perfmon_scope_note(PERF_SCOPE_ATI_COPY_2D,999,99,9);
 tid=7;perfmon_scope_end(PERF_SCOPE_ATI_COPY_2D,t);
 perfmon_scope_note(PERF_SCOPE_ATI_COPY_2D,4096,3,1);
 perfdetail_trace_end(&x,&e.base.cases[3],8);
 assert(!g_bench_trace_active && e.trace_count==1);
 bk_bench_trace_record_t *r=&e.trace[0];
 assert(r->case_index==3&&r->sample_index==8&&r->lba==123&&r->sectors==8);
 assert(r->phase[3].calls==1&&r->phase[3].us==1&&r->phase[3].units==4096);
 assert(r->phase[3].polls==3&&r->phase[3].timeouts==1);
 assert(!g_stats.scopes[PERF_SCOPE_ATI_COPY_2D].calls);
 e.trace_count=BK_BENCH_TRACE_RECORDS;
 perfdetail_trace_begin(&x);perfdetail_trace_end(&x,&e.base.cases[0],0);
 assert(e.trace_count==BK_BENCH_TRACE_RECORDS&&e.trace_dropped==1);
 g_tsc_supported=false;perfdetail_trace_begin(&x);assert(!perfmon_scope_begin());
 perfmon_scope_end(PERF_SCOPE_ATI_COPY_2D,0);assert(!g_bench_trace_scopes[PERF_SCOPE_ATI_COPY_2D].calls);
 puts("PASS: optional trace prefix, isolation, disabled reporting, units, no TSC and overflow");
}
'''
with tempfile.TemporaryDirectory() as tmp:
    p=Path(tmp);(p/'test.c').write_text(code)
    subprocess.run(['gcc','-std=c11','-Wall','-Wextra','-Werror','-fsanitize=address,undefined',
                    '-fno-pie','-no-pie','-I',str(ROOT),str(p/'test.c'),'-o',str(p/'test')],check=True)
    subprocess.run([str(p/'test')],check=True)
