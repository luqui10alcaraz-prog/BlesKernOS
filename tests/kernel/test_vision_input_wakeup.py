#!/usr/bin/env python3
"""Production input publishers and IPC wait: latched wakeups at every race boundary."""
from pathlib import Path
import subprocess
import tempfile

root=Path(__file__).resolve().parents[2]
def function(source, signature):
    start=source.index(signature)
    brace=source.index('{',start)
    depth=1
    end=brace+1
    while depth:
        depth+=(source[end]=='{')-(source[end]=='}')
        end+=1
    return source[start:end]+'\n'
ipc=(root/'kernel/api/vision_ipc.c').read_text()
mouse=(root/'kernel/drivers/input/mouse_core.c').read_text()
keyboard=(root/'kernel/drivers/input/keyboard.c').read_text()
code=r'''
#include <assert.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
typedef int kspinlock_t;
#define KSPINLOCK_INITIALIZER 0
static unsigned locks,signals,commits,sleeps,last_timeout;
static bool armed,fired,native;
static void (*prepare_hook)(void),(*commit_hook)(void);
static uint32_t kspin_lock_irqsave(kspinlock_t *l){assert(!*l);*l=1;locks++;return 0;}
static void kspin_unlock_irqrestore(kspinlock_t *l,uint32_t f){(void)f;assert(*l);*l=0;locks--;}
static unsigned task_event_signal(uint32_t key){(void)key;assert(!locks);signals++;if(armed)fired=true;return armed;}
static unsigned task_current_pid(void){return 7;}
static bool linux_native_gpu_pending(void){return native;}
static bool task_event_wait_prepare(uint32_t key){(void)key;armed=true;fired=false;if(prepare_hook)prepare_hook();return true;}
static bool task_event_wait_commit(uint32_t key,unsigned timeout){(void)key;commits++;last_timeout=timeout;if(commit_hook)commit_hook();if(!fired)sleeps++;return !fired;}
static void task_event_wait_cancel(uint32_t key){(void)key;armed=false;}
static void task_sleep(unsigned timeout){last_timeout=timeout;sleeps++;}
static uint32_t server_pid=7,server_event;
static bool work_pending;
static kspinlock_t lock;
#define VISION_IPC_SLOTS 2
static struct {unsigned state;} slots[VISION_IPC_SLOTS];
'''+function(ipc,'void vision_ipc_notify_work(')+function(ipc,'void bk_vision_ipc_wait(')+r'''
typedef struct {int x,y,wheel;uint8_t buttons,device_id;} mouse_state_t;
static bool g_injected_active;
'''+mouse[mouse.index('#define MOUSE_EVENTS'):mouse.index('bool mouse_pop_event(')]+r'''
#define KBD_BUF_SIZE 256
typedef struct {uint8_t key;bool pressed;} kbd_key_event_t;
static kbd_key_event_t kbd_events[KBD_BUF_SIZE],kbd_app_events[KBD_BUF_SIZE];
static unsigned kbd_evt_head,kbd_evt_tail,kbd_app_head,kbd_app_tail;
static bool evt_full(void){return (kbd_evt_head+1)%KBD_BUF_SIZE==kbd_evt_tail;}
static bool app_evt_full(void){return (kbd_app_head+1)%KBD_BUF_SIZE==kbd_app_tail;}
#define cli() ((void)0)
#define sti() ((void)0)
'''+function(keyboard,'static void evt_push(')+r'''
static void key_hook(void){evt_push('a',true);}
static void mouse_hook(void){mouse_state_t m={.x=4,.y=9};mouse_publish_state(&m);}
static void reset(void){signals=commits=sleeps=0;work_pending=false;prepare_hook=commit_hook=NULL;native=false;}
int main(void){
 reset();for(unsigned i=0;i<500;i++){mouse_state_t m={.x=i};mouse_publish_state(&m);}
 assert(signals==1 && work_pending && mouse_head==1 && mouse_events[0].x==499);
 bk_vision_ipc_wait(4);assert(commits==0 && !work_pending);
 key_hook();assert(signals==2 && kbd_events[0].key=='a' && kbd_app_events[0].pressed);
 bk_vision_ipc_wait(4);assert(commits==0);
 reset();prepare_hook=mouse_hook;bk_vision_ipc_wait(4);assert(signals==1 && commits==0 && sleeps==0);
 reset();commit_hook=key_hook;bk_vision_ipc_wait(4);assert(signals==1 && commits==1 && sleeps==0);
 commit_hook=NULL;bk_vision_ipc_wait(4);assert(commits==1 && !work_pending);
 bk_vision_ipc_wait(4);assert(commits==2 && sleeps==1 && last_timeout==4);
 reset();native=true;bk_vision_ipc_wait(4);assert(last_timeout==1);
 reset();slots[0].state=1;bk_vision_ipc_wait(4);assert(commits==0);slots[0].state=0;
 reset();server_pid=0;key_hook();assert(!signals);bk_vision_ipc_wait(4);assert(!commits);
 puts("PASS production keyboard/mouse wakeups, 500 movement packets -> one task signal, notifications before/during prepare and before commit, queued IPC and native polling");
}
'''
with tempfile.TemporaryDirectory(prefix='bk-input-wakeup-') as folder:
    p=Path(folder)
    (p/'test.c').write_text(code)
    subprocess.run(['gcc','-O2','-Wall','-Wextra','-Werror','-fsanitize=address,undefined',
                    str(p/'test.c'),'-o',str(p/'test')],check=True)
    subprocess.run([str(p/'test')],check=True)
