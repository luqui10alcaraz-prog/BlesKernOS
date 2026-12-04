#!/usr/bin/env python3
"""Exercise real compacted ET_REL callback/data relocations and gzip envelope."""
import gzip
import importlib.util
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
spec = importlib.util.spec_from_file_location('compact_scv', ROOT/'tools/compact_scv.py')
module = importlib.util.module_from_spec(spec)
spec.loader.exec_module(module)

with tempfile.TemporaryDirectory(prefix='scv-compaction-') as temporary:
    directory = Path(temporary)
    source = directory/'saver.c'
    source.write_text('''
extern int runtime_input(void);
extern int unused_import(void);
static int initialized=11, storage;
static int first(int x) { storage=x+initialized; return storage; }
static int second(int x) { return storage+x+runtime_input(); }
static int (*callbacks[])(int)={first,second};
int dead_code(void) { return unused_import(); }
int bleskernos_program_main(void) {
 return callbacks[0](7)+callbacks[1](5);
}
''')
    harness = directory/'host.c'
    harness.write_text('''
#include <assert.h>
extern int bleskernos_program_main(void);
int runtime_input(void) { return 3; }
int main(void) { assert(bleskernos_program_main()==44); }
''')
    raw, compacted, binary = directory/'raw.o', directory/'compact.o', directory/'host'
    subprocess.run(['gcc','-m32','-fno-pic','-fno-pie','-fno-stack-protector',
                    '-ffunction-sections','-fdata-sections','-g','-O0','-c',str(source),'-o',str(raw)],check=True)
    report = module.compact(raw, compacted)
    assert report['after']['sections'] < report['before']['sections']
    assert report['after']['imports'] == ['runtime_input']
    assert report['before']['imports'] == ['runtime_input','unused_import']
    subprocess.run(['gcc','-m32','-no-pie',str(harness),str(compacted),'-o',str(binary)],check=True)
    subprocess.run([str(binary)],check=True)
    gzip_path, retained = directory/'packed.SCV', directory/'raw.SCV'
    packed_report = module.compact(raw, gzip_path, compressed=True, raw_output=retained)
    assert gzip.decompress(gzip_path.read_bytes()) == compacted.read_bytes() == retained.read_bytes()
    assert gzip_path.read_bytes()[3] == 0  # gzip flags consumed by the native loader
    assert packed_report['output_bytes'] == gzip_path.stat().st_size
    for invalid in (b'', raw.read_bytes()[:51], raw.read_bytes()[:100], b'X'+raw.read_bytes()[1:]):
        try:
            module.inspect(invalid)
            raise AssertionError('malformed ELF accepted')
        except ValueError:
            pass
    print('PASS: callback/data/BSS/PC32 relocations execute after compaction; unused import removed; ELF symbols retained; gzip roundtrip and malformed ELF checks')
