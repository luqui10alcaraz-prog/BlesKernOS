#include "lanmount_backend.h"
#include <bleskernos_lan_shares.h>

static int status_error(uint8_t status) {
    if(status==BK_LAN_FILES_STATUS_DENIED)return -13;
    if(status==BK_LAN_FILES_STATUS_BAD_REQUEST)return -22;
    if(status==BK_LAN_FILES_STATUS_LIMIT)return -7;
    return -5;
}
static void return_entry(vfs_remote_message_t *m,const bk_lan_files_entry_t *entry) {
    bk_file_entry_t out={0};bk_string_copy_n(out.name,entry->name,sizeof(out.name));
    out.size=entry->size;out.type=(bk_file_node_type_t)entry->type;out.attributes=entry->attributes;
    for(uint32_t i=0;i<sizeof(out);i++)m->data[i]=((const uint8_t *)&out)[i];
    m->length=sizeof(out);m->result=0;
}
void lanmount_execute(vfs_remote_message_t *m,bk_lan_files_client_t *client) {
    if(!m || !client)return;
    uint8_t ip[4],status=BK_LAN_FILES_STATUS_IO,request[BK_LAN_FILES_BODY_MAX];
    uint32_t input_length=m->length,amount=m->flags,offset=m->offset;
    if(input_length<4U || input_length>VFS_REMOTE_DATA_MAX) {m->result=-22;m->length=0;return;}
    for(uint32_t i=0;i<4;i++)ip[i]=m->data[i];
    m->result=-22;
    if(!ip[0] || ip[0]>=224U || !bk_lan_files_client_path(request,sizeof(request),m->path2,m->path)) {
        m->length=0;return;
    }
    if(m->operation!=BK_VFS_REMOTE_RENAME && input_length!=4U){m->length=0;return;}
    if(!bk_lan_files_client_open(client,ip)){m->result=-5;m->length=0;return;}
    if(m->operation==BK_VFS_REMOTE_PROBE) {
        bk_lan_files_share_name_t shares[BK_LAN_SHARES_MAX];uint32_t count=0;
        if(bk_lan_files_client_shares(client,shares,BK_LAN_SHARES_MAX,&count,&status)) {
            m->result=-2;
            for(uint32_t i=0;i<count;i++)if(bk_lan_share_name_equal(shares[i].name,m->path2)) {
                m->data[0]=shares[i].flags;m->length=1U;m->result=0;break;
            }
        } else m->result=status_error(status);
    } else if(m->operation==BK_VFS_REMOTE_LIST) {
        bk_lan_files_entry_t entry;uint32_t count=0,next=0;
        if(bk_lan_files_client_list(client,m->path2,m->path,offset,&entry,1,&count,&next,&status)) {
            m->result=0;m->length=0;
            if(count)return_entry(m,&entry);
        } else m->result=status_error(status);
    } else if(m->operation==BK_VFS_REMOTE_STAT) {
        if(!m->path[0]) {
            bk_lan_files_share_name_t shares[BK_LAN_SHARES_MAX];uint32_t count=0;
            if(bk_lan_files_client_shares(client,shares,BK_LAN_SHARES_MAX,&count,&status)) {
                m->result=-2;
                for(uint32_t i=0;i<count;i++)if(bk_lan_share_name_equal(shares[i].name,m->path2)) {
                    bk_lan_files_entry_t entry={0};entry.name[0]='/';entry.type=BK_FILE_NODE_DIRECTORY;
                    entry.attributes=0x10U;return_entry(m,&entry);break;
                }
            } else m->result=status_error(status);
        } else {
            char parent[BK_LAN_FILES_PATH_MAX+1U];uint32_t length=0,base=0,index=0;
            uint32_t started=bk_sys_uptime_ms();
            while(m->path[length] && length<BK_LAN_FILES_PATH_MAX) {
                parent[length]=m->path[length];if(parent[length]=='/')base=length+1U;length++;
            }
            parent[base ? base-1U : 0U]=0;
            m->result=-2;
            while(index<8192U) {
                if(bk_proc_exit_requested() || (uint32_t)(bk_sys_uptime_ms()-started)>=10000U) {
                    m->result=-5;break;
                }
                bk_lan_files_entry_t entries[8];uint32_t count=0,next=0;
                if(!bk_lan_files_client_list(client,m->path2,parent,index,entries,8,&count,&next,&status)) {
                    m->result=status_error(status);break;
                }
                for(uint32_t i=0;i<count;i++)if(bk_lan_share_name_equal(entries[i].name,m->path+base)) {
                    return_entry(m,&entries[i]);break;
                }
                if(m->result==0 || !count)break;
                if(next<=index){m->result=-5;break;}index=next;
            }
            if(index>=8192U && m->result==-2)m->result=-7;
        }
    } else if(m->operation==BK_VFS_REMOTE_READ) {
        uint32_t total=0;
        if(amount && amount<=BK_LAN_FILES_BODY_MAX-5U) {
            int32_t n=bk_lan_files_client_read(client,m->path2,m->path,offset,m->data,amount,&total,&status);
            if(n>=0){m->result=n;m->length=(uint32_t)n;}
            else m->result=status_error(status);
        }
    } else if(m->operation==BK_VFS_REMOTE_MKDIR || m->operation==BK_VFS_REMOTE_REMOVE ||
              m->operation==BK_VFS_REMOTE_RENAME) {
        uint32_t used=bk_lan_files_client_path(request,sizeof(request),m->path2,m->path);
        bool valid=used && m->path[0];uint8_t op=m->operation==BK_VFS_REMOTE_MKDIR ? BK_LAN_FILES_MKDIR :
            m->operation==BK_VFS_REMOTE_REMOVE ? BK_LAN_FILES_REMOVE : BK_LAN_FILES_RENAME;
        if(valid && op==BK_LAN_FILES_RENAME) {
            uint32_t n=input_length-4U;bool ended=false;
            if(!n || n>BK_LAN_FILES_PATH_MAX+1U)valid=false;
            else {
                for(uint32_t i=0;i<n;i++)if(!m->data[4U+i]){ended=i+1U==n;break;}
                if(!ended || !m->data[4])valid=false;
                else {
                    uint32_t extra=bk_lan_files_client_path(request+used,sizeof(request)-used,m->path2,(const char *)m->data+4);
                    if(!extra)valid=false;else used+=extra;
                }
            }
        }
        if(valid) {
            if(bk_lan_files_client_call(client,op,request,used) && client->response_size==1U) {
                status=client->response[0];m->result=status==BK_LAN_FILES_STATUS_OK ? 0 : status_error(status);
            } else m->result=-5;
        }
    }
    if(m->result<0)m->length=0;
    else if(m->operation==BK_VFS_REMOTE_MKDIR || m->operation==BK_VFS_REMOTE_REMOVE ||
            m->operation==BK_VFS_REMOTE_RENAME)m->length=0;
    bk_lan_files_client_close(client);
}
