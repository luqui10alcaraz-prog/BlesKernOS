#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "sdk/include/bleskernos_lan_files_protocol.h"

int main(void) {
    uint8_t header[BK_LAN_FILES_HEADER_SIZE],copy[BK_LAN_FILES_HEADER_SIZE];
    bk_lan_files_frame_t src={BK_LAN_FILES_READ,0x12345678,4096},dst={0};
    assert(bk_lan_files_header_encode(header,sizeof(header),&src));
    assert(bk_lan_files_header_decode(header,sizeof(header),&dst));
    assert(dst.operation==src.operation && dst.request_id==src.request_id && dst.body_size==src.body_size);
    for(uint32_t n=0;n<sizeof(header);n++) assert(!bk_lan_files_header_decode(header,n,&dst));
    memcpy(copy,header,sizeof(copy));copy[4]++;assert(!bk_lan_files_header_decode(copy,sizeof(copy),&dst));
    memcpy(copy,header,sizeof(copy));copy[5]++;assert(!bk_lan_files_header_decode(copy,sizeof(copy),&dst));
    memcpy(copy,header,sizeof(copy));copy[7]=1;assert(!bk_lan_files_header_decode(copy,sizeof(copy),&dst));
    memcpy(copy,header,sizeof(copy));memset(copy+8,0,4);assert(!bk_lan_files_header_decode(copy,sizeof(copy),&dst));
    memcpy(copy,header,sizeof(copy));bk_lan_files_put_u32(copy+12,4097);assert(!bk_lan_files_header_decode(copy,sizeof(copy),&dst));
    src.body_size=4097;assert(!bk_lan_files_header_encode(header,sizeof(header),&src));
    src.body_size=0;src.operation=BK_LAN_FILES_RESPONSE;assert(!bk_lan_files_header_encode(header,sizeof(header),&src));
    src.operation=BK_LAN_FILES_RESPONSE|BK_LAN_FILES_HELLO;assert(bk_lan_files_header_encode(header,sizeof(header),&src));
    assert(bk_lan_files_header_decode(header,sizeof(header),&dst));
    bk_lan_files_decoder_t decoder;
    uint32_t consumed;
    bk_lan_files_decoder_reset(&decoder);
    for(uint32_t i=0;i<sizeof(header);i++) {
        assert(bk_lan_files_decoder_feed(&decoder,header+i,1,&consumed)==(i==15 ? 1 : 0));
        assert(consumed==1);
    }
    assert(bk_lan_files_decoder_feed(&decoder,header,sizeof(header),&consumed)==1 && consumed==0);
    src.body_size=3;assert(bk_lan_files_header_encode(header,sizeof(header),&src));
    uint8_t stream[BK_LAN_FILES_HEADER_SIZE+4];
    memcpy(stream,header,sizeof(header));memcpy(stream+sizeof(header),"abcX",4);
    bk_lan_files_decoder_reset(&decoder);
    assert(bk_lan_files_decoder_feed(&decoder,stream,sizeof(stream),&consumed)==1);
    assert(consumed==sizeof(header)+3 && !memcmp(decoder.body,"abc",3));
    bk_lan_files_decoder_reset(&decoder);stream[0]=0;
    assert(bk_lan_files_decoder_feed(&decoder,stream,sizeof(stream),&consumed)==-1);
    assert(consumed==sizeof(header));
    assert(bk_lan_files_decoder_feed(&decoder,header,sizeof(header),&consumed)==-1 && consumed==0);
    puts("LAN file framing: PASS");
    return 0;
}
