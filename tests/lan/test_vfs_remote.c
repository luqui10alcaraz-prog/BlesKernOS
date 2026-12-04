/* Host concurrency test of the real kernel broker; no mock filesystem. */
#include "../../kernel/include/vfs_remote.h"
#include "../../kernel/include/klock.h"
#include "../../kernel/include/kernel_domains.h"
#include <assert.h>
#include <pthread.h>
#include <time.h>
#include <unistd.h>
#include <string.h>
#include <stdlib.h>

static pthread_mutex_t mutex=PTHREAD_MUTEX_INITIALIZER;
static __thread uint32_t pid;
static __thread bool dropped;
static bool fail_copy_to,fail_copy_from,provider_enabled=true;
uint32_t kspin_lock_irqsave(kspinlock_t *l) { (void)l;pthread_mutex_lock(&mutex);return 0; }
void kspin_unlock_irqrestore(kspinlock_t *l,uint32_t f) { (void)l;(void)f;pthread_mutex_unlock(&mutex); }
uint32_t task_current_process_id(void) { return pid; }
uint32_t task_current_pid(void) { return pid+1000; }
bool task_exit_requested(void) { return false; }
uint32_t pit_get_ticks(void) { struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return (uint32_t)(t.tv_sec*100U+t.tv_nsec/10000000U); }
uint32_t pit_get_frequency_hz(void) { return 100; }
bool admin_is_vfs_provider(uint32_t p) { return p==100 && provider_enabled; }
void *kmalloc(size_t n) { return malloc(n); }
void *kzalloc(size_t n) { return calloc(1,n); }
void kfree(void *p) { free(p); }
void *kmemset(void *p,int c,size_t n) { return memset(p,c,n); }
bool copy_to_user(void *d,const void *s,uint32_t n) { if(fail_copy_to)return false;memcpy(d,s,n);return true; }
bool copy_from_user(void *d,const void *s,uint32_t n) { if(fail_copy_from)return false;memcpy(d,s,n);return true; }
bool copy_string_from_user(char *d,uint32_t n,const char *s) {
    if(fail_copy_from || !s || strlen(s)>=n)return false;
    strcpy(d,s);return true;
}
int32_t vfs_network_mount(uint32_t slot,const uint8_t ip[4],const char *share) {
    (void)slot;(void)ip;(void)share;return -5;
}
int32_t vfs_network_unmount(uint32_t slot) { (void)slot;return -5; }
void kernel_domains_drop_current(kernel_domain_snapshot_t *s) { (void)s;assert(!dropped);dropped=true; }
void kernel_domains_restore(const kernel_domain_snapshot_t *s) { (void)s;assert(dropped);dropped=false; }
bool task_event_wait_prepare(uint32_t k) { (void)k;return true; }
bool task_event_wait_commit(uint32_t k,uint32_t t) { (void)k;(void)t;usleep(1000);return true; }
void task_event_wait_cancel(uint32_t k) { (void)k; }
uint32_t task_event_signal(uint32_t k) { (void)k;return 1; }
void task_sleep(uint32_t t) { (void)t;usleep(1000); }

typedef struct { uint32_t pid,timeout;bool ok;vfs_remote_message_t message; } client_t;
static void *client_main(void *p) {
    client_t *c=p;pid=c->pid;c->message.operation=1;c->message.length=4;
    memcpy(c->message.data,"test",4);
    c->message.data[4]=0xaa;c->message.path[1]=0xaa;
    c->ok=vfs_remote_call(&c->message,c->timeout);
    assert(!dropped);return 0;
}
static void *probe_main(void *p) {
    uint8_t ip[4]={10,9,0,10};uint32_t *value=p;pid=220;
    assert(bk_network_share_probe(ip,"Public",value)==0);return 0;
}
static void take(vfs_remote_message_t *m) {
    for(unsigned i=0;i<5000;i++) { if(vfs_remote_take(m))return;usleep(1000); }
    assert(!"provider did not receive request");
}
int main(void) {
    pid=100;assert(vfs_remote_register());assert(!vfs_remote_register());
    client_t c={.pid=200,.timeout=200};pthread_t thread;
    assert(!pthread_create(&thread,0,client_main,&c));
    vfs_remote_message_t m;take(&m);
    assert(m.process_id==200 && m.thread_id==1200 && m.length==4 && !memcmp(m.data,"test",4));
    assert(!m.data[4] && !m.path[1]);
    uint64_t cookie=m.cookie;pid=300;assert(!vfs_remote_reply(&m));pid=100;
    m.result=42;m.length=2;memcpy(m.data,"ok",2);
    assert(vfs_remote_reply(&m));assert(!vfs_remote_reply(&m));
    assert(!pthread_join(thread,0));assert(c.ok && c.message.result==42 && !memcmp(c.message.data,"ok",2));
    assert(c.message.cookie==cookie && c.message.process_id==200);
    assert(!c.message.data[2]);

    pid=400;memset(&m,0,sizeof(m));m.operation=1;m.length=VFS_REMOTE_DATA_MAX+1U;
    assert(!vfs_remote_call(&m,20));m.length=0;memset(m.path,'x',sizeof(m.path));
    assert(!vfs_remote_call(&m,20));pid=100;

    client_t timed={.pid=201,.timeout=3};
    assert(!pthread_create(&thread,0,client_main,&timed));take(&m);
    assert(!pthread_join(thread,0));assert(!timed.ok);assert(!vfs_remote_reply(&m));

    client_t dead={.pid=202,.timeout=200};
    assert(!pthread_create(&thread,0,client_main,&dead));take(&m);
    vfs_remote_process_cleanup(202);assert(!vfs_remote_reply(&m));
    assert(!pthread_join(thread,0));assert(!dead.ok);

    client_t gone={.pid=203,.timeout=200};
    assert(!pthread_create(&thread,0,client_main,&gone));take(&m);
    vfs_remote_unregister();assert(!vfs_remote_reply(&m));
    assert(!pthread_join(thread,0));assert(!gone.ok);
    assert(vfs_remote_register());
    client_t many[VFS_REMOTE_SLOTS+1]={0};pthread_t threads[VFS_REMOTE_SLOTS];
    for(unsigned i=0;i<VFS_REMOTE_SLOTS;i++) {
        many[i].pid=300+i;many[i].timeout=200;
        assert(!pthread_create(&threads[i],0,client_main,&many[i]));take(&m);
    }
    pid=400;many[VFS_REMOTE_SLOTS].message.operation=1;
    assert(!vfs_remote_call(&many[VFS_REMOTE_SLOTS].message,20));
    pid=100;vfs_remote_process_cleanup(100);
    for(unsigned i=0;i<VFS_REMOTE_SLOTS;i++) {
        assert(!pthread_join(threads[i],0));assert(!many[i].ok);
    }
    pid=400;assert(!bk_vfs_provider_register());
    pid=100;assert(bk_vfs_provider_register());
    client_t bridge={.pid=210,.timeout=200};
    assert(!pthread_create(&thread,0,client_main,&bridge));
    fail_copy_to=true;
    for(unsigned i=0;i<5000;i++) {
        if(!bk_vfs_provider_take(&m)) { usleep(1000); if(i>20)break; }
    }
    fail_copy_to=false;take(&m); /* failed copy returned request to queue */
    assert(vfs_remote_requeue(m.cookie));assert(bk_vfs_provider_take(&m));
    pid=400;assert(!bk_vfs_provider_reply(&m));pid=100;
    fail_copy_from=true;assert(!bk_vfs_provider_reply(&m));fail_copy_from=false;
    m.result=7;m.length=0;assert(bk_vfs_provider_reply(&m));
    assert(!pthread_join(thread,0));assert(bridge.ok && bridge.message.result==7);
    client_t revoked={.pid=211,.timeout=200};
    assert(!pthread_create(&thread,0,client_main,&revoked));take(&m);
    provider_enabled=false;assert(!bk_vfs_provider_reply(&m));
    assert(!pthread_join(thread,0));assert(!revoked.ok);
    assert(!bk_vfs_provider_register());provider_enabled=true;
    assert(bk_vfs_provider_register());
    uint32_t share_flags=0;assert(!pthread_create(&thread,0,probe_main,&share_flags));take(&m);
    assert(m.operation==BK_VFS_REMOTE_PROBE && m.length==4 && !strcmp(m.path2,"Public"));
    m.result=0;m.length=1;m.data[0]=3;assert(bk_vfs_provider_reply(&m));
    assert(!pthread_join(thread,0) && share_flags==3);
    bk_vfs_provider_unregister();return 0;
}
