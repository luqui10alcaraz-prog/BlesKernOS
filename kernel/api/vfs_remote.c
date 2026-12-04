#include "../include/vfs_remote.h"
#include "../include/kernel_domains.h"
#include "../include/klock.h"
#include "../include/task.h"
#include "../include/pit.h"

enum { REMOTE_FREE, REMOTE_QUEUED, REMOTE_TAKEN, REMOTE_DONE, REMOTE_OFFLINE };
typedef struct { vfs_remote_message_t message; uint32_t state; } remote_slot_t;
static remote_slot_t slots[VFS_REMOTE_SLOTS];
static kspinlock_t lock=KSPINLOCK_INITIALIZER;
static uint32_t provider_pid,provider_event;
static uint64_t sequence;

static bool terminate_path(char *path) {
    bool ended=false;
    for(uint32_t i=0;i<VFS_REMOTE_PATH_MAX;i++) {
        if(ended)path[i]=0;
        else if(!path[i])ended=true;
    }
    return ended;
}

bool vfs_remote_register(void) {
    uint32_t pid=task_current_process_id(),irq;
    if(!pid)return false;
    irq=kspin_lock_irqsave(&lock);
    bool ok=!provider_pid;
    if(ok)provider_pid=pid;
    kspin_unlock_irqrestore(&lock,irq);return ok;
}
static void provider_offline_locked(uint32_t pid) {
    if(provider_pid!=pid)return;
    provider_pid=0;
    for(uint32_t i=0;i<VFS_REMOTE_SLOTS;i++)
        if(slots[i].state==REMOTE_QUEUED || slots[i].state==REMOTE_TAKEN)
            slots[i].state=REMOTE_OFFLINE;
}
static void wake_waiters(void) {
    for(uint32_t i=0;i<VFS_REMOTE_SLOTS;i++)
        (void)task_event_signal((uint32_t)(uintptr_t)&slots[i]);
    (void)task_event_signal((uint32_t)(uintptr_t)&provider_event);
}
void vfs_remote_unregister(void) {
    uint32_t irq=kspin_lock_irqsave(&lock);
    uint32_t pid=task_current_process_id();bool changed=pid && provider_pid==pid;
    provider_offline_locked(pid);
    kspin_unlock_irqrestore(&lock,irq);if(changed)wake_waiters();
}
void vfs_remote_process_cleanup(uint32_t pid) {
    if(!pid)return;
    uint32_t irq=kspin_lock_irqsave(&lock);
    bool changed=provider_pid==pid;
    provider_offline_locked(pid);
    for(uint32_t i=0;i<VFS_REMOTE_SLOTS;i++)
        if(slots[i].state!=REMOTE_FREE && slots[i].message.process_id==pid) {
            slots[i].state=REMOTE_FREE;changed=true;
        }
    kspin_unlock_irqrestore(&lock,irq);if(changed)wake_waiters();
}
bool vfs_remote_call(vfs_remote_message_t *message,uint32_t timeout_ticks) {
    if(!message || !message->operation || message->length>VFS_REMOTE_DATA_MAX ||
       !timeout_ticks || timeout_ticks>0x7fffffffU)return false;
    uint32_t pid=task_current_process_id(),tid=task_current_pid(),index,irq;
    uint32_t start=pit_get_ticks();uint64_t cookie;
    irq=kspin_lock_irqsave(&lock);
    if(!provider_pid || provider_pid==pid) {
        kspin_unlock_irqrestore(&lock,irq);return false;
    }
    for(index=0;index<VFS_REMOTE_SLOTS;index++)if(slots[index].state==REMOTE_FREE)break;
    if(index==VFS_REMOTE_SLOTS){kspin_unlock_irqrestore(&lock,irq);return false;}
    cookie=++sequence;if(!cookie)cookie=++sequence;
    slots[index].message=*message;
    if(!terminate_path(slots[index].message.path) ||
       !terminate_path(slots[index].message.path2)) {
        kspin_unlock_irqrestore(&lock,irq);return false;
    }
    for(uint32_t n=message->length;n<VFS_REMOTE_DATA_MAX;n++)slots[index].message.data[n]=0;
    slots[index].message.cookie=cookie;slots[index].message.process_id=pid;
    slots[index].message.thread_id=tid;slots[index].message.result=0;slots[index].state=REMOTE_QUEUED;
    kspin_unlock_irqrestore(&lock,irq);
    (void)task_event_signal((uint32_t)(uintptr_t)&provider_event);
    kernel_domain_snapshot_t saved;kernel_domains_drop_current(&saved);
    bool ok=false;uint32_t key=(uint32_t)(uintptr_t)&slots[index];
    for(;;) {
        bool armed=task_event_wait_prepare(key);
        irq=kspin_lock_irqsave(&lock);
        if(slots[index].message.cookie!=cookie || slots[index].state==REMOTE_FREE) {
            kspin_unlock_irqrestore(&lock,irq);break;
        }
        if(slots[index].state==REMOTE_DONE) {
            *message=slots[index].message;slots[index].state=REMOTE_FREE;ok=true;
            kspin_unlock_irqrestore(&lock,irq);break;
        }
        if(slots[index].state==REMOTE_OFFLINE || task_exit_requested() ||
           (uint32_t)(pit_get_ticks()-start)>=timeout_ticks) {
            slots[index].state=REMOTE_FREE;kspin_unlock_irqrestore(&lock,irq);break;
        }
        kspin_unlock_irqrestore(&lock,irq);
        if(armed)(void)task_event_wait_commit(key,1U);else task_sleep(1U);
    }
    task_event_wait_cancel(key);kernel_domains_restore(&saved);return ok;
}
bool vfs_remote_take(vfs_remote_message_t *out) {
    if(!out)return false;
    uint32_t pid=task_current_process_id(),irq=kspin_lock_irqsave(&lock);
    if(!pid || pid!=provider_pid){kspin_unlock_irqrestore(&lock,irq);return false;}
    for(uint32_t i=0;i<VFS_REMOTE_SLOTS;i++)if(slots[i].state==REMOTE_QUEUED) {
        *out=slots[i].message;slots[i].state=REMOTE_TAKEN;
        kspin_unlock_irqrestore(&lock,irq);return true;
    }
    kspin_unlock_irqrestore(&lock,irq);return false;
}
bool vfs_remote_reply(const vfs_remote_message_t *reply) {
    if(!reply || !reply->cookie || reply->length>VFS_REMOTE_DATA_MAX)return false;
    uint32_t pid=task_current_process_id(),irq=kspin_lock_irqsave(&lock);
    if(!pid || pid!=provider_pid){kspin_unlock_irqrestore(&lock,irq);return false;}
    for(uint32_t i=0;i<VFS_REMOTE_SLOTS;i++)
        if(slots[i].state==REMOTE_TAKEN && slots[i].message.cookie==reply->cookie) {
            /* Preserve request identity; provider controls only the result. */
            slots[i].message.result=reply->result;slots[i].message.length=reply->length;
            for(uint32_t n=0;n<reply->length;n++)slots[i].message.data[n]=reply->data[n];
            for(uint32_t n=reply->length;n<VFS_REMOTE_DATA_MAX;n++)slots[i].message.data[n]=0;
            slots[i].state=REMOTE_DONE;
            kspin_unlock_irqrestore(&lock,irq);
            (void)task_event_signal((uint32_t)(uintptr_t)&slots[i]);return true;
        }
    kspin_unlock_irqrestore(&lock,irq);return false;
}
bool vfs_remote_requeue(uint64_t cookie) {
    uint32_t pid=task_current_process_id(),irq=kspin_lock_irqsave(&lock);
    if(!pid || pid!=provider_pid){kspin_unlock_irqrestore(&lock,irq);return false;}
    for(uint32_t i=0;i<VFS_REMOTE_SLOTS;i++)
        if(slots[i].state==REMOTE_TAKEN && slots[i].message.cookie==cookie) {
            slots[i].state=REMOTE_QUEUED;kspin_unlock_irqrestore(&lock,irq);
            (void)task_event_signal((uint32_t)(uintptr_t)&provider_event);return true;
        }
    kspin_unlock_irqrestore(&lock,irq);return false;
}
void vfs_remote_wait(uint32_t timeout_ticks) {
    uint32_t key=(uint32_t)(uintptr_t)&provider_event;
    bool armed=task_event_wait_prepare(key),pending=false;
    uint32_t pid=task_current_process_id(),irq=kspin_lock_irqsave(&lock);
    if(!pid || pid!=provider_pid)pending=true;
    for(uint32_t i=0;i<VFS_REMOTE_SLOTS;i++)if(slots[i].state==REMOTE_QUEUED)pending=true;
    kspin_unlock_irqrestore(&lock,irq);
    if(!pending) {
        if(armed)(void)task_event_wait_commit(key,timeout_ticks);
        else task_sleep(timeout_ticks?timeout_ticks:1U);
    }
    task_event_wait_cancel(key);
}
