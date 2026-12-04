"""Production console routing must never enter an owner's LBS in a child CR3."""
from pathlib import Path
import re, subprocess, tempfile
root=Path(__file__).resolve().parents[2]
source=(root/'kernel/console/vga.c').read_text()
def function(name):
    match=re.search(r'^(?:static )?(?:void|bool) '+name+r'\([^;]*?\)\s*\{',source,re.M)
    start=match.start();pos=match.end();depth=1
    while depth:
        depth+=(source[pos]=='{')-(source[pos]=='}');pos+=1
    return source[start:pos]+'\n'
globals=source[source.index('static vga_output_char_t output_sink'):source.index('/* stdin')]
code=r'''
#include <stdint.h>
#include <stdbool.h>
#include <assert.h>
#include <string.h>
#include <stdio.h>
typedef void (*vga_output_char_t)(char,void*);
typedef void (*vga_output_clear_t)(void*);
typedef int kspinlock_t;
#define KSPINLOCK_INITIALIZER 0
#define VGA_WIDTH 80
#define VGA_HEIGHT 25
static uint32_t pid=7,route;
static int cur_x,cur_y,cur_color,serial_count,clears;
static uint16_t screen[80*25],*vga_buf=screen;
static kspinlock_t console_text_lock;
static char output[100000];static unsigned used;
uint32_t kspin_lock_irqsave(kspinlock_t *l){assert(!*l);*l=1;return 0;}
void kspin_unlock_irqrestore(kspinlock_t *l,uint32_t f){(void)f;assert(*l);*l=0;}
uint32_t task_current_process_id(void){return pid;}
uint32_t task_current_console_route(void){return route;}
void task_set_current_console_route(uint32_t r){route=r;}
bool recovery_console_graphics_active(void){return false;}
void recovery_console_clear(void){}
void recovery_console_putchar(char c,int x){(void)c;(void)x;}
bool vga_text_mapping_owned(void){return false;}
void admin_capture_char(char c){(void)c;}
void serial_putchar(char c){(void)c;serial_count++;}
uint16_t make_entry(char c,int color){(void)color;return c;}
void scroll(void){}
void update_hw_cursor(void){}
void vga_console_input_reset(void){}
static void sink(char c,void *ctx){assert(pid==7 && ctx==output);assert(used+1<sizeof(output));output[used++]=c;output[used]=0;}
static void clear(void *ctx){assert(pid==7 && ctx==output);clears++;used=0;output[0]=0;}
''' + globals + function('vga_clear') + function('vga_putchar') + function('vga_set_output_sink') + r'''
int main(void){
 vga_set_output_sink(sink,clear,output);assert(route==7);
 pid=8;vga_putchar('h');vga_putchar('i');assert(!used && serial_count==2);
 vga_console_output_drain();assert(!used);
 pid=7;vga_console_output_drain();assert(!strcmp(output,"hi"));
 pid=8;vga_putchar('!');pid=7;vga_putchar('\n');assert(!strcmp(output,"hi!\n"));
 pid=8;vga_putchar('x');vga_clear();vga_putchar('y');assert(!clears);
 pid=7;vga_console_output_drain();assert(clears==1 && !strcmp(output,"y"));
 pid=8;for(unsigned i=0;i<VGA_CONSOLE_OUTPUT_CAPACITY+10;i++)vga_putchar('a');
 pid=7;vga_console_output_drain();assert(strstr(output,"salida visual desbordada"));
 pid=8;vga_putchar('z');pid=7;vga_set_output_sink(NULL,NULL,NULL);
 vga_set_output_sink(sink,clear,output);used=0;output[0]=0;
 vga_console_output_drain();assert(!used);
 puts("PASS production console: child output/clear deferred, callbacks owner-only, ordered drain, bounded overflow, stale queue discarded");
}
'''
with tempfile.TemporaryDirectory(prefix='bk-console-owner-') as tmp:
    p=Path(tmp);(p/'test.c').write_text(code)
    subprocess.run(['gcc','-Wall','-Wextra','-Werror','-fsanitize=address,undefined','-no-pie',str(p/'test.c'),'-o',str(p/'test')],check=True)
    subprocess.run([str(p/'test')],check=True)
