#include "../../include/vfs_network.h"
#include "../../include/vfs_remote.h"
#include "../../include/block.h"
#include "../../include/memory.h"
#include "../../include/pit.h"
#include "../../include/klock.h"

#define NETWORK_MOUNTS 8U
typedef struct { uint32_t state,references;uint64_t generation;uint8_t ip[4];char share[32]; } mount_t;
static mount_t mounts[NETWORK_MOUNTS];
static uint64_t generation;
static kspinlock_t mount_lock=KSPINLOCK_INITIALIZER;

static int network_slot(const char *path) {
    if(!path || path[0]!='/' || !path[1] || !path[2] || !path[3] || !path[4])return -1;
    char n=path[1],e=path[2],t=path[3];
    if(n>='a' && n<='z')n-=32;
    if(e>='a' && e<='z')e-=32;
    if(t>='a' && t<='z')t-=32;
    if(n!='N' || e!='E' || t!='T' || path[4]<'0' || path[4]>'7' ||
       (path[5] && path[5]!='/'))return -1;
    return path[4]-'0';
}
bool vfs_network_contains(const char *full) {
    int slot=network_slot(full);if(slot<0)return false;
    uint32_t irq=kspin_lock_irqsave(&mount_lock);bool found=mounts[slot].state!=0;
    kspin_unlock_irqrestore(&mount_lock,irq);return found;
}
static int32_t network_call(uint32_t slot,uint32_t operation,const char *relative,
                            uint32_t offset,uint32_t flags,vfs_remote_message_t *message) {
    if(slot>=NETWORK_MOUNTS)return -5;
    uint32_t irq=kspin_lock_irqsave(&mount_lock);mount_t snapshot=mounts[slot];
    kspin_unlock_irqrestore(&mount_lock,irq);
    if(snapshot.state!=2U)return -5;
    kmemset(message,0,sizeof(*message));message->operation=operation;
    message->offset=offset;message->flags=flags;
    message->mount_id=slot;message->length=4;
    kmemcpy(message->data,snapshot.ip,4);
    kstrncpy(message->path2,snapshot.share,sizeof(message->path2)-1U);
    kstrncpy(message->path,relative,sizeof(message->path)-1U);
    uint32_t hz=pit_get_frequency_hz();
    if(!vfs_remote_call(message,(hz?hz:100U)*15U))return -5;
    irq=kspin_lock_irqsave(&mount_lock);
    bool valid=mounts[slot].state==2U && mounts[slot].generation==snapshot.generation;
    kspin_unlock_irqrestore(&mount_lock,irq);if(!valid)return -5;
    return message->result;
}
int32_t vfs_network_mount(uint32_t slot,const uint8_t ip[4],const char *share) {
    if(slot>=NETWORK_MOUNTS || !ip || !share || !share[0] || kstrlen(share)>31U)return -22;
    uint32_t irq=kspin_lock_irqsave(&mount_lock);bool occupied=mounts[slot].state!=0;
    kspin_unlock_irqrestore(&mount_lock,irq);if(occupied)return -17;
    char root[]="/NET0",device[]="net0";root[4]=(char)('0'+slot);device[3]=root[4];
    vfs_dir_entry_t entry;
    if(block_get(device) || vfs_stat(root,&entry))return -17;
    vfs_remote_message_t *m=kzalloc(sizeof(*m));if(!m)return -12;
    irq=kspin_lock_irqsave(&mount_lock);mount_t *mount=&mounts[slot];
    if(mount->state){kspin_unlock_irqrestore(&mount_lock,irq);kfree(m);return -17;}
    mount->state=1U;
    mount->generation=++generation;if(!mount->generation)mount->generation=++generation;
    uint64_t token=mount->generation;
    kmemcpy(mount->ip,ip,4);kstrncpy(mount->share,share,sizeof(mount->share)-1U);
    kspin_unlock_irqrestore(&mount_lock,irq);
    m->operation=BK_VFS_REMOTE_PROBE;m->mount_id=slot;m->length=4;
    kmemcpy(m->data,ip,4);kstrncpy(m->path2,share,sizeof(m->path2)-1U);
    uint32_t hz=pit_get_frequency_hz();int32_t result=-5;
    if(vfs_remote_call(m,(hz?hz:100U)*15U)) {
        result=m->result;
        if(result>0)result=-5;
        if(!result && (m->length!=1U || !(m->data[0]&1U) || (m->data[0]&~3U)))result=-5;
    }
    irq=kspin_lock_irqsave(&mount_lock);
    if(mount->state!=1U || mount->generation!=token)result=-5;
    else if(!result)mount->state=2U;
    else {mount->state=0;mount->share[0]=0;}
    kspin_unlock_irqrestore(&mount_lock,irq);
    kmemset(m,0,sizeof(*m));kfree(m);return result;
}
int32_t vfs_network_unmount(uint32_t slot) {
    if(slot>=NETWORK_MOUNTS)return -22;
    uint32_t irq=kspin_lock_irqsave(&mount_lock);
    if(mounts[slot].state==1U){kspin_unlock_irqrestore(&mount_lock,irq);return -16;}
    if(!mounts[slot].state){kspin_unlock_irqrestore(&mount_lock,irq);return -2;}
    if(mounts[slot].references){kspin_unlock_irqrestore(&mount_lock,irq);return -16;}
    mounts[slot].state=0;mounts[slot].share[0]=0;
    mounts[slot].generation=++generation;kspin_unlock_irqrestore(&mount_lock,irq);return 0;
}
static bool read_entry(vfs_remote_message_t *m,vfs_dir_entry_t *out) {
    if(m->length!=sizeof(*out))return false;
    kmemcpy(out,m->data,sizeof(*out));
    bool ended=false;for(uint32_t i=0;i<sizeof(out->name);i++)if(!out->name[i]){ended=true;break;}
    return ended && (out->type==VFS_NODE_FILE || out->type==VFS_NODE_DIR);
}
bool vfs_network_stat(const char *full,vfs_dir_entry_t *out) {
    int slot=network_slot(full);if(slot<0 || !out)return false;
    vfs_remote_message_t *m=kzalloc(sizeof(*m));if(!m)return false;
    const char *relative=full[5]=='/' ? full+6 : "";
    int32_t result=network_call((uint32_t)slot,BK_VFS_REMOTE_STAT,relative,0,0,m);
    bool ok=result==0 && read_entry(m,out);
    kmemset(m,0,sizeof(*m));kfree(m);return ok;
}
bool vfs_network_list(const char *full,vfs_dir_entry_t *entries,uint32_t capacity,uint32_t *count) {
    int slot=network_slot(full);if(slot<0 || !entries || !count)return false;
    *count=0;if(!capacity)return true;
    if(capacity>8192U)capacity=8192U;
    vfs_remote_message_t *m=kzalloc(sizeof(*m));if(!m)return false;
    const char *relative=full[5]=='/' ? full+6 : "";
    bool ok=true;
    while(*count<capacity) {
        int32_t result=network_call((uint32_t)slot,BK_VFS_REMOTE_LIST,relative,*count,0,m);
        if(result){ok=false;break;}
        if(!m->length)break;
        if(!read_entry(m,&entries[*count])){ok=false;break;}
        ++*count;
    }
    if(!ok)*count=0;
    kmemset(m,0,sizeof(*m));kfree(m);return ok;
}
int vfs_network_pin(const char *full) {
    int slot=network_slot(full);if(slot<0)return -1;
    uint32_t irq=kspin_lock_irqsave(&mount_lock);
    if(mounts[slot].state!=2U || mounts[slot].references==0xffffffffU)slot=-1;
    else mounts[slot].references++;
    kspin_unlock_irqrestore(&mount_lock,irq);return slot;
}
void vfs_network_unpin(uint32_t slot) {
    if(slot>=NETWORK_MOUNTS)return;
    uint32_t irq=kspin_lock_irqsave(&mount_lock);
    if(mounts[slot].references)mounts[slot].references--;
    kspin_unlock_irqrestore(&mount_lock,irq);
}
int vfs_network_read(const char *full,uint32_t offset,void *buffer,uint32_t length) {
    int slot=network_slot(full);if(slot<0 || (!buffer && length))return -1;
    if(offset>0x7fffffffU)return -1;
    if(length>0x7fffffffU-offset)length=0x7fffffffU-offset;
    if(!length)return 0;
    vfs_remote_message_t *m=kzalloc(sizeof(*m));if(!m)return -1;
    const char *relative=full[5]=='/' ? full+6 : "";uint32_t used=0;
    while(used<length) {
        uint32_t chunk=length-used;if(chunk>4091U)chunk=4091U;
        int32_t n=network_call((uint32_t)slot,BK_VFS_REMOTE_READ,relative,offset+used,chunk,m);
        if(n<0 || (uint32_t)n>chunk || m->length!=(uint32_t)n) {
            if(!used)used=0xffffffffU;
            break;
        }
        if(n)kmemcpy((uint8_t *)buffer+used,m->data,(uint32_t)n);
        used+=(uint32_t)n;if((uint32_t)n<chunk)break;
    }
    kmemset(m,0,sizeof(*m));kfree(m);return used==0xffffffffU ? -1 : (int)used;
}
