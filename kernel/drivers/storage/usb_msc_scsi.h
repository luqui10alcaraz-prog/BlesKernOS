#ifndef BK_USB_MSC_SCSI_H
#define BK_USB_MSC_SCSI_H

/* Shared BOT media policy for UHCI and EHCI. Hosts own endpoint recovery;
 * this layer owns SCSI readiness, native block geometry and 512-byte I/O.
 * block.c serializes complete requests, including read/modify/write pairs. */
typedef bool (*usb_msc_scsi_command_t)(void *,const uint8_t *,uint8_t,bool,void *,uint32_t);
typedef struct {
    uint32_t sectors, block_bytes, max_transfer_bytes;
    uint8_t lun, subclass, sense_key, asc, ascq;
    bool read_only, no_write_cache;
    bool assumed_write_through, write_cache_seen;
    uint8_t scratch[4096] __attribute__((aligned(16)));
} usb_msc_disk_t;

static bool usb_msc_scsi_subclass(uint8_t subclass) {
    return subclass==1U || subclass==4U || subclass==5U || subclass==6U;
}
static bool usb_msc_scsi_short_reply(uint8_t opcode) {
    return opcode==0x12U || opcode==0x03U || opcode==0x1aU || opcode==0x5aU;
}
/* Short metadata replies are valid only when the fields we consume exist.
 * In particular, zero-filled bytes beyond a short MODE SENSE reply must
 * never be mistaken for proof that a device has no volatile write cache. */
static bool usb_msc_scsi_reply_valid(uint8_t op,const void *buffer,uint32_t actual) {
    const uint8_t *p=buffer;
    if (!p) return false;
    if (op==0x12U) return actual>=5U;
    if (op==0x03U) {
        if (!actual) return false;
        uint8_t type=p[0]&0x7fU;
        return (type==0x70U || type==0x71U)?actual>=14U:
               (type==0x72U || type==0x73U)?actual>=4U:false;
    }
    if (op==0x1aU) return actual>=4U && (uint32_t)p[0]+1U<=actual;
    if (op==0x5aU) return actual>=8U && (((uint32_t)p[0]<<8)|p[1])+2U<=actual;
    return true;
}
static uint32_t usb_msc_scsi_be32(const uint8_t *p) {
    return ((uint32_t)p[0]<<24)|((uint32_t)p[1]<<16)|((uint32_t)p[2]<<8)|p[3];
}
static void usb_msc_scsi_put32(uint8_t *p,uint32_t n) {
    p[0]=n>>24;p[1]=n>>16;p[2]=n>>8;p[3]=n;
}
static bool usb_msc_scsi_sense(usb_msc_disk_t *disk,void *context,
                              usb_msc_scsi_command_t command) {
    uint8_t cmd[6]={0x03U,0,0,0,18U,0};
    uint8_t *data=disk->scratch;
    kmemset(data,0,18U);
    disk->sense_key=disk->asc=disk->ascq=0xffU;
    if (!command(context,cmd,6U,true,data,18U)) return false;
    uint8_t response=data[0]&0x7fU;
    if (response==0x70U || response==0x71U) {
        disk->sense_key=data[2]&15U;disk->asc=data[12];disk->ascq=data[13];
    } else if (response==0x72U || response==0x73U) {
        disk->sense_key=data[1]&15U;disk->asc=data[2];disk->ascq=data[3];
    } else return false;
    if (disk->sense_key==7U) disk->read_only=true;
    return true;
}
static bool usb_msc_scsi_ready(usb_msc_disk_t *disk,void *context,
                              usb_msc_scsi_command_t command) {
    uint8_t cmd[6]={0};
    bool started=false;
    for (uint32_t retry=0;retry<20U;retry++) {
        if (command(context,cmd,6U,true,NULL,0U)) return true;
        if (!usb_msc_scsi_sense(disk,context,command)) return false;
        if (disk->sense_key==2U && disk->asc==0x3aU) return false; /* empty slot */
        if (disk->sense_key!=2U && disk->sense_key!=6U) return false;
        if (!started && disk->sense_key==2U && disk->asc==4U && disk->ascq==2U) {
            uint8_t start[6]={0x1bU,0,0,0,1,0};
            (void)command(context,start,6U,false,NULL,0U);started=true;
        }
        usb_delay_ms(disk->sense_key==6U?20U:250U);
    }
    return false;
}
static bool usb_msc_scsi_probe(usb_msc_disk_t *disk,void *context,
                              usb_msc_scsi_command_t command) {
    uint8_t inquiry[6]={0x12U,0,0,0,36U,0};
    disk->sectors=disk->block_bytes=0;
    disk->max_transfer_bytes=32768U;
    disk->read_only=disk->no_write_cache=false;
    disk->assumed_write_through=disk->write_cache_seen=false;
    kmemset(disk->scratch,0,36U);
    if (command(context,inquiry,6U,true,disk->scratch,36U)) {
        uint8_t type=disk->scratch[0]&31U;
        if (type==5U) disk->read_only=true;
        else if (type!=0U && type!=0x0eU) return false;
    }
    if (!usb_msc_scsi_ready(disk,context,command)) return false;
    uint8_t cmd[16]={0x25U};
    bool capacity=false;
    for (uint32_t retry=0;retry<3U;retry++) {
        kmemset(disk->scratch,0,8U);
        if (command(context,cmd,10U,true,disk->scratch,8U)) {capacity=true;break;}
        if (!usb_msc_scsi_sense(disk,context,command) ||
            (disk->sense_key!=6U && disk->sense_key!=2U)) return false;
        usb_delay_ms(100U);
    }
    if (!capacity) return false;
    uint64_t last=usb_msc_scsi_be32(disk->scratch);
    uint32_t bytes=usb_msc_scsi_be32(disk->scratch+4);
    if (last==0xffffffffULL) {
        kmemset(cmd,0,sizeof(cmd));cmd[0]=0x9eU;cmd[1]=0x10U;cmd[13]=32U;
        kmemset(disk->scratch,0,32U);
        if (!command(context,cmd,16U,true,disk->scratch,32U)) return false;
        last=((uint64_t)usb_msc_scsi_be32(disk->scratch)<<32)|usb_msc_scsi_be32(disk->scratch+4);
        bytes=usb_msc_scsi_be32(disk->scratch+8);
    }
    if (last==~0ULL || bytes<512U || bytes>sizeof(disk->scratch) ||
        (bytes&(bytes-1U))) return false;
    uint32_t factor=bytes/512U;
    uint64_t visible=0xffffffffU/factor;
    if (last>=visible) {
        kprintf("[USB:MEDIA] lun=%u capacidad limitada al rango de sectores de 32 bits\n",disk->lun);
    } else visible=last+1U;
    disk->block_bytes=bytes;
    disk->sectors=(uint32_t)visible*factor;
    kprintf("[USB:MEDIA] lun=%u native_block=%u sectors512=%u readonly=%u\n",
            disk->lun,bytes,disk->sectors,disk->read_only);
    return disk->sectors!=0;
}
static bool usb_msc_scsi_rw(usb_msc_disk_t *disk,void *context,
                           usb_msc_scsi_command_t command,uint32_t lba,
                           uint32_t count,void *buffer,bool write) {
    if (!buffer || !count || !disk->block_bytes || lba>=disk->sectors ||
        count>disk->sectors-lba || (write && disk->read_only)) return false;
    uint32_t factor=disk->block_bytes/512U;
    uint8_t *it=buffer;
    while (count) {
        uint32_t native=lba/factor,offset=lba%factor,blocks=0,take;
        uint8_t cmd[10]={0};
        usb_msc_scsi_put32(cmd+2,native);
        if (!offset && count>=factor) {
            blocks=count/factor;
            uint32_t max_blocks=(disk->max_transfer_bytes?disk->max_transfer_bytes:32768U)/disk->block_bytes;
            if (blocks>max_blocks) blocks=max_blocks;
            cmd[0]=write?0x2aU:0x28U;
            for (;;) {
                cmd[7]=blocks>>8;cmd[8]=blocks;
                if (command(context,cmd,10U,!write,it,blocks*disk->block_bytes)) break;
                /* A failed read can be repeated over the same buffer. Some
                 * old bridges accept capacity/sector reads but reject large
                 * READ(10) payloads. Never retry a write as a smaller request:
                 * its failure may already have changed part of the medium. */
                if (write || blocks<=1U) return false;
                blocks/=2U;
                disk->max_transfer_bytes=blocks*disk->block_bytes;
                kprintf("[USB:MEDIA] lun=%u READ reducido a %u bytes\n",
                        disk->lun,disk->max_transfer_bytes);
            }
            take=blocks*factor;
        } else {
            /* No partial native-block writes: preserve the other 512-byte
             * sectors using a serialized read/modify/write. */
            take=factor-offset;if (take>count) take=count;
            cmd[0]=0x28U;cmd[8]=1U;
            if (!command(context,cmd,10U,true,disk->scratch,disk->block_bytes)) return false;
            if (write) {
                kmemcpy(disk->scratch+offset*512U,it,take*512U);
                cmd[0]=0x2aU;
                if (!command(context,cmd,10U,false,disk->scratch,disk->block_bytes)) return false;
            } else kmemcpy(it,disk->scratch+offset*512U,take*512U);
        }
        lba+=take;count-=take;it+=take*512U;
    }
    return true;
}
/* 1: WCE=0, 0: no caching page, -1: malformed/protected/WCE=1.
 * A valid missing page and an unsupported command are capability outcomes;
 * a truncated response or an I/O error must not select a compatibility mode. */
static int usb_msc_scsi_cache_page(usb_msc_disk_t *disk,bool ten) {
    uint8_t *data=disk->scratch;
    uint32_t end=ten?(((uint32_t)data[0]<<8)|data[1])+2U:(uint32_t)data[0]+1U;
    uint32_t header=ten?8U:4U;
    if (end<header || end>192U) return -1;
    if (data[ten?3:2]&0x80U) {disk->read_only=true;return -1;}
    uint32_t descriptors=ten?((uint32_t)data[6]<<8)|data[7]:data[3];
    if (descriptors>end-header) return -1;
    uint32_t offset=header+descriptors;
    while (offset<end) {
        if (end-offset<2U) return -1;
        uint32_t len=(uint32_t)data[offset+1U]+2U;
        if (len>end-offset || (data[offset]&0x40U)) return -1;
        uint8_t page=data[offset]&0x3fU;
        if (page==8U || page==6U) {
            if (len<3U) return -1;
            bool enabled=page==8U?(data[offset+2U]&4U)!=0U:(data[offset+2U]&1U)==0U;
            if (enabled) {
                disk->write_cache_seen=true;
                kprintf("[USB:CACHE] lun=%u WCE=1 anunciado; flush requerido\n",disk->lun);
                return -1;
            }
            return 1;
        }
        offset+=len;
    }
    return 0;
}
static bool usb_msc_scsi_unsupported(usb_msc_disk_t *disk,void *context,
                                    usb_msc_scsi_command_t command) {
    return usb_msc_scsi_sense(disk,context,command) && disk->sense_key==5U &&
        (disk->asc==0x20U || disk->asc==0x24U) && disk->ascq==0U;
}
static bool usb_msc_scsi_sync(usb_msc_disk_t *disk,void *context,
                             usb_msc_scsi_command_t command) {
    if (disk->no_write_cache || disk->assumed_write_through) return true;
    uint8_t sync[10]={0x35U};
    if (command(context,sync,10U,false,NULL,0U)) return true;
    if (!usb_msc_scsi_unsupported(disk,context,command)) return false;
    uint8_t cmd[10];
    bool first_ten=disk->subclass!=6U;
    uint32_t forms=(disk->subclass==6U || disk->subclass==1U)?2U:1U;
    /* Ask the caching page, then all pages, using both legal MODE SENSE
     * forms. A legacy flash drive may implement none of these commands. */
    for (uint32_t page=0;page<2U;page++) {
        for (uint32_t form=0;form<forms;form++) {
            bool ten=form?!first_ten:first_ten;
            kmemset(cmd,0,sizeof(cmd));
            cmd[0]=ten?0x5aU:0x1aU;cmd[2]=page?0x3fU:(disk->subclass==1U?6U:8U);
            if (ten) cmd[8]=192U;else cmd[4]=192U;
            kmemset(disk->scratch,0,192U);
            if (!command(context,cmd,ten?10U:6U,true,disk->scratch,192U)) {
                if (!usb_msc_scsi_unsupported(disk,context,command)) return false;
                kprintf("[USB:CACHE] lun=%u MODE%u page=%x no soportado sense=%x/%x/%x\n",
                        disk->lun,ten?10U:6U,cmd[2],disk->sense_key,disk->asc,disk->ascq);
                continue;
            }
            int cache=usb_msc_scsi_cache_page(disk,ten);
            if (cache<0) return false;
            if (cache>0) {
                disk->no_write_cache=true;
                kprintf("[USB:MEDIA] lun=%u cache WCE=0; flush no requerido\n",disk->lun);
                return true;
            }
        }
    }
    if (disk->read_only || disk->write_cache_seen) return false;
    /* Compatibility default for devices that expose no cache control:
     * consider each successful WRITE CSW complete (write-through), as the
     * SCSI disk policy does when no caching page is available. This is an
     * assumption, not proof of power-loss durability; log it distinctly.
     * Never reach it after an I/O error, bad reply, WP, or advertised WCE=1. */
    disk->assumed_write_through=true;
    kprintf("[USB:MEDIA] lun=%u cache no anunciada; asumiendo write-through (compatibilidad)\n",disk->lun);
    return true;
}
#endif
