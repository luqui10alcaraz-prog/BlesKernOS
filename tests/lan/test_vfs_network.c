/* Race and validation tests for the production mount table. */
#include "../../kernel/include/vfs_network.h"
#include "../../kernel/include/vfs_remote.h"
#include "../../kernel/include/block.h"
#include "../../kernel/include/klock.h"
#include <pthread.h>
#include <assert.h>
#include <stdlib.h>
#include <string.h>

static pthread_mutex_t spin=PTHREAD_MUTEX_INITIALIZER,gate=PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t condition=PTHREAD_COND_INITIALIZER;
static bool block_stat,entered,release_gate,conflict,malformed;
uint32_t kspin_lock_irqsave(kspinlock_t *l) { (void)l;pthread_mutex_lock(&spin);return 0; }
void kspin_unlock_irqrestore(kspinlock_t *l,uint32_t f) { (void)l;(void)f;pthread_mutex_unlock(&spin); }
void *kzalloc(size_t n) { return calloc(1,n); }
void kfree(void *p) { free(p); }
void *kmemset(void *p,int c,size_t n) { return memset(p,c,n); }
void *kmemcpy(void *d,const void *s,size_t n) { return memcpy(d,s,n); }
size_t kstrlen(const char *s) { return strlen(s); }
char *kstrncpy(char *d,const char *s,size_t n) { return strncpy(d,s,n); }
uint32_t pit_get_frequency_hz(void) { return 100; }
block_device_t *block_get(const char *name) { (void)name;return 0; }
bool vfs_stat(const char *path,vfs_dir_entry_t *out) { (void)out;return conflict && !strcmp(path,"/NET1"); }
bool vfs_remote_call(vfs_remote_message_t *m,uint32_t timeout) {
    (void)timeout;
    if(m->operation==BK_VFS_REMOTE_PROBE) { m->result=0;m->length=1;m->data[0]=3;return true; }
    if(m->operation==BK_VFS_REMOTE_READ) {
        const char *content="hello";uint32_t n=m->offset<5U ? 5U-m->offset : 0U;
        if(n>m->flags)n=m->flags;
        memcpy(m->data,content+(m->offset<5U ? m->offset : 5U),n);
        m->result=(int32_t)n;m->length=n;return true;
    }
    if(m->operation!=BK_VFS_REMOTE_STAT)return false;
    pthread_mutex_lock(&gate);
    if(block_stat) { entered=true;pthread_cond_broadcast(&condition);while(!release_gate)pthread_cond_wait(&condition,&gate); }
    pthread_mutex_unlock(&gate);
    vfs_dir_entry_t entry={0};strcpy(entry.name,"hello.txt");entry.type=VFS_NODE_FILE;entry.size=9;
    memcpy(m->data,&entry,sizeof(entry));m->result=0;m->length=malformed ? 1U : sizeof(entry);return true;
}
static void *stat_thread(void *result) {
    vfs_dir_entry_t entry;*(bool *)result=vfs_network_stat("/NET0/hello.txt",&entry);return 0;
}
int main(void) {
    const uint8_t first[4]={10,0,0,1},second[4]={10,0,0,2};vfs_dir_entry_t entry;
    assert(vfs_network_mount(0,first,"Public")==0);
    assert(vfs_network_contains("/net0/hello") && !vfs_network_contains("/net00"));
    assert(vfs_network_stat("/NET0/hello.txt",&entry) && entry.size==9);
    char content[8]={0};assert(vfs_network_pin("/NET0/hello.txt")==0);
    assert(vfs_network_unmount(0)==-16);
    assert(vfs_network_read("/NET0/hello.txt",1,content,7)==4 && !memcmp(content,"ello",4));
    vfs_network_unpin(0);
    malformed=true;assert(!vfs_network_stat("/NET0/hello.txt",&entry));malformed=false;
    conflict=true;assert(vfs_network_mount(1,first,"Public")==-17);conflict=false;
    block_stat=true;bool old_result=true;pthread_t worker;
    assert(!pthread_create(&worker,0,stat_thread,&old_result));
    pthread_mutex_lock(&gate);while(!entered)pthread_cond_wait(&condition,&gate);pthread_mutex_unlock(&gate);
    assert(vfs_network_unmount(0)==0);
    assert(vfs_network_mount(0,second,"Other")==0);
    pthread_mutex_lock(&gate);release_gate=true;pthread_cond_broadcast(&condition);pthread_mutex_unlock(&gate);
    assert(!pthread_join(worker,0));assert(!old_result);
    assert(vfs_network_unmount(0)==0 && vfs_network_unmount(0)==-2);
    return 0;
}
