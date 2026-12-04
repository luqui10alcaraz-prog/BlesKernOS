#include "../../kernel/include/api.h"

/* Default: force streaming; cached mode uses a small resident file. */
#define FILE_PATH "/SYSTEM/PROGRAMS/BFSWRITE.DAT"
#ifdef BFSWRITE_CACHED
#define FILE_SIZE (256U*1024U)
#else
#define FILE_SIZE (9U*1024U*1024U)
#endif
#define WRITES 32U
static uint8_t sector[512];
static uint32_t position(uint32_t i) {
#ifdef BFSWRITE_CACHED
    return 65536U+i*512U+7U;
#else
    return ((i*73U)%2048U)*4096U+701U;
#endif
}
static uint8_t initial_byte(uint32_t p) {
    return (uint8_t)((p*37U+p/251U)&255U);
}
void bleskernos_program_main(gui_desktop_t *desktop UNUSED) {
    bk_sys_sleep_ms(20000U);
    int fd=bk_file_open(FILE_PATH,BK_FILE_READ_WRITE);
    bool ok=fd>=0;
    kprintf("[BFSWRITE] READY\n");
    bk_sys_sleep_ms(2000U);
    uint32_t start=bk_sys_ticks(),written=0;
    for(uint32_t i=0;ok && i<WRITES;i++){
        uint32_t p=position(i);
        uint8_t val=initial_byte(p)^0xffU;
        ok=bk_file_seek(fd,(int32_t)p,0)==(int32_t)p &&
           bk_file_write(fd,&val,1U)==1;
        if(ok)++written;
    }
    if(fd>=0)ok=bk_file_close(fd)&&ok;
    kprintf("[BFSWRITE] WRITES bytes=%u ticks=%u hz=%u valid=%u\n",
            written,bk_sys_ticks()-start,bk_sys_tick_frequency(),ok?1U:0U);
    /* Let the host observe the write boundary before verification reads. */
    bk_sys_sleep_ms(2000U);
    fd=bk_file_open(FILE_PATH,BK_FILE_READ_ONLY);
    ok=fd>=0&&ok;
    uint32_t verified=0;
    for(uint32_t i=0;ok && i<WRITES;i++){
        uint32_t p=position(i),base=p&~511U;
        ok=base+sizeof(sector)<=FILE_SIZE &&
           bk_file_seek(fd,(int32_t)base,0)==(int32_t)base &&
           bk_file_read(fd,sector,sizeof(sector))==(int)sizeof(sector);
        for(uint32_t j=0;ok && j<sizeof(sector);j++){
            uint8_t expect=initial_byte(base+j);
            if(base+j==p)expect^=0xffU;
            if(sector[j]!=expect)ok=false;
        }
        if(ok)++verified;
    }
#ifdef BFSWRITE_CACHED
    /* Check the entire original file, including the untouched regions. */
    for(uint32_t base=0;ok && base<FILE_SIZE;base+=sizeof(sector)){
        ok=bk_file_seek(fd,(int32_t)base,0)==(int32_t)base &&
           bk_file_read(fd,sector,sizeof(sector))==(int)sizeof(sector);
        for(uint32_t j=0;ok && j<sizeof(sector);j++){
            uint32_t p=base+j;
            uint8_t expect=initial_byte(p);
            if(p>=65543U && p<=position(WRITES-1U) && (p-65543U)%512U==0U)expect^=0xffU;
            if(sector[j]!=expect)ok=false;
        }
    }
    if(ok)kprintf("[BFSWRITE] FULLVERIFY bytes=%u\n",FILE_SIZE);
#endif
    if(fd>=0)ok=bk_file_close(fd)&&ok;
    kprintf("[BFSWRITE] DONE result=%s verified=%u\n",ok?"PASS":"FAIL",verified);
    bk_proc_exit();
}
