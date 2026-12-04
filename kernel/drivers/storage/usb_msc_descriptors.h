#ifndef BK_USB_MSC_DESCRIPTORS_H
#define BK_USB_MSC_DESCRIPTORS_H
/* Validate the complete configuration before selecting one BOT interface.
 * Endpoints from different alternate settings must never be mixed. */
typedef struct {
    uint16_t offset, in_packet, out_packet;
    uint8_t number, alternate, subclass, bulk_in, bulk_out;
} usb_msc_interface_t;
static bool usb_msc_select_interface(const uint8_t *cfg,uint32_t size,
                                      uint16_t max_packet,usb_msc_interface_t *out) {
    if (!cfg || !out || size<9U || cfg[0]<9U || cfg[0]>size || cfg[1]!=2U ||
        (((uint32_t)cfg[3]<<8)|cfg[2])!=size || !cfg[5]) return false;
    usb_msc_interface_t current={0},selected={0};
    bool candidate=false,found=false;
    for (uint32_t pos=cfg[0];pos<size;) {
        if (size-pos<2U || cfg[pos]<2U || cfg[pos]>size-pos) return false;
        const uint8_t *d=cfg+pos;
        if (d[1]==4U) {
            if (d[0]<9U) return false;
            if (candidate && current.bulk_in && current.bulk_out && !found) {selected=current;found=true;}
            kmemset(&current,0,sizeof(current));
            candidate=d[5]==8U && usb_msc_scsi_subclass(d[6]) && d[7]==0x50U;
            current.offset=(uint16_t)pos;current.number=d[2];current.alternate=d[3];current.subclass=d[6];
        } else if (d[1]==5U) {
            if (d[0]<7U) return false;
            uint16_t packet=(uint16_t)d[4]|((uint16_t)d[5]<<8);
            if (candidate && (d[3]&3U)==2U) {
                if (!(d[2]&15U) || (d[2]&0x70U) || packet<8U || packet>max_packet ||
                    (packet&(packet-1U))) return false;
                if (d[2]&0x80U) {current.bulk_in=d[2];current.in_packet=packet;}
                else {current.bulk_out=d[2];current.out_packet=packet;}
            }
        }
        pos+=d[0];
    }
    if (!found && candidate && current.bulk_in && current.bulk_out) {selected=current;found=true;}
    if (found) *out=selected;
    return found;
}
#endif
