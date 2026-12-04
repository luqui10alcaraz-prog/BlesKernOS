/* Exercise production client framing with short TCP sends and receives. */
#include <assert.h>
#include <string.h>
#include <bleskernos_lan_files_client.h>

static uint8_t sent[BK_LAN_FILES_HEADER_SIZE+BK_LAN_FILES_BODY_MAX];
static uint8_t incoming[BK_LAN_FILES_HEADER_SIZE+1];
static uint32_t sent_size,incoming_pos,send_calls,closed;
uint32_t bk_sys_uptime_ms(void) { return 0; }
void bk_sys_sleep_ms(uint32_t ms) { (void)ms; }
bool bk_proc_exit_requested(void) { return false; }
void bk_net_socket_close(int socket) { (void)socket;closed++; }
int32_t bk_net_socket_send(int socket,const void *data,uint32_t length,uint32_t timeout) {
    (void)socket;(void)timeout;send_calls++;
    if(length>777U)length=777U;
    assert(sent_size+length<=sizeof(sent));
    memcpy(sent+sent_size,data,length);sent_size+=length;return (int32_t)length;
}
int32_t bk_net_socket_receive(int socket,void *data,uint32_t length,uint32_t timeout) {
    (void)socket;(void)timeout;
    if(length>7U)length=7U;
    assert(incoming_pos+length<=sizeof(incoming));
    memcpy(data,incoming+incoming_pos,length);incoming_pos+=length;return (int32_t)length;
}
int main(void) {
    bk_lan_files_client_t client={0};
    uint8_t body[BK_LAN_FILES_BODY_MAX];
    for(uint32_t i=0;i<sizeof(body);i++)body[i]=(uint8_t)(i*37U);
    bk_lan_files_frame_t response={BK_LAN_FILES_WRITE_CHUNK|BK_LAN_FILES_RESPONSE,1,1};
    assert(bk_lan_files_header_encode(incoming,sizeof(incoming),&response));
    incoming[BK_LAN_FILES_HEADER_SIZE]=BK_LAN_FILES_STATUS_OK;
    assert(bk_lan_files_client_call(&client,BK_LAN_FILES_WRITE_CHUNK,body,sizeof(body)));
    assert(sent_size==sizeof(sent) && send_calls==6U);
    bk_lan_files_frame_t request;
    assert(bk_lan_files_header_decode(sent,BK_LAN_FILES_HEADER_SIZE,&request));
    assert(request.request_id==1 && request.operation==BK_LAN_FILES_WRITE_CHUNK && request.body_size==sizeof(body));
    assert(!memcmp(sent+BK_LAN_FILES_HEADER_SIZE,body,sizeof(body)));
    assert(client.response_size==1 && client.response[0]==BK_LAN_FILES_STATUS_OK && !closed);
    sent_size=incoming_pos=send_calls=0;
    response.operation=BK_LAN_FILES_SHARES|BK_LAN_FILES_RESPONSE;response.request_id=2;
    assert(bk_lan_files_header_encode(incoming,sizeof(incoming),&response));
    assert(bk_lan_files_client_call(&client,BK_LAN_FILES_SHARES,0,0));
    assert(sent_size==BK_LAN_FILES_HEADER_SIZE && send_calls==1U);
    assert(bk_lan_files_header_decode(sent,BK_LAN_FILES_HEADER_SIZE,&request));
    assert(request.request_id==2 && request.operation==BK_LAN_FILES_SHARES && !request.body_size);
    sent_size=incoming_pos=send_calls=0;
    /* Wrong response identifier still closes the connection. */
    response.request_id=99;
    assert(bk_lan_files_header_encode(incoming,sizeof(incoming),&response));
    assert(!bk_lan_files_client_call(&client,BK_LAN_FILES_SHARES,0,0));
    assert(closed==1 && client.socket==-1);
    return 0;
}
