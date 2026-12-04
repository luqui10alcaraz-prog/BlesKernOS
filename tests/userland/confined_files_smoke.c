#include "../../kernel/include/api.h"

static volatile uint32_t swap_done,swap_failed,swap_count;
static void swap_links(void *arg UNUSED) {
    const char *a="/TEMP/LAN-CONFINED/ROOT/link-in";
    const char *b="/TEMP/LAN-CONFINED/ROOT/link-out";
    const char *t="/TEMP/LAN-CONFINED/ROOT/link-tmp";
    for (uint32_t i=0;i<80;i++) {
        if (!bk_file_rename(a,t) || !bk_file_rename(b,a) || !bk_file_rename(t,b)) { swap_failed=1;break; }
        swap_count++;
        bk_sys_sleep_ms(1);
    }
    __sync_synchronize();swap_done=1;
}
void bleskernos_program_main(gui_desktop_t *desktop UNUSED) {
    const char *root="/TEMP/LAN-CONFINED/ROOT";
    char data[8]={0};
    bool ok=true;
    int fd=bk_file_open_confined(root,"inside.txt",VFS_O_RDONLY);
    if(fd<0) ok=false;
    else { if(bk_file_read(fd,data,6)!=6 || kstrncmp(data,"inside",6))ok=false;bk_file_close(fd); }
    fd=bk_file_open_confined(root,"link-in",VFS_O_RDONLY);
    if(fd<0)ok=false;else bk_file_close(fd);
    const char *bad[]={"../OUT/secret.txt","/TEMP/LAN-CONFINED/OUT/secret.txt",
                       "link-out","link-dir/created.txt","a//b","a/../b","a\\b"};
    for(uint32_t i=0;i<sizeof(bad)/sizeof(bad[0]);i++) {
        fd=bk_file_open_confined(root,bad[i],VFS_O_WRONLY|VFS_O_CREATE|VFS_O_TRUNC);
        if(fd>=0){ok=false;bk_file_close(fd);}
    }
    if (bk_proc_spawn_thread("confined-swap",swap_links,NULL)<0) ok=false;
    else {
        for(uint32_t i=0;i<160;i++) {
            fd=bk_file_open_confined(root,"link-in",VFS_O_RDONLY);
            if(fd>=0) {
                bk_runtime_memset(data,0,sizeof(data));
                if(bk_file_read(fd,data,6)!=6 || kstrncmp(data,"inside",6))ok=false;
                bk_file_close(fd);
            }
            bk_sys_sleep_ms(1);
        }
        while(!swap_done)bk_sys_sleep_ms(1);
        if(swap_failed || swap_count!=80)ok=false;
        kprintf("[DRIVERTEST] confined-race swaps=%u attempts=160\n",swap_count);
    }
    fd=bk_file_open_confined(root,"",VFS_O_RDONLY|VFS_O_DIRECTORY);
    if(fd<0)ok=false;else bk_file_close(fd);
    vfs_dir_entry_t entry;
    if(bk_file_stat("/TEMP/LAN-CONFINED/OUT/created.txt",&entry))ok=false;
    fd=bk_file_open_confined(root,"inside.txt",VFS_O_WRONLY|VFS_O_CREATE|VFS_O_TRUNC|VFS_O_EXCL);
    if(fd>=0){ok=false;bk_file_close(fd);}
    fd=bk_file_open_confined(root,"new-file",VFS_O_WRONLY|VFS_O_CREATE|VFS_O_EXCL);
    if(fd<0)ok=false;else bk_file_close(fd);
    fd=bk_file_open_confined(root,"new-file",VFS_O_WRONLY|VFS_O_CREATE|VFS_O_EXCL);
    if(fd>=0){ok=false;bk_file_close(fd);}
    if(bk_file_rename_confined(root,"new-file","inside.txt") ||
       bk_file_rename_confined(root,"new-file","../OUT/new-file") ||
       !bk_file_rename_confined(root,"new-file","renamed-file"))ok=false;
    fd=bk_file_open_confined(root,"part-a",VFS_O_WRONLY|VFS_O_CREATE|VFS_O_EXCL);
    if(fd<0 || bk_file_write(fd,"mine",4)!=4 ||
       bk_file_finish_confined(root,"part-a","inside.txt",fd,true) ||
       bk_file_stat("/TEMP/LAN-CONFINED/ROOT/part-a",&entry))ok=false;
    fd=bk_file_open_confined(root,"part-b",VFS_O_WRONLY|VFS_O_CREATE|VFS_O_EXCL);
    if(fd<0 || bk_file_write(fd,"mine",4)!=4 ||
       !bk_file_finish_confined(root,"part-b","published",fd,true))ok=false;
    fd=bk_file_open_confined(root,"published",VFS_O_RDONLY);
    if(fd<0)ok=false;else {if(bk_file_read(fd,data,4)!=4 || kstrncmp(data,"mine",4))ok=false;bk_file_close(fd);}
    fd=bk_file_open_confined(root,"part-c",VFS_O_WRONLY|VFS_O_CREATE|VFS_O_EXCL);
    if(fd<0 || !bk_file_finish_confined(root,"part-c",NULL,fd,false) ||
       bk_file_stat("/TEMP/LAN-CONFINED/ROOT/part-c",&entry))ok=false;
    fd=bk_file_open_confined(root,"part-d",VFS_O_WRONLY|VFS_O_CREATE|VFS_O_EXCL);
    if(fd<0 || !bk_file_rename("/TEMP/LAN-CONFINED/ROOT/part-d","/TEMP/LAN-CONFINED/ROOT/moved") ||
       !bk_file_write_all("/TEMP/LAN-CONFINED/ROOT/part-d","safe",4) ||
       bk_file_finish_confined(root,"part-d","unexpected",fd,true))ok=false;
    fd=bk_file_open_confined(root,"part-d",VFS_O_RDONLY);
    if(fd<0)ok=false;else {if(bk_file_read(fd,data,4)!=4 || kstrncmp(data,"safe",4))ok=false;bk_file_close(fd);}
    vfs_dir_entry_t entries[16];uint32_t count=0;bool found=false;
    if(!bk_file_list_dir_confined(root,"",entries,16,&count))ok=false;
    for(uint32_t i=0;i<count;i++)if(!kstrcmp(entries[i].name,"inside.txt"))found=true;
    if(!found || bk_file_list_dir_confined(root,"link-dir",entries,16,&count) ||
       bk_file_list_dir_confined(root,"../OUT",entries,16,&count))ok=false;
    uint32_t pages=0,cursor=0;bool more=false;
    do {
        count=0;
        if(!bk_file_list_dir_page_confined(root,"",cursor,entries,2,&count,&more) ||
           count>2 || (more && !count)){ok=false;break;}
        cursor+=count;pages++;
    } while(more && pages<20);
    if(more || cursor<3 || pages<2 ||
       bk_file_list_dir_page_confined(root,"link-dir",0,entries,2,&count,&more))ok=false;
    if(bk_file_list_dir_confined(root,"",entries,0,&count) ||
       bk_file_list_dir_confined(root,"",entries,257,&count) ||
       bk_file_list_dir_confined(root,"",(vfs_dir_entry_t *)0xC0000000U,1,&count) ||
       bk_file_list_dir_confined(root,"",entries,1,(uint32_t *)0xC0000000U))ok=false;
    if(!bk_file_mkdir_confined(root,"new-dir") ||
       bk_file_mkdir_confined(root,"link-dir/escaped-dir") ||
       bk_file_mkdir_confined(root,"../OUT/escaped-dir") ||
       bk_file_stat("/TEMP/LAN-CONFINED/OUT/escaped-dir",&entry))ok=false;
    if(!bk_file_remove_confined(root,"link-del") ||
       !bk_file_stat("/TEMP/LAN-CONFINED/OUT/secret.txt",&entry) ||
       bk_file_remove_confined(root,"link-dir/secret.txt") ||
       bk_file_remove_confined(root,"../OUT/secret.txt") ||
       !bk_file_stat("/TEMP/LAN-CONFINED/OUT/secret.txt",&entry) ||
       !bk_file_remove_confined(root,"renamed-file"))ok=false;
    int anchor=bk_file_anchor_open("/TEMP/LAN-CONFINED/ANCHOR");
    if(anchor<0 || bk_file_anchor_open("/")>=0)ok=false;
    if(anchor>=0) {
        if(!bk_file_anchor_retain(anchor) || !bk_file_close(anchor))ok=false;
        fd=bk_file_open_anchored(anchor,"original.txt",VFS_O_RDONLY);
        if(fd<0)ok=false;else bk_file_close(fd);
        if(!bk_file_rename("/TEMP/LAN-CONFINED/ANCHOR","/TEMP/LAN-CONFINED/OLD") ||
           !bk_file_mkdir("/TEMP/LAN-CONFINED/ANCHOR") ||
           !bk_file_write_all("/TEMP/LAN-CONFINED/ANCHOR/original.txt","secret",6))ok=false;
        fd=bk_file_open_anchored(anchor,"original.txt",VFS_O_RDONLY);
        if(fd>=0){ok=false;bk_file_close(fd);}
        if(bk_file_anchor_retain(anchor))ok=false;
        bk_file_close(anchor);
    }
    kprintf("[DRIVERTEST] confined-anchor=%s\n",ok ? "PASS" : "FAIL");
    kprintf("[DRIVERTEST] confined-list=%s\n",ok ? "PASS" : "FAIL");
    kprintf("[DRIVERTEST] confined-open=%s\n",ok ? "PASS" : "FAIL");
    kprintf("[DRIVERTEST] DONE result=%s\n",ok ? "PASS" : "FAIL");
}
