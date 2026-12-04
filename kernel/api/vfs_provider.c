#include "../include/vfs_remote.h"
#include "../include/admin.h"
#include "../include/task.h"
#include "../include/memory.h"
#include "../include/usercopy.h"
#include "../include/pit.h"
#include "../include/vfs_network.h"

/* A published import token is not authority: every call checks the process
 * adopted by the service manager for the fixed provider path. */
static bool provider_authorized(void) {
    if(admin_is_vfs_provider(task_current_process_id()))return true;
    vfs_remote_unregister();return false;
}
bool bk_vfs_provider_register(void) {
    return provider_authorized() && vfs_remote_register();
}
void bk_vfs_provider_unregister(void) { vfs_remote_unregister(); }
bool bk_vfs_provider_take(vfs_remote_message_t *out) {
    if(!out || !provider_authorized())return false;
    vfs_remote_message_t *copy=kmalloc(sizeof(*copy));if(!copy)return false;
    bool taken=vfs_remote_take(copy),ok=false;
    if(taken) {
        ok=copy_to_user(out,copy,sizeof(*copy));
        if(!ok)(void)vfs_remote_requeue(copy->cookie);
    }
    kmemset(copy,0,sizeof(*copy));kfree(copy);return ok;
}
bool bk_vfs_provider_reply(const vfs_remote_message_t *reply) {
    if(!reply || !provider_authorized())return false;
    vfs_remote_message_t *copy=kmalloc(sizeof(*copy));if(!copy)return false;
    bool ok=copy_from_user(copy,reply,sizeof(*copy)) && vfs_remote_reply(copy);
    kmemset(copy,0,sizeof(*copy));kfree(copy);return ok;
}
void bk_vfs_provider_wait(uint32_t ticks) {
    if(!provider_authorized())return;
    uint32_t hz=pit_get_frequency_hz(),maximum=(hz?hz:100U)*10U;
    if(!ticks || ticks>maximum)ticks=maximum;
    vfs_remote_wait(ticks);
}

int32_t bk_network_share_probe(const uint8_t ip[4],const char *share,uint32_t *flags) {
    if(!ip || !share || !flags)return -22;
    vfs_remote_message_t *m=kzalloc(sizeof(*m));if(!m)return -12;
    int32_t result=-22;
    if(copy_from_user(m->data,ip,4U) &&
       copy_string_from_user(m->path2,32U,share) && m->path2[0]) {
        m->operation=BK_VFS_REMOTE_PROBE;m->length=4U;
        uint32_t hz=pit_get_frequency_hz();
        if(!vfs_remote_call(m,(hz?hz:100U)*15U))result=-5;
        else if(m->result<0)result=m->result;
        else if(m->result || m->length!=1U || !(m->data[0]&1U) || (m->data[0]&~3U))result=-5;
        else {
            uint32_t value=m->data[0];
            result=copy_to_user(flags,&value,sizeof(value)) ? 0 : -22;
        }
    }
    kmemset(m,0,sizeof(*m));kfree(m);return result;
}

int32_t bk_network_mount(uint32_t slot,const uint8_t ip[4],const char *share) {
    uint8_t address[4];char name[32];
    if(!ip || !share || !copy_from_user(address,ip,sizeof(address)) ||
       !copy_string_from_user(name,sizeof(name),share))return -22;
    return vfs_network_mount(slot,address,name);
}
int32_t bk_network_unmount(uint32_t slot) { return vfs_network_unmount(slot); }
