/* Diagnostic only. The caller includes kernel/include/api.h first. */
#ifndef BLES_CLASSIC_SAMPLE_H
#define BLES_CLASSIC_SAMPLE_H
static void classic_sample(const char *stage) {
    bk_proc_info_t info[128];
    unsigned ids[128], unique=0, count=bk_proc_snapshot(info,128);
    char args[1024];
    kstrncpy(args,stage,sizeof(args));
    for(unsigned i=0;i<count;i++) {
        unsigned pid=info[i].process_id?info[i].process_id:info[i].pid;
        bool seen=false;
        for(unsigned j=0;j<unique;j++)if(ids[j]==pid)seen=true;
        kprintf("[CLASSIC:THREAD] stage=%s tid=%u pid=%u name=%s cpu_ticks=%u\n",
                stage,info[i].pid,pid,info[i].name,info[i].cpu_ticks);
        if(seen)continue;
        ids[unique++]=pid;
        char word[16];snprintf(word,sizeof(word)," %u",pid);
        if(kstrlen(args)+kstrlen(word)+1<sizeof(args))kstrcat(args,word);
    }
    kprintf("[CLASSIC:COUNT] stage=%s processes=%u threads=%u capacity=128\n",stage,unique,count);
    bk_vm_statistics_t vm;
    if(bk_vm_statistics(0,&vm)) {
        kprintf("[CLASSIC:SWAP] stage=%s enabled=%u slots=%u used=%u writes=%u reads=%u errors=%u\n",
                stage,vm.swap_enabled,vm.swap_slots,vm.swap_used,vm.swap_writes,
                vm.swap_reads,vm.swap_io_errors);
    }
    int status=bk_app_run_sync("/SYSTEM/TEST/CLASSICPROBE.ELF",args);
    kprintf("[CLASSIC:SAMPLE] stage=%s status=%d\n",stage,status);
}
#endif
