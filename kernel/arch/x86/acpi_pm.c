/* Original BlesKernOS integration of the ACPI PM timer. The FADT layout is
 * defined by ACPI; verified reads and PIT rate checks follow the approach in
 * Linux drivers/clocksource/acpi_pm.c (see docs/platform/c600-performance.md).
 * No Linux code is copied. PIIX4 counters can return torn values while ticking. */
#include "../../include/acpi_pm.h"
#include "../../include/memory.h"
#include "../../include/pit.h"
#include "../../include/vga.h"
#include "../../include/pic.h"
static uint16_t g_pm_port;
static uint32_t g_pm_mask = 0xFFFFFFU;
static bool g_pm_checked;
static uint32_t pm_u32(const uint8_t *p) {
    return p[0] | ((uint32_t)p[1]<<8) | ((uint32_t)p[2]<<16) | ((uint32_t)p[3]<<24);
}
static bool pm_checksum(const uint8_t *p, uint32_t size) {
    uint8_t sum=0;
    for(uint32_t i=0;i<size;i++)sum+=p[i];
    return sum==0;
}
static const uint8_t *pm_table(uint32_t address) {
    if(!mm_firmware_range_valid(address,36U))return NULL;
    const uint8_t *p=(const uint8_t *)(uintptr_t)address;
    uint32_t len=pm_u32(p+4);
    if(len<36U || len>65536U || !mm_firmware_range_valid(address,len) || !pm_checksum(p,len))return NULL;
    return p;
}
static const uint8_t *pm_rsdp(uint32_t begin,uint32_t end) {
    for(uint32_t a=(begin+15U)&~15U;a+20U<=end;a+=16U) {
        const uint8_t *p=(const uint8_t *)(uintptr_t)a;
        if(pm_u32(p)==0x20445352U && pm_u32(p+4)==0x20525450U && pm_checksum(p,20U))return p;
    }
    return NULL;
}
static const uint8_t *pm_find_fadt(void) {
    const uint8_t *rsdp=NULL;
    uint32_t ebda=(uint32_t)mm_boot_ebda_segment()<<4;
    if(ebda>=0x80000U && ebda<0xA0000U)rsdp=pm_rsdp(ebda,ebda+1024U);
    if(!rsdp)rsdp=pm_rsdp(0xE0000U,0x100000U);
    if(!rsdp)return NULL;
    const uint8_t *rsdt=pm_table(pm_u32(rsdp+16U));
    if(!rsdt || pm_u32(rsdt)!=0x54445352U)return NULL;
    for(uint32_t i=36U;i+4U<=pm_u32(rsdt+4U);i+=4U) {
        const uint8_t *table=pm_table(pm_u32(rsdt+i));
        if(table && pm_u32(table)==0x50434146U)return table;
    }
    return NULL;
}
static bool pm_fadt(const uint8_t *p) {
    uint32_t len=pm_u32(p+4),port;
    if(len<116U || pm_u32(p)!=0x50434146U)return false;
    port=pm_u32(p+76U);
    /* Extended GAS takes precedence when present, but only System I/O is supported. */
    if(len>=220U && (pm_u32(p+212U) || pm_u32(p+216U))) {
        if(p[208U]!=1U || (p[209U]!=24U && p[209U]!=32U) || p[210U]!=0U || pm_u32(p+216U))return false;
        port=pm_u32(p+212U);
    } else if(p[91U]!=4U)return false;
    if(!port || port>65532U)return false;
    g_pm_port=(uint16_t)port;
    g_pm_mask=(pm_u32(p+112U)&(1U<<8))?0xFFFFFFFFU:0xFFFFFFU;
    return true;
}
bool acpi_pm_read(uint32_t *counter) {
    if(!g_pm_port || !counter)return false;
    /* Three successive samples allow a wrap but reject an inconsistent middle
     * sample. Bounded retries avoid hanging on a broken or absent device. */
    for(uint32_t i=0;i<8U;i++) {
        uint32_t a=inl(g_pm_port)&g_pm_mask,b=inl(g_pm_port)&g_pm_mask,c=inl(g_pm_port)&g_pm_mask;
        if(((b-a)&g_pm_mask)<=((c-a)&g_pm_mask) && ((c-a)&g_pm_mask)<ACPI_PM_HZ/10U) {
            *counter=b;return true;
        }
    }
    return false;
}
uint32_t acpi_pm_mask(void) {
    return g_pm_mask;
}
bool acpi_pm_init(void) {
    if(g_pm_checked)return g_pm_port!=0;
    uint32_t hz=pit_get_frequency_hz(),begin=pit_get_ticks();
    if(!hz)return false;
    /* Do not initialize in early boot with a stopped PIT/interrupts disabled. */
    uint32_t flags;__asm__ volatile("pushfl; popl %0":"=r"(flags));
    if(!(flags&0x200U))return false;
    g_pm_checked=true;
    const uint8_t *fadt=pm_find_fadt();
    if(!fadt || !pm_fadt(fadt))return false;
    uint32_t a,b;
    if(!acpi_pm_read(&a)) {g_pm_port=0;return false;}
    begin=pit_get_ticks();
    uint32_t ticks=hz/10U;if(ticks<3U)ticks=3U;
    for(uint32_t spins=0;pit_get_ticks()-begin<ticks;spins++) {
        if(spins>=20000000U){g_pm_port=0;return false;}
        __asm__ volatile("pause");
    }
    uint32_t elapsed=pit_get_ticks()-begin;
    if(!acpi_pm_read(&b)){g_pm_port=0;return false;}
    uint32_t delta=(b-a)&g_pm_mask;
    uint32_t expected=(uint32_t)((uint64_t)elapsed*ACPI_PM_HZ/hz);
    if(!delta || delta<expected*9U/10U || delta>expected*11U/10U) {
        g_pm_port=0;return false;
    }
    kprintf("[CLOCK] ACPI PM verificado port=%x mask=%x\n",(uint32_t)g_pm_port,g_pm_mask);
    return true;
}

/* Minimal, bounded AML namespace reader, not an AML interpreter. Only static
 * Name (_S5, Package (...)) is accepted. Package lengths delimit objects so a
 * byte pattern in a method, string, field or buffer cannot become a sleep
 * value. Unsupported executable AML fails closed instead of guessing a port
 * or evaluating firmware methods. See docs/platform/c600-poweroff.md. */
typedef struct {
    uint16_t control_a,control_b,smi;
    uint8_t enable,type_a,type_b;
} pm_s5_t;

static bool pm_aml_package(const uint8_t **cursor,const uint8_t *end,
                           const uint8_t **body,const uint8_t **finish) {
    const uint8_t *p=*cursor,*start=p;
    if(p==end)return false;
    uint8_t lead=*p++,extra=lead>>6;
    uint32_t length=extra?(lead&15U):(lead&63U);
    if(extra && (lead&0x30U))return false;
    if((uint32_t)(end-p)<extra)return false;
    for(uint32_t i=0;i<extra;i++)length|=(uint32_t)*p++<<(4U+i*8U);
    if(length<(uint32_t)(p-start) || length>(uint32_t)(end-start))return false;
    *body=p;*finish=start+length;*cursor=*finish;
    return true;
}
static bool pm_aml_integer(const uint8_t **cursor,const uint8_t *end,uint64_t *value) {
    const uint8_t *p=*cursor;
    if(p==end)return false;
    uint8_t op=*p++;
    uint32_t bytes=0;
    if(op==0U)*value=0U;
    else if(op==1U)*value=1U;
    else if(op==0xFFU)*value=~(uint64_t)0;
    else {
        if(op==0x0AU)bytes=1U;
        else if(op==0x0BU)bytes=2U;
        else if(op==0x0CU)bytes=4U;
        else if(op==0x0EU)bytes=8U;
        else return false;
        if((uint32_t)(end-p)<bytes)return false;
        *value=0U;
        for(uint32_t i=0;i<bytes;i++)*value|=(uint64_t)*p++<<(i*8U);
    }
    *cursor=p;return true;
}
static bool pm_aml_name(const uint8_t **cursor,const uint8_t *end,uint32_t depth,
                        uint32_t *resolved,bool *s5) {
    const uint8_t *p=*cursor;
    if(p==end)return false;
    if(*p=='\\'){depth=0U;if(++p==end)return false;}
    while(*p=='^') {
        if(!depth || ++p==end)return false;
        depth--;
    }
    uint32_t count=1U;
    if(*p==0U){count=0U;p++;}
    else if(*p==0x2EU){count=2U;p++;}
    else if(*p==0x2FU){if(++p==end)return false;count=*p++;if(!count)return false;}
    if(count>(uint32_t)(end-p)/4U || depth+count>255U)return false;
    *s5=depth==0U && count==1U && pm_u32(p)==0x5F35535FU;
    for(uint32_t i=0;i<count;i++)for(uint32_t j=0;j<4U;j++) {
        uint8_t c=*p++;
        if(c!='_' && (c<'A' || c>'Z') && (!j || c<'0' || c>'9'))return false;
    }
    *resolved=depth+count;*cursor=p;return true;
}
static bool pm_aml_data(const uint8_t **cursor,const uint8_t *end) {
    const uint8_t *p=*cursor;
    uint64_t value;
    if(pm_aml_integer(&p,end,&value)){*cursor=p;return true;}
    if(p==end)return false;
    uint8_t op=*p++;
    if(op==0x0DU) {
        while(p<end && *p)p++;
        if(p==end)return false;
        *cursor=p+1;return true;
    }
    if(op==0x11U || op==0x12U || op==0x13U) {
        const uint8_t *body,*finish;
        if(!pm_aml_package(&p,end,&body,&finish))return false;
        *cursor=p;return true;
    }
    uint32_t resolved;bool s5;
    p=*cursor;
    if(!pm_aml_name(&p,end,0U,&resolved,&s5))return false;
    *cursor=p;return true;
}
static bool pm_aml_s5_value(const uint8_t *p,const uint8_t *end,pm_s5_t *s5) {
    const uint8_t *body,*finish;
    if(p==end || *p++!=0x12U || !pm_aml_package(&p,end,&body,&finish) || body==finish)return false;
    uint32_t count=*body++;uint64_t value;
    if(count<2U)return false;
    for(uint32_t i=0;i<count;i++) {
        if(!pm_aml_integer(&body,finish,&value) || (i<2U && value>7U))return false;
        if(!i)s5->type_a=(uint8_t)value;
        else if(i==1U)s5->type_b=(uint8_t)value;
    }
    return body==finish;
}
static bool pm_aml_walk(const uint8_t *p,const uint8_t *end,uint32_t depth,
                        uint32_t nesting,pm_s5_t *s5,bool *found) {
    if(nesting>16U)return false;
    while(p<end) {
        uint8_t op=*p++;
        uint32_t resolved;bool target;
        const uint8_t *body,*finish;
        if(op==0x08U) { /* NameOp */
            if(!pm_aml_name(&p,end,depth,&resolved,&target))return false;
            if(target) {
                if(*found || !pm_aml_s5_value(p,end,s5))return false;
                *found=true;
            }
            if(!pm_aml_data(&p,end))return false;
        } else if(op==0x10U) { /* Scope: honor root and parent prefixes. */
            if(!pm_aml_package(&p,end,&body,&finish) ||
               !pm_aml_name(&body,finish,depth,&resolved,&target))return false;
            /* Static sleep objects live in the root namespace. Device scopes
             * can contain arbitrary executable AML: never interpret it. */
            if(!resolved && !pm_aml_walk(body,finish,0U,nesting+1U,s5,found))return false;
        } else if(op==0x14U || op==0xA0U || op==0xA1U || op==0xA2U) {
            /* Method/If/Else/While: do not execute dynamic namespace code. */
            if(!pm_aml_package(&p,end,&body,&finish))return false;
        } else if(op==0x06U || op==0x15U) {
            if(!pm_aml_name(&p,end,depth,&resolved,&target))return false;
            if(op==0x06U) {
                if(!pm_aml_name(&p,end,depth,&resolved,&target))return false;
            } else {if(end-p<2)return false;p+=2;}
        } else if(op==0x5BU) {
            if(p==end)return false;
            op=*p++;
            if(op==0x82U || op==0x83U || op==0x84U || op==0x85U) {
                /* Device/Processor/PowerResource/ThermalZone. */
                if(!pm_aml_package(&p,end,&body,&finish) ||
                   !pm_aml_name(&body,finish,depth,&resolved,&target))return false;
                uint32_t header=op==0x83U?6U:op==0x84U?3U:0U;
                if((uint32_t)(finish-body)<header)return false;
            } else if(op==0x81U || op==0x86U || op==0x87U) {
                if(!pm_aml_package(&p,end,&body,&finish))return false;
            } else if(op==0x01U || op==0x02U || op==0x80U || op==0x88U) {
                if(!pm_aml_name(&p,end,depth,&resolved,&target))return false;
                if(op==0x01U || op==0x80U){if(p==end)return false;p++;}
                uint32_t args=op==0x80U?2U:op==0x88U?3U:0U;
                for(uint32_t i=0;i<args;i++)if(!pm_aml_data(&p,end))return false;
            } else return false;
        } else if(op!=0xA3U && op!=0xCCU)return false;
    }
    return true;
}
static bool pm_s5_port(const uint8_t *fadt,uint32_t legacy,uint32_t gas,
                        bool required,uint16_t *result) {
    uint32_t length=pm_u32(fadt+4U),port=pm_u32(fadt+legacy);
    if(length>=gas+12U && (pm_u32(fadt+gas+4U) || pm_u32(fadt+gas+8U))) {
        if(fadt[gas]!=1U || fadt[gas+1U]!=16U || fadt[gas+2U] ||
           (fadt[gas+3U] && fadt[gas+3U]!=2U) || pm_u32(fadt+gas+8U))return false;
        port=pm_u32(fadt+gas+4U);
    }
    if(port>65534U || (required && !port))return false;
    *result=(uint16_t)port;return true;
}
static bool pm_s5_parse(const uint8_t *fadt,pm_s5_t *s5) {
    uint32_t length=pm_u32(fadt+4U);
    if(pm_u32(fadt)!=0x50434146U || length<116U || fadt[89U]<2U ||
       (pm_u32(fadt+112U)&(1U<<20)) ||
       !pm_s5_port(fadt,64U,172U,true,&s5->control_a) ||
       !pm_s5_port(fadt,68U,184U,false,&s5->control_b))return false;
    uint32_t address=pm_u32(fadt+40U);
    if(length>=148U && (pm_u32(fadt+140U) || pm_u32(fadt+144U))) {
        if(pm_u32(fadt+144U))return false;
        address=pm_u32(fadt+140U);
    }
    const uint8_t *dsdt=pm_table(address);bool found=false;
    if(!dsdt || pm_u32(dsdt)!=0x54445344U ||
       !pm_aml_walk(dsdt+36U,dsdt+pm_u32(dsdt+4U),0U,0U,s5,&found) || !found)return false;
    uint32_t smi=pm_u32(fadt+48U);
    if(smi>65535U)return false;
    s5->smi=(uint16_t)smi;s5->enable=fadt[52U];return true;
}
static uint16_t pm_inw(uint16_t port) {
    uint16_t value;
    __asm__ volatile("inw %1, %0":"=a"(value):"Nd"(port));
    return value;
}
static bool pm_s5_enable(const pm_s5_t *s5) {
    if(pm_inw(s5->control_a)&1U)return true;
    if(!s5->smi || !s5->enable)return false;
    outb(s5->smi,s5->enable);
    /* No timer dependency: shutdown may arrive with IF clear. I/O delay and a
     * finite retry budget cover legacy SMI latency without an infinite wait. */
    for(uint32_t i=0;i<2000000U;i++) {
        if(pm_inw(s5->control_a)&1U)return true;
        io_wait();
    }
    return false;
}
static void pm_s5_request(const pm_s5_t *s5) {
    /* Save unrelated PM1 bits; write the type before the enable, as ACPICA
     * does for legacy controllers with separate type/enable latching. */
    cli();
    uint16_t a=(pm_inw(s5->control_a)&~0x3C00U)|((uint16_t)s5->type_a<<10U);
    uint16_t b=s5->control_b?(pm_inw(s5->control_b)&~0x3C00U)|((uint16_t)s5->type_b<<10U):0U;
    pic_outw(s5->control_a,a);
    if(s5->control_b)pic_outw(s5->control_b,b);
    __asm__ volatile("wbinvd":::"memory");
    pic_outw(s5->control_a,a|0x2000U);
    if(s5->control_b)pic_outw(s5->control_b,b|0x2000U);
}
bool acpi_poweroff(void) {
    pm_s5_t s5={0};
    const uint8_t *fadt=pm_find_fadt();
    if(!fadt || !pm_s5_parse(fadt,&s5)) {
        kprintf("[POWER] ACPI S5 no disponible (tablas, AML estatico o puertos no compatibles).\n");
        return false;
    }
    if(!pm_s5_enable(&s5)) {
        kprintf("[POWER] ACPI S5: firmware no activo SCI_EN.\n");
        return false;
    }
    kprintf("[POWER] ACPI S5 PM1a=%x PM1b=%x type=%u/%u\n",
            (uint32_t)s5.control_a,(uint32_t)s5.control_b,(uint32_t)s5.type_a,(uint32_t)s5.type_b);
    pm_s5_request(&s5);
    return true;
}
