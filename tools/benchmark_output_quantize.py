#!/usr/bin/env python3
"""A/B RAM microbenchmark of the actual GUI quantizer; never Dell/ATI FPS.

Run on Linux/WSL with GCC. Each timed call receives a restored, identical
1400x1050 framebuffer; restoration and pixel equivalence checks are untimed.
"""
import argparse
import hashlib
import json
import math
import platform
from pathlib import Path
import statistics
import subprocess
import textwrap

ROOT = Path(__file__).resolve().parents[1]


def extract(path, name):
    source = path.read_text(encoding="utf-8")
    start = source.index("static void gui_gfx_quantize_output(")
    end = source.index("\n}", start) + 2
    function = source[start:end].replace("static void gui_gfx_quantize_output(",
        f"static __attribute__((noinline)) void {name}(", 1)
    helper_signature = "static inline uint32_t gui_gfx_quantize_palette("
    if helper_signature in source:
        helper_start = source.index(helper_signature)
        helper_end = source.index("\n}", helper_start) + 2
        helper = source[helper_start:helper_end]
        # Snapshots may both contain a helper; keep their names independent.
        helper_name = name + "_palette"
        helper = helper.replace("gui_gfx_quantize_palette", helper_name)
        function = function.replace("gui_gfx_quantize_palette", helper_name)
        return helper + "\n" + function
    return function


def stats(values):
    ordered = sorted(values)
    return dict(samples=len(values), median_ns=statistics.median(values),
                p95_ns=ordered[math.ceil(.95 * len(values)) - 1],
                min_ns=ordered[0], max_ns=ordered[-1])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--before", type=Path, default=ROOT / "build/c600-fluid-2026-10-29/present/gui-gfx-before.c")
    parser.add_argument("--after", type=Path, default=ROOT / "gui/gfx.c")
    parser.add_argument("--out", type=Path, default=ROOT / "build/c600-fluid-2026-10-29/perf/quantize-host")
    parser.add_argument("--samples", type=int, default=31)
    parser.add_argument("--bits", type=int, choices=(32, 64), default=32)
    parser.add_argument("--optimization", choices=("O2", "Oz"), default="O2")
    args = parser.parse_args()
    if not 3 <= args.samples <= 101:
        parser.error("--samples must be 3..101")
    out = args.out.resolve()
    out.mkdir(parents=True, exist_ok=True)
    before = args.before.resolve()
    after = args.after.resolve()
    # Snapshot both inputs: later production edits cannot silently alter this run.
    (out / "before.c").write_bytes(before.read_bytes())
    (out / "after.c").write_bytes(after.read_bytes())
    code = r'''
#define _GNU_SOURCE
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sched.h>
#include "gui/color_palette.h"
typedef struct {uint32_t *pixels; unsigned width,height,pitch;} gui_surface_t;
typedef struct {int x,y,w,h;} gui_rect_t;
static uint8_t g_output_depth;
static volatile uint32_t sink;
''' + extract(out / "before.c", "quantize_before") + "\n" + extract(out / "after.c", "quantize_after") + r'''
enum {WIDTH=1400, HEIGHT=1050, PIXELS=WIDTH*HEIGHT};
static uint64_t now_ns(void) {
 struct timespec t; if(clock_gettime(CLOCK_MONOTONIC_RAW,&t)) abort();
 return (uint64_t)t.tv_sec*1000000000ULL+(uint64_t)t.tv_nsec;
}
static void fill(uint32_t *p,unsigned kind) {
 uint32_t seed=0x13C600U;
 for(unsigned y=0;y<HEIGHT;y++)for(unsigned x=0;x<WIDTH;x++) {
  uint32_t c;
  if(kind==0)c=0x3172ACU;
  else if(kind==1) {
   // Repeated themed window background, borders and deterministic text strokes.
   c=content_cache_theme[(y/70)%16];
   if(y%70<2 || x%200<2)c=content_cache_theme[6];
   else if(y%70>20 && y%70<36 && x%10<6 && ((x/10+y/4)&3U))c=content_cache_theme[8];
  } else if(kind==2) {
   // Smooth per-pixel color changes, no artificially repeated flat rows.
   c=((x*255U/(WIDTH-1U))<<16)|((y*255U/(HEIGHT-1U))<<8)|((x+y)&255U);
  } else { seed=seed*1664525U+1013904223U;c=seed&0xFFFFFFU; }
  p[y*WIDTH+x]=c;
 }
}
static uint64_t run(bool after,uint32_t *target,const uint32_t *input) {
 memcpy(target,input,PIXELS*4U); // Restoration excluded from conversion time.
 gui_surface_t surface={target,WIDTH,HEIGHT,WIDTH};gui_rect_t clip={0,0,WIDTH,HEIGHT};
 uint64_t start=now_ns();
 if(after)quantize_after(&surface,clip);else quantize_before(&surface,clip);
 uint64_t end=now_ns();sink^=target[PIXELS/2];return end-start;
}
int main(int argc,char **argv) {
 unsigned samples=argc>1?(unsigned)atoi(argv[1]):31U;
 cpu_set_t allowed,chosen;CPU_ZERO(&allowed);
 int pin=-1;
 if(!sched_getaffinity(0,sizeof(allowed),&allowed))for(int cpu=0;cpu<CPU_SETSIZE;cpu++)
  if(CPU_ISSET(cpu,&allowed)){CPU_ZERO(&chosen);CPU_SET(cpu,&chosen);
   if(!sched_setaffinity(0,sizeof(chosen),&chosen))pin=cpu;
   break;}
 uint32_t *input=NULL,*first=NULL,*second=NULL;
 if(posix_memalign((void **)&input,64,PIXELS*4U)||posix_memalign((void **)&first,64,PIXELS*4U)||
    posix_memalign((void **)&second,64,PIXELS*4U))return 2;
 const char *names[]={"flat","theme_text","gradient","random_lcg"};
 unsigned depths[]={4,8,16};
 printf("{\"pinned_cpu\":%d}\n",pin);
 for(unsigned kind=0;kind<4;kind++)for(unsigned depth=0;depth<3;depth++) {
  fill(input,kind);g_output_depth=(uint8_t)depths[depth];
  // Four warmed pairs. Compare every complete output outside timed intervals.
  for(unsigned sample=0;sample<samples+4;sample++) {
   uint64_t a,b;
   if(sample&1U){b=run(true,second,input);a=run(false,first,input);}
   else{a=run(false,first,input);b=run(true,second,input);}
   if(memcmp(first,second,PIXELS*4U)){fprintf(stderr,"pixel mismatch %s depth%u\n",names[kind],g_output_depth);return 3;}
   if(sample>=4)printf("{\"pattern\":\"%s\",\"depth\":%u,\"sample\":%u,\"before_ns\":%llu,\"after_ns\":%llu}\n",
      names[kind],g_output_depth,sample-4,(unsigned long long)a,(unsigned long long)b);
  }
 }
 free(input);free(first);free(second);return 0;
}
'''
    harness = out / "benchmark.c"
    binary = out / "benchmark"
    harness.write_text(textwrap.dedent(code), encoding="utf-8")
    flags = ["gcc", "-std=c11", f"-{args.optimization}", f"-m{args.bits}",
             "-mno-sse", "-mno-sse2", "-mfpmath=387", "-ffreestanding", "-fno-builtin",
             "-fno-pic", "-fno-pie", "-no-pie", "-fno-stack-protector",
             "-fno-asynchronous-unwind-tables", "-fno-unwind-tables",
             "-fno-align-functions", "-fno-align-jumps", "-fno-align-labels",
             "-Wall", "-Wextra", "-I", str(ROOT), str(harness), "-o", str(binary)]
    if args.bits == 32:
        flags[4:4] = ["-march=pentium3", "-mtune=pentium3"]
    compile_result = subprocess.run(flags, text=True, capture_output=True)
    (out / "compile.log").write_text(compile_result.stdout + compile_result.stderr, encoding="utf-8")
    if compile_result.returncode:
        raise SystemExit(compile_result.stderr)
    execution = subprocess.run([str(binary), str(args.samples)], text=True, capture_output=True, timeout=300)
    (out / "raw.jsonl").write_text(execution.stdout, encoding="utf-8")
    (out / "stderr.log").write_text(execution.stderr, encoding="utf-8")
    execution.check_returncode()
    rows = [json.loads(line) for line in execution.stdout.splitlines()]
    grouped = {}
    for row in rows[1:]:
        grouped.setdefault((row["pattern"], row["depth"]), []).append(row)
    cases = []
    for (pattern, depth), values in grouped.items():
        first, second = stats([row["before_ns"] for row in values]), stats([row["after_ns"] for row in values])
        cases.append(dict(pattern=pattern, depth=depth, before=first, after=second,
            median_change_percent=(second["median_ns"]/first["median_ns"]-1)*100,
            p95_change_percent=(second["p95_ns"]/first["p95_ns"]-1)*100,
            paired_change_percent_median=statistics.median(
                [(row["after_ns"]/row["before_ns"]-1)*100 for row in values]),
            speedup_median=first["median_ns"]/second["median_ns"]))
    cpu_model = next((line.split(":", 1)[1].strip() for line in Path("/proc/cpuinfo").read_text().splitlines()
                      if line.startswith("model name")), "unknown")
    report = dict(kind="host RAM quantization microbenchmark; not Dell/ATI FPS", width=1400, height=1050,
        samples=args.samples, warmup_pairs=4, bits=args.bits, optimization=args.optimization,
        before_sha256=hashlib.sha256((out/"before.c").read_bytes()).hexdigest(),
        after_sha256=hashlib.sha256((out/"after.c").read_bytes()).hexdigest(),
        host_cpu=cpu_model, host_platform=platform.platform(), pinned_cpu=rows[0]["pinned_cpu"],
        gcc=subprocess.check_output(["gcc", "--version"], text=True).splitlines()[0],
        compile_command=flags, pixel_equivalence_all_samples=True,
        unchanged_function_signature=True,
        limitations=["No GPU, VRAM, compositor or physical display is measured.",
          "The 32-bit build targets Pentium III instructions but executes on the recorded host CPU.",
          "Each input is restored outside timing; each full before/after output is compared outside timing.",
          "Host scheduling, frequency, cache hierarchy and memory bandwidth differ from the Dell.",
          "The historical PERFRESULT did not record GUI palette depth; a new export line cannot recover it."], cases=cases)
    (out / "result.json").write_text(json.dumps(report, indent=2)+"\n", encoding="utf-8")
    lines=["# Quantizer A/B RAM microbenchmark", "", report["kind"], "",
           f"1400×1050, {args.bits}-bit, {args.optimization}, {args.samples} samples, 4 warmed pairs, CPU `{cpu_model}`.", "",
           "| Pattern | Depth | Before median ms | After median ms | Median change | p95 change |", "| --- | ---: | ---: | ---: | ---: | ---: |"]
    for case in cases:
        lines.append(f"| {case['pattern']} | {case['depth']} | {case['before']['median_ns']/1e6:.3f} | "
            f"{case['after']['median_ns']/1e6:.3f} | {case['median_change_percent']:+.1f}% | {case['p95_change_percent']:+.1f}% |")
    lines += ["", "Negative latency change is faster. Full output equivalence passed for every timed and warmup sample.", ""]
    lines += [f"- {note}" for note in report["limitations"]]
    (out / "result.md").write_text("\n".join(lines)+"\n", encoding="utf-8")
    print(json.dumps({key: report[key] for key in ("kind", "host_cpu", "bits", "optimization", "cases")}, indent=2))


if __name__ == "__main__":
    main()
