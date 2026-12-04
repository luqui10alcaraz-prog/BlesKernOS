#include "../../kernel/include/api.h"
#ifndef USBPERF_SETTLE_MS
#define USBPERF_SETTLE_MS 20000U
#endif
static uint8_t data[124U*1024U];
static uint32_t hash(uint32_t h,uint32_t n) {
    for(uint32_t i=0;i<n;i++)h=(h^data[i])*16777619U;
    return h;
}
static bool checked_small_reads(const char *path, bool random) {
    int fd=bk_file_open(path,0);
    uint32_t start=bk_sys_ticks(),bytes=0;
    bool valid=fd>=0;
    /* Each fixture is distinct: these passes do not inherit the earlier
       large sequential file's cache. Random order visits each page once. */
    for(uint32_t i=0;valid && i<256;i++) {
        uint32_t page=random ? (i*73U)%256U : i;
        uint32_t offset=random ? page*4096U+113U : i*1024U;
        if(bk_file_seek(fd,(int32_t)offset,0)!=(int32_t)offset ||
           bk_file_read(fd,data,1024)!=1024) {valid=false;break;}
        for(uint32_t j=0;j<1024;j++) {
            uint32_t pos=offset+j;
            if(data[j]!=(uint8_t)((pos*37U+pos/251U)&255U)) {valid=false;break;}
        }
        bytes+=1024U;
    }
    if(fd>=0)bk_file_close(fd);
    kprintf("[USBPERF:SMALL] mode=%s bytes=%u ticks=%u hz=%u valid=%u\n",
            random?"random":"sequential",bytes,bk_sys_ticks()-start,
            bk_sys_tick_frequency(),valid?1U:0U);
    return valid;
}
void bleskernos_program_main(gui_desktop_t *desktop UNUSED) {
    kprintf("[USBPERF] START\n");
    bk_sys_sleep_ms(USBPERF_SETTLE_MS);
    bool ok=true;
    for(uint32_t pass=0;pass<2;pass++) {
        uint32_t start=bk_sys_ticks(),total=0,h=2166136261U;
        kprintf("[USBPERF] OPEN pass=%u\n",pass);
        int fd=bk_file_open("/SYSTEM/PROGRAMS/USBPERF.DAT",0);
        if(fd<0){ok=false;break;}
        for(;;) {
            int got=bk_file_read(fd,data,sizeof(data));
            if(got<0){ok=false;break;}
            if(!got)break;
            total+=(uint32_t)got;h=hash(h,(uint32_t)got);
        }
        bk_file_close(fd);
        bool valid=total==1048576U && h==0x7f65ea70U;
        if(!valid)ok=false;
        kprintf("[USBPERF] pass=%u bytes=%u hash=%x ticks=%u hz=%u valid=%u\n",
            pass,total,h,bk_sys_ticks()-start,bk_sys_tick_frequency(),valid?1U:0U);
    }
    ok=checked_small_reads("/SYSTEM/PROGRAMS/USBSMALL.DAT",false)&&ok;
    ok=checked_small_reads("/SYSTEM/PROGRAMS/USBRANDOM.DAT",true)&&ok;
#ifdef USBPERF_STORAGE_ONLY
    kprintf("[USBPERF] DONE result=%s\n",ok?"PASS":"FAIL");
#else
    ok=bk_app_launch("/SYSTEM/PROGRAMS/PROCESSMANAGER.BEX",NULL)&&ok;
    bk_sys_sleep_ms(2000);
    ok=bk_app_launch("/SYSTEM/PROGRAMS/FILE.BEX",NULL)&&ok;
    bk_sys_sleep_ms(10000);
    bk_proc_info_t tasks[32];uint32_t count=bk_proc_snapshot(tasks,32);
    bool monitor=false,browser=false;
    for(uint32_t i=0;i<count;i++) {
        kprintf("[USBPERF:PROC] %s\n",tasks[i].name);
        if(!bk_runtime_strcmp(tasks[i].name,"processmgr"))monitor=true;
        if(!bk_runtime_strcmp(tasks[i].name,"filebrowser") ||
           !bk_runtime_strcmp(tasks[i].name,"FILE.BEX"))browser=true;
    }
    ok=ok&&monitor&&browser;
    kprintf("[USBPERF] DONE result=%s tasks=%u\n",ok?"PASS":"FAIL",count);
#endif
    bk_proc_exit();
}
