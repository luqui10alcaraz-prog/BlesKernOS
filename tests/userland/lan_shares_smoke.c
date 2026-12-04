#include <bleskernos_lan_shares_store.h>

void bleskernos_program_main(bk_gui_desktop_t *desktop) {
    (void)desktop;
    bk_lan_shares_t *one=bk_sys_alloc(sizeof(*one));
    bk_lan_shares_t *two=bk_sys_alloc(sizeof(*two));
    bool ok=one && two;
    if(ok) {
        for(uint32_t i=0;i<sizeof(*one);i++)((uint8_t *)one)[i]=0;
        for(uint32_t i=0;i<sizeof(*two);i++)((uint8_t *)two)[i]=0;
        one->enabled=true;one->count=1;
        bk_string_copy_n(one->entries[0].name,"Publico",sizeof(one->entries[0].name));
        bk_string_copy_n(one->entries[0].root,"/TEMP/Publico",sizeof(one->entries[0].root));
        bk_string_copy_n(one->entries[0].description,"Prueba",sizeof(one->entries[0].description));
        one->entries[0].flags=BK_LAN_SHARE_GUEST;
        ok=bk_lan_shares_save(one) && bk_lan_shares_load(two) && two->enabled &&
           two->count==1 && !bk_runtime_strcmp(two->entries[0].name,"Publico") &&
           !bk_runtime_strcmp(two->entries[0].root,"/TEMP/Publico");
        if(ok) {
            static const uint8_t bad[8]={'B','K','S','C',1,1,1,0};
            ok=bk_file_write_all(BK_LAN_SHARES_CONFIG,bad,sizeof(bad));
            two->enabled=true;two->count=1;
            ok=ok && !bk_lan_shares_load(two) && !two->enabled && !two->count;
        }
    }
    if(one)bk_sys_free(one);
    if(two)bk_sys_free(two);
    bk_console_printf("[DRIVERTEST] shares-store=%s\n",ok ? "PASS" : "FAIL");
    bk_console_printf("[DRIVERTEST] DONE result=%s\n",ok ? "PASS" : "FAIL");
}
