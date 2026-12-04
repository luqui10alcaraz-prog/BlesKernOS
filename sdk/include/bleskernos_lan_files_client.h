/* Synchronous BKFS client. Run calls in a worker, not the Vision event loop.
 * Guest reads and writes depend on server-side permissions. This interface does
 * not provide authenticated transport. The caller owns the client and socket. */
#ifndef BLESKERNOS_LAN_FILES_CLIENT_H
#define BLESKERNOS_LAN_FILES_CLIENT_H
#include "bleskernos_api.h"
#include "bleskernos_lan_files_ops.h"

typedef struct {
    int socket;
    uint32_t request_id,response_size;
    const volatile bool *cancel;
    /* Space for a complete outgoing frame; replies still start at byte 0. */
    uint8_t response[BK_LAN_FILES_HEADER_SIZE+BK_LAN_FILES_BODY_MAX];
} bk_lan_files_client_t;

static inline bool bk_lan_files_client_io(int socket,uint8_t *data,uint32_t size,bool send,uint32_t timeout,
                                           const volatile bool *cancel) {
    uint32_t used=0,start=bk_sys_uptime_ms();
    while(used<size && (uint32_t)(bk_sys_uptime_ms()-start)<timeout && !bk_proc_exit_requested() &&
          (!cancel || !*cancel)) {
        int32_t n=send ? bk_net_socket_send(socket,data+used,size-used,1000) :
                         bk_net_socket_receive(socket,data+used,size-used,1000);
        if(n<0 || (uint32_t)n>size-used)return false;
        if(!n){bk_sys_sleep_ms(10);continue;}
        used+=(uint32_t)n;
    }
    return used==size;
}
static inline bool bk_lan_files_client_open(bk_lan_files_client_t *client,const uint8_t ip[4]) {
    if(!client || !ip)return false;
    client->socket=-1;client->request_id=0;client->response_size=0;client->cancel=0;
    int socket=bk_net_socket_open(BK_NET_SOCKET_TCP);
    if(socket<0)return false;
    if(!bk_net_socket_connect(socket,ip,BK_LAN_FILES_PORT,5000)) {
        bk_net_socket_close(socket);return false;
    }
    client->socket=socket;return true;
}
static inline void bk_lan_files_client_close(bk_lan_files_client_t *client) {
    if(client && client->socket>=0){bk_net_socket_close(client->socket);client->socket=-1;}
}
/* input must not alias client->response. A transport/protocol error closes
 * the connection; an operation error is returned as the response status. */
static inline bool bk_lan_files_client_call_timeout(bk_lan_files_client_t *client,uint8_t operation,
                                             const uint8_t *input,uint32_t size,uint32_t timeout) {
    if(!client || client->socket<0 || (!input && size) || size>BK_LAN_FILES_BODY_MAX ||
       !operation || (operation&BK_LAN_FILES_RESPONSE))return false;
    uint8_t header[BK_LAN_FILES_HEADER_SIZE];
    if(++client->request_id==0)client->request_id=1;
    bk_lan_files_frame_t frame={operation,client->request_id,size};
    client->response_size=0;
    bool ok=bk_lan_files_header_encode(client->response,BK_LAN_FILES_HEADER_SIZE,&frame);
    if(ok)for(uint32_t i=0;i<size;i++)client->response[BK_LAN_FILES_HEADER_SIZE+i]=input[i];
    ok=ok && bk_lan_files_client_io(client->socket,client->response,BK_LAN_FILES_HEADER_SIZE+size,true,timeout,client->cancel) &&
        bk_lan_files_client_io(client->socket,header,sizeof(header),false,timeout,client->cancel) &&
        bk_lan_files_header_decode(header,sizeof(header),&frame) &&
        frame.request_id==client->request_id && frame.operation==(operation|BK_LAN_FILES_RESPONSE) &&
        frame.body_size && bk_lan_files_client_io(client->socket,client->response,frame.body_size,false,timeout,client->cancel);
    if(!ok){bk_lan_files_client_close(client);return false;}
    client->response_size=frame.body_size;return true;
}
static inline bool bk_lan_files_client_call(bk_lan_files_client_t *client,uint8_t operation,
                                             const uint8_t *input,uint32_t size) {
    return bk_lan_files_client_call_timeout(client,operation,input,size,5000U);
}
static inline uint32_t bk_lan_files_client_path(uint8_t *out,uint32_t capacity,
                                               const char *share,const char *path) {
    if(!out || !share || !path)return 0;
    uint32_t a=bk_lan_string_length(share,BK_LAN_FILES_SHARE_NAME_MAX+1U);
    uint32_t b=bk_lan_string_length(path,BK_LAN_FILES_PATH_MAX+1U);
    if(!a || a>BK_LAN_FILES_SHARE_NAME_MAX || b>BK_LAN_FILES_PATH_MAX || capacity<3U+a+b)return 0;
    out[0]=(uint8_t)a;out[1]=(uint8_t)(b>>8);out[2]=(uint8_t)b;
    for(uint32_t i=0;i<a;i++)out[3+i]=(uint8_t)share[i];
    for(uint32_t i=0;i<b;i++)out[3+a+i]=(uint8_t)path[i];
    bk_lan_files_path_t checked;uint32_t consumed;
    return bk_lan_files_parse_path(out,3U+a+b,&checked,&consumed) ? consumed : 0;
}
typedef struct { char name[256];uint32_t size;uint8_t type,attributes; } bk_lan_files_entry_t;
typedef struct { char name[BK_LAN_FILES_SHARE_NAME_MAX+1U];uint8_t flags; } bk_lan_files_share_name_t;

static inline bool bk_lan_files_client_shares(bk_lan_files_client_t *client,
        bk_lan_files_share_name_t *names,uint32_t capacity,uint32_t *count,uint8_t *status) {
    if(!client || !names || !count || !status)return false;
    *count=0;*status=BK_LAN_FILES_STATUS_IO;
    if(!bk_lan_files_client_call(client,BK_LAN_FILES_SHARES,0,0))return false;
    *status=client->response[0];
    if(*status!=BK_LAN_FILES_STATUS_OK || client->response_size<2U)return false;
    uint32_t items=client->response[1],pos=2;
    if(items>capacity)return false;
    for(uint32_t i=0;i<items;i++) {
        if(pos>=client->response_size)goto malformed_shares;
        uint32_t len=client->response[pos++];
        if(!len || len>BK_LAN_FILES_SHARE_NAME_MAX || len>client->response_size-pos ||
           !bk_lan_string_valid((const char *)client->response+pos,len,true))goto malformed_shares;
        for(uint32_t j=0;j<len;j++) {
            uint8_t c=client->response[pos+j];
            if(c=='/' || c=='\\' || c==':')goto malformed_shares;
            names[i].name[j]=(char)c;
        }
        names[i].name[len]=0;pos+=len;
        if(pos>=client->response_size || (client->response[pos]&~(BK_LAN_FILES_SHARE_GUEST|BK_LAN_FILES_SHARE_WRITE)) ||
           !(client->response[pos]&BK_LAN_FILES_SHARE_GUEST))goto malformed_shares;
        names[i].flags=client->response[pos++];
    }
    if(pos!=client->response_size)goto malformed_shares;
    *count=items;return true;
malformed_shares:
    bk_lan_files_client_close(client);return false;
}

/* Returns one page. The next request should use *next; an empty page marks
 * end of directory. Concurrent directory edits can change page boundaries. */
static inline bool bk_lan_files_client_list(bk_lan_files_client_t *client,
        const char *share,const char *path,uint32_t start,bk_lan_files_entry_t *entries,
        uint32_t capacity,uint32_t *count,uint32_t *next,uint8_t *status) {
    uint8_t request[3U+BK_LAN_FILES_SHARE_NAME_MAX+BK_LAN_FILES_PATH_MAX+4U];
    if(!client || !entries || !capacity || !count || !next || !status)return false;
    *count=0;*next=start;*status=BK_LAN_FILES_STATUS_IO;
    uint32_t n=bk_lan_files_client_path(request,sizeof(request),share,path);
    if(!n)return false;
    bk_lan_files_put_u32(request+n,start);n+=4;
    if(!bk_lan_files_client_call(client,BK_LAN_FILES_LIST,request,n))return false;
    *status=client->response[0];
    if(*status!=BK_LAN_FILES_STATUS_OK || client->response_size<6U)return false;
    uint32_t server_next=bk_lan_files_u32(client->response+1),items=client->response[5],pos=6;
    if(items>0xffffffffU-start || server_next!=start+items)goto malformed;
    for(uint32_t i=0;i<items;i++) {
        if(pos>=client->response_size)goto malformed;
        uint32_t len=client->response[pos++];
        if(!len || len>client->response_size-pos || client->response_size-pos-len<6U ||
           !bk_lan_string_valid((const char *)client->response+pos,len,true))goto malformed;
        for(uint32_t j=0;j<len;j++)if(client->response[pos+j]=='/' || client->response[pos+j]=='\\')goto malformed;
        uint8_t type=client->response[pos+len],attr=client->response[pos+len+1];
        if(type!=BK_FILE_NODE_FILE && type!=BK_FILE_NODE_DIRECTORY)goto malformed;
        if(i<capacity) {
            for(uint32_t j=0;j<len;j++)entries[i].name[j]=(char)client->response[pos+j];
            entries[i].name[len]=0;entries[i].type=type;entries[i].attributes=attr;
            entries[i].size=bk_lan_files_u32(client->response+pos+len+2);
            (*count)++;
        }
        pos+=len+6U;
    }
    if(pos!=client->response_size)goto malformed;
    *next=start+*count;return true;
malformed:
    *count=0;bk_lan_files_client_close(client);return false;
}
/* Returns bytes read, or -1. status receives the server status when a
 * response was received; total_size is valid only on success. */
static inline int32_t bk_lan_files_client_read(bk_lan_files_client_t *client,
        const char *share,const char *path,uint32_t offset,uint8_t *out,uint32_t capacity,
        uint32_t *total_size,uint8_t *status) {
    uint8_t request[3U+BK_LAN_FILES_SHARE_NAME_MAX+BK_LAN_FILES_PATH_MAX+6U];
    if(!client || !out || !total_size || !status || !capacity ||
       capacity>BK_LAN_FILES_BODY_MAX-5U || offset>0x7fffffffU)return -1;
    *status=BK_LAN_FILES_STATUS_IO;
    uint32_t n=bk_lan_files_client_path(request,sizeof(request),share,path);
    if(!n || !path[0])return -1;
    bk_lan_files_put_u32(request+n,offset);n+=4;
    request[n++]=(uint8_t)(capacity>>8);request[n++]=(uint8_t)capacity;
    if(!bk_lan_files_client_call(client,BK_LAN_FILES_READ,request,n))return -1;
    *status=client->response[0];
    if(*status!=BK_LAN_FILES_STATUS_OK || client->response_size<5U)return -1;
    uint32_t total=bk_lan_files_u32(client->response+1),length=client->response_size-5U;
    if(length>capacity || (offset>total ? length!=0U : length>total-offset)) {
        bk_lan_files_client_close(client);return -1;
    }
    for(uint32_t i=0;i<length;i++)out[i]=client->response[5+i];
    *total_size=total;return (int32_t)length;
}
static inline bool bk_lan_files_client_hash(bk_lan_files_client_t *client,
        const char *share,const char *path,uint32_t *total_size,uint8_t sha256[32],uint8_t *status) {
    uint8_t request[3U+BK_LAN_FILES_SHARE_NAME_MAX+BK_LAN_FILES_PATH_MAX];
    if(!client || !path || !path[0] || !total_size || !sha256 || !status)return false;
    *status=BK_LAN_FILES_STATUS_IO;
    uint32_t n=bk_lan_files_client_path(request,sizeof(request),share,path);
    if(!n || !bk_lan_files_client_call_timeout(client,BK_LAN_FILES_HASH,request,n,120000U))return false;
    *status=client->response[0];
    if(*status!=BK_LAN_FILES_STATUS_OK)return false;
    if(client->response_size!=37U){bk_lan_files_client_close(client);return false;}
    *total_size=bk_lan_files_u32(client->response+1);
    for(uint32_t i=0;i<32;i++)sha256[i]=client->response[5+i];
    return true;
}
/* SHA-256 must be calculated over the entire source by the caller. Uploads
 * are sequential and remain temporary until commit; disconnect cancels. */
static inline bool bk_lan_files_client_upload_begin(bk_lan_files_client_t *client,
        const char *share,const char *path,uint32_t length,const uint8_t sha256[32],uint8_t *status) {
    uint8_t request[3U+BK_LAN_FILES_SHARE_NAME_MAX+BK_LAN_FILES_PATH_MAX+36U];
    if(!client || !path || !path[0] || !sha256 || !status || length>0x7fffffffU)return false;
    *status=BK_LAN_FILES_STATUS_IO;
    uint32_t n=bk_lan_files_client_path(request,sizeof(request),share,path);
    if(!n)return false;
    bk_lan_files_put_u32(request+n,length);n+=4;
    for(uint32_t i=0;i<32;i++)request[n++]=sha256[i];
    if(!bk_lan_files_client_call(client,BK_LAN_FILES_WRITE,request,n))return false;
    if(client->response_size!=1U){bk_lan_files_client_close(client);return false;}
    *status=client->response[0];return *status==BK_LAN_FILES_STATUS_OK;
}
static inline bool bk_lan_files_client_upload_chunk(bk_lan_files_client_t *client,
        uint32_t offset,const uint8_t *data,uint32_t length,uint8_t *status) {
    uint8_t request[BK_LAN_FILES_BODY_MAX];
    if(!client || !data || !status || !length || length>sizeof(request)-4U)return false;
    *status=BK_LAN_FILES_STATUS_IO;bk_lan_files_put_u32(request,offset);
    for(uint32_t i=0;i<length;i++)request[4+i]=data[i];
    if(!bk_lan_files_client_call(client,BK_LAN_FILES_WRITE_CHUNK,request,length+4U))return false;
    if(client->response_size!=1U){bk_lan_files_client_close(client);return false;}
    *status=client->response[0];return *status==BK_LAN_FILES_STATUS_OK;
}
static inline bool bk_lan_files_client_upload_finish(bk_lan_files_client_t *client,bool commit,uint8_t *status) {
    if(!client || !status)return false;
    *status=BK_LAN_FILES_STATUS_IO;
    if(!bk_lan_files_client_call(client,commit ? BK_LAN_FILES_WRITE_COMMIT : BK_LAN_FILES_WRITE_CANCEL,0,0))return false;
    if(client->response_size!=1U){bk_lan_files_client_close(client);return false;}
    *status=client->response[0];return *status==BK_LAN_FILES_STATUS_OK;
}
#endif
