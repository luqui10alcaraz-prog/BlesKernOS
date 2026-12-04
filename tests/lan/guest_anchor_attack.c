#include <bleskernos_api.h>

void bleskernos_program_main(bk_gui_desktop_t *desktop) {
    (void)desktop;bk_net_info_t info;uint32_t start=bk_sys_uptime_ms();
    while((uint32_t)(bk_sys_uptime_ms()-start)<60000U) {
        if(bk_net_get_info(&info) && info.configured && info.address[3]==10)break;
        bk_sys_sleep_ms(250);
    }
    uint8_t any[4]={0},address[4],data[16];uint16_t port=0;
    int socket=bk_net_socket_open(BK_NET_SOCKET_UDP);
    bool ok=socket>=0 && bk_net_socket_bind(socket,any,37305);
    int n=ok ? bk_net_socket_receivefrom(socket,address,&port,data,sizeof(data),60000) : -1;
    ok=ok && n==4 && !bk_memory_compare(data,"swap",4) &&
       bk_file_rename("/TEMP/PUBLIC","/TEMP/PUBLIC-OLD") && bk_file_mkdir("/TEMP/PUBLIC") &&
       bk_file_write_all("/TEMP/PUBLIC/hello.txt","secret!!!",9);
    if(ok)(void)bk_net_socket_sendto(socket,address,port,"ok",2,1000);
    n=ok ? bk_net_socket_receivefrom(socket,address,&port,data,sizeof(data),30000) : -1;
    ok=ok && n==7 && !bk_memory_compare(data,"restore",7) &&
       bk_file_remove("/TEMP/PUBLIC/hello.txt") && bk_file_remove("/TEMP/PUBLIC") &&
       bk_file_rename("/TEMP/PUBLIC-OLD","/TEMP/PUBLIC");
    if(ok)(void)bk_net_socket_sendto(socket,address,port,"ok",2,1000);
    if(socket>=0)bk_net_socket_close(socket);
    bk_console_printf("[ANCHORTEST] swap=%s\n",ok?"PASS":"FAIL");
}
