/* Framing for the native LAN file service. This header provides no transport,
 * authentication or filesystem authorization. TCP is a byte stream: callers
 * must accumulate exactly the header and then exactly the advertised body. */
#ifndef BLESKERNOS_LAN_FILES_PROTOCOL_H
#define BLESKERNOS_LAN_FILES_PROTOCOL_H

#include <stdint.h>
#include <stdbool.h>

#define BK_LAN_FILES_PORT 37292U
#define BK_LAN_FILES_MAJOR 1U
#define BK_LAN_FILES_MINOR 0U
#define BK_LAN_FILES_HEADER_SIZE 16U
#define BK_LAN_FILES_BODY_MAX 4096U

/* Request numbers are reserved here; a service must reject operations it does
 * not implement. Responses echo the request number with bit 7 set. */
#define BK_LAN_FILES_HELLO 1U
#define BK_LAN_FILES_SHARES 2U
#define BK_LAN_FILES_LIST 3U
#define BK_LAN_FILES_READ 4U
#define BK_LAN_FILES_WRITE 5U
#define BK_LAN_FILES_MKDIR 6U
#define BK_LAN_FILES_RENAME 7U
#define BK_LAN_FILES_REMOVE 8U
#define BK_LAN_FILES_WRITE_CHUNK 9U
#define BK_LAN_FILES_WRITE_COMMIT 10U
#define BK_LAN_FILES_WRITE_CANCEL 11U
#define BK_LAN_FILES_HASH 12U
#define BK_LAN_FILES_RESPONSE 0x80U
#define BK_LAN_FILES_STATUS_OK 0U
#define BK_LAN_FILES_STATUS_BAD_REQUEST 1U
#define BK_LAN_FILES_STATUS_DENIED 2U
#define BK_LAN_FILES_STATUS_IO 3U
#define BK_LAN_FILES_STATUS_LIMIT 4U
#define BK_LAN_FILES_SHARE_GUEST 1U
#define BK_LAN_FILES_SHARE_WRITE 2U

typedef struct {
    uint8_t operation;
    uint32_t request_id;
    uint32_t body_size;
} bk_lan_files_frame_t;

static inline uint32_t bk_lan_files_u32(const uint8_t *p) {
    return ((uint32_t)p[0]<<24)|((uint32_t)p[1]<<16)|((uint32_t)p[2]<<8)|p[3];
}
static inline void bk_lan_files_put_u32(uint8_t *p,uint32_t v) {
    p[0]=(uint8_t)(v>>24);p[1]=(uint8_t)(v>>16);p[2]=(uint8_t)(v>>8);p[3]=(uint8_t)v;
}
static inline bool bk_lan_files_header_encode(uint8_t *out,uint32_t capacity,
                                              const bk_lan_files_frame_t *frame) {
    if(!out || !frame || capacity<BK_LAN_FILES_HEADER_SIZE ||
       !(frame->operation&0x7fU) || !frame->request_id ||
       frame->body_size>BK_LAN_FILES_BODY_MAX) return false;
    out[0]='B';out[1]='K';out[2]='F';out[3]='S';
    out[4]=BK_LAN_FILES_MAJOR;out[5]=BK_LAN_FILES_MINOR;
    out[6]=frame->operation;out[7]=0;
    bk_lan_files_put_u32(out+8,frame->request_id);
    bk_lan_files_put_u32(out+12,frame->body_size);
    return true;
}
static inline bool bk_lan_files_header_decode(const uint8_t *in,uint32_t length,
                                              bk_lan_files_frame_t *frame) {
    if(!in || !frame || length!=BK_LAN_FILES_HEADER_SIZE ||
       in[0]!='B' || in[1]!='K' || in[2]!='F' || in[3]!='S' ||
       in[4]!=BK_LAN_FILES_MAJOR || in[5]>BK_LAN_FILES_MINOR || in[7] ||
       !(in[6]&0x7fU)) return false;
    uint32_t id=bk_lan_files_u32(in+8),size=bk_lan_files_u32(in+12);
    if(!id || size>BK_LAN_FILES_BODY_MAX) return false;
    frame->operation=in[6];frame->request_id=id;frame->body_size=size;
    return true;
}

/* One bounded frame at a time. Feed arbitrary TCP fragments, process a
 * completed frame, then reset before feeding the remaining input. A failed
 * decoder stays failed until reset; never try to resynchronize on hostile
 * bytes. The caller provides storage and enforces an idle timeout. */
typedef struct {
    uint8_t header[BK_LAN_FILES_HEADER_SIZE];
    uint8_t body[BK_LAN_FILES_BODY_MAX];
    bk_lan_files_frame_t frame;
    uint32_t header_used,body_used;
    int8_t state;
} bk_lan_files_decoder_t;

static inline void bk_lan_files_decoder_reset(bk_lan_files_decoder_t *decoder) {
    if(!decoder)return;
    decoder->header_used=0;decoder->body_used=0;decoder->state=0;
    decoder->frame.operation=0;decoder->frame.request_id=0;decoder->frame.body_size=0;
}
/* Returns -1 on malformed input, 0 for incomplete, 1 for complete. consumed
 * records bytes taken, including on errors. Trailing frames are never eaten. */
static inline int bk_lan_files_decoder_feed(bk_lan_files_decoder_t *decoder,
                                            const uint8_t *bytes,uint32_t length,
                                            uint32_t *consumed) {
    uint32_t i=0;
    if(consumed)*consumed=0;
    if(!decoder || !consumed || (!bytes && length))return -1;
    if(decoder->state)return decoder->state;
    while(i<length && decoder->header_used<BK_LAN_FILES_HEADER_SIZE)
        decoder->header[decoder->header_used++]=bytes[i++];
    if(decoder->header_used==BK_LAN_FILES_HEADER_SIZE) {
        if(!decoder->frame.request_id &&
           !bk_lan_files_header_decode(decoder->header,BK_LAN_FILES_HEADER_SIZE,&decoder->frame)) {
            decoder->state=-1;*consumed=i;return -1;
        }
        while(i<length && decoder->body_used<decoder->frame.body_size)
            decoder->body[decoder->body_used++]=bytes[i++];
        if(decoder->body_used==decoder->frame.body_size)decoder->state=1;
    }
    *consumed=i;return decoder->state;
}
#endif
