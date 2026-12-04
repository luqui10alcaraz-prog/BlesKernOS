#!/usr/bin/env python3
"""Real BFS4 reads overlap domain-only GUI work and serialize mutations safely."""
from pathlib import Path
import subprocess
import tempfile

ROOT=Path(__file__).resolve().parents[2]
vfs=(ROOT/'kernel/drivers/core/vfs.c').read_text()
begin=vfs.index('static bool vfs_read_all_disk(')
helper=vfs[begin:vfs.index('\n}',begin)+2]
base=(ROOT/'tests/storage/bfs4_host.c').read_text().split('int main(')[0]
base=base.replace('"../../kernel/','"'+str(ROOT/'kernel')+'/')
base='#define _GNU_SOURCE\n#include <pthread.h>\n#include <stdatomic.h>\n#include <unistd.h>\n#include <assert.h>\n'+base
old='''void kmutex_lock(kmutex_t *lock){(void)lock;}
void kmutex_unlock(kmutex_t *lock){(void)lock;}
uint32_t klock_current_owner_token(void){return 1U;}
uint16_t kmutex_depth_owned(const kmutex_t *lock,uint32_t owner){(void)lock;(void)owner;return 0U;}'''
new=r'''
static pthread_once_t once=PTHREAD_ONCE_INIT;
static pthread_mutex_t fs_mutex,domains[2];
static __thread uint16_t fs_depth,domain_depth[9];
static __thread uint32_t owner;
static atomic_uint next_owner=1,drops,restores;
static void init_locks(void){
 pthread_mutexattr_t a;pthread_mutexattr_init(&a);pthread_mutexattr_settype(&a,PTHREAD_MUTEX_RECURSIVE);
 pthread_mutex_init(&fs_mutex,&a);for(unsigned i=0;i<2;i++)pthread_mutex_init(&domains[i],&a);
 pthread_mutexattr_destroy(&a);
}
uint32_t klock_current_owner_token(void){if(!owner)owner=atomic_fetch_add(&next_owner,1);return owner;}
void kmutex_lock(kmutex_t *lock){(void)lock;pthread_once(&once,init_locks);pthread_mutex_lock(&fs_mutex);fs_depth++;}
void kmutex_unlock(kmutex_t *lock){(void)lock;assert(fs_depth);fs_depth--;pthread_mutex_unlock(&fs_mutex);}
uint16_t kmutex_depth_owned(const kmutex_t *lock,uint32_t who){(void)lock;return who==klock_current_owner_token()?fs_depth:0;}
'''
assert old in base
base=base.replace(old,new)
code=base+f'\n#include "{ROOT}/kernel/include/kernel_domains.h"\n#include "{ROOT}/kernel/include/iso9660.h"\n'+r'''
uint32_t kernel_domains_held_mask(void){uint32_t m=0;for(unsigned i=0;i<9;i++)if(domain_depth[i])m|=1U<<i;return m;}
void kernel_domains_enter(uint32_t mask){pthread_once(&once,init_locks);for(unsigned i=0;i<9;i++)if(mask&(1U<<i)){if(i<2)pthread_mutex_lock(&domains[i]);domain_depth[i]++;}}
void kernel_domains_exit(uint32_t mask){for(unsigned i=9;i;i--)if(mask&(1U<<(i-1))){assert(domain_depth[i-1]);domain_depth[i-1]--;if(i-1<2)pthread_mutex_unlock(&domains[i-1]);}}
void kernel_domains_drop_current(kernel_domain_snapshot_t *s){
 atomic_fetch_add(&drops,1);assert(fs_depth==1);
 memcpy(s->depth,domain_depth,sizeof(domain_depth));
 for(unsigned i=9;i;i--)while(domain_depth[i-1])kernel_domains_exit(1U<<(i-1));
}
void kernel_domains_restore(const kernel_domain_snapshot_t *s){
 assert(!fs_depth&&!kernel_domains_held_mask());atomic_fetch_add(&restores,1);
 for(unsigned i=0;i<9;i++)for(unsigned n=0;n<s->depth[i];n++)kernel_domains_enter(1U<<i);
}
'''+f'\n#include "{ROOT}/kernel/drivers/storage/bfs4.c"\n'+r'''
static atomic_uint gate,entered,released,fail_io,gui_done,writer_entered,writer_done;
static atomic_uint read_mask,read_fs_depth;
static fat_fs_t fs;
static fat_dir_entry_t entry;
static unsigned action;
static bool reader_ok;
static uint8_t payload[32768],received[32768];
static uint32_t received_count;
static bool delayed_read(block_device_t *dev,uint32_t lba,uint8_t count,void *data){
 if(atomic_load(&gate)){
  atomic_store(&read_mask,kernel_domains_held_mask());atomic_store(&read_fs_depth,fs_depth);
  atomic_store(&entered,1);
  while(!atomic_load(&released))usleep(1000);
  atomic_store(&gate,0);
  if(atomic_load(&fail_io))return false;
 }
 return host_read(dev,lba,count,data);
}
bool fat_read_file_at(const fat_fs_t *s,const fat_dir_entry_t *e,uint32_t off,void *data,uint32_t n,uint32_t *done){
 if(s->type==FAT_TYPE_BFS4)return bfs4_read(s,e,off,data,n,done);
 assert(kernel_domains_held_mask());memset(data,0xa2,n);*done=n;return true;
}
bool iso9660_read_at(const iso9660_entry_t *e,uint32_t off,void *data,uint32_t n,uint32_t *done){
 (void)e;(void)off;assert(kernel_domains_held_mask());memset(data,0xa1,n);*done=n;return true;
}
'''+helper+r'''
static void wait_flag(atomic_uint *p){for(unsigned n=0;n<3000&&!atomic_load(p);n++)usleep(1000);assert(atomic_load(p));}
static void *reader(void *unused){
 (void)unused;kernel_domains_enter(3);kernel_domains_enter(1);kernel_domains_enter(2);kernel_domains_enter(2);
 reader_ok=vfs_read_all_disk(&fs,&entry,NULL,received,sizeof(received),&received_count);
 assert(domain_depth[0]==2&&domain_depth[1]==3&&!fs_depth);
 kernel_domains_exit(2);kernel_domains_exit(2);kernel_domains_exit(1);kernel_domains_exit(3);return NULL;
}
static void *gui(void *unused){(void)unused;kernel_domains_enter(3);atomic_store(&gui_done,1);kernel_domains_exit(3);return NULL;}
static void *writer(void *unused){
 (void)unused;kernel_domains_enter(3);atomic_store(&writer_entered,1);
 if(action==0){uint8_t replacement[32768];memset(replacement,0x99,sizeof(replacement));assert(bfs4_write(&fs,"/test",replacement,sizeof(replacement)));}
 else if(action==1)assert(bfs4_remove(&fs,"/test"));
 else assert(bfs4_unmount(&fs));
 atomic_store(&writer_done,1);kernel_domains_exit(3);return NULL;
}
static void concurrent_case(bool error,unsigned mutation,block_device_t *dev){
 if(!bfs4_volume(&fs))assert(bfs4_mount(&fs,dev,0));
 assert(bfs4_write(&fs,"/test",payload,sizeof(payload))&&bfs4_resolve(&fs,"/test",&entry));
 memset(g_cache,0,g_cache_slots*sizeof(*g_cache));
 atomic_store(&entered,0);atomic_store(&released,0);atomic_store(&gui_done,0);
 atomic_store(&writer_entered,0);atomic_store(&writer_done,0);atomic_store(&fail_io,error);atomic_store(&gate,1);
 action=mutation;received_count=0;memset(received,0,sizeof(received));
 pthread_t r,g,w;assert(!pthread_create(&r,NULL,reader,NULL));wait_flag(&entered);
 assert(!atomic_load(&read_mask)&&atomic_load(&read_fs_depth)==2);
 assert(!pthread_create(&g,NULL,gui,NULL));wait_flag(&gui_done);assert(!pthread_join(g,NULL));
 assert(!pthread_create(&w,NULL,writer,NULL));wait_flag(&writer_entered);
 usleep(10000);assert(!atomic_load(&writer_done)); // inode/extents/mount still pinned
 atomic_store(&released,1);
 assert(!pthread_join(r,NULL)&&!pthread_join(w,NULL));atomic_store(&gate,0);
 assert(reader_ok==!error&&atomic_load(&writer_done));
 if(!error)assert(received_count==sizeof(payload)&&!memcmp(received,payload,sizeof(payload)));
 assert(atomic_load(&drops)==atomic_load(&restores));
}
int main(int argc,char **argv){
 require(argc==2,"one disposable disk image");
 assert(argc==2&&(disk=fopen(argv[1],"r+b")));
 block_device_t dev={0};dev.sector_count=32*1024*1024/512;dev.sector_size=512;dev.read=delayed_read;dev.write=host_write;
 assert(bfs4_format(&dev,"DOMAIN")&&bfs4_mount(&fs,&dev,0));memset(payload,0x37,sizeof(payload));
 for(unsigned failure=0;failure<2;failure++)for(unsigned mutation=0;mutation<3;mutation++)concurrent_case(failure,mutation,&dev);
 assert(bfs4_mount(&fs,&dev,0)&&bfs4_write(&fs,"/test",payload,sizeof(payload))&&bfs4_resolve(&fs,"/test",&entry));
 kernel_domains_enter(3);unsigned before=atomic_load(&drops);uint32_t got=0;
 fat_dir_entry_t bad=entry;bad.first_cluster=0;assert(!vfs_read_all_disk(&fs,&bad,NULL,received,32,&got));
 bad=entry;bad.is_directory=true;assert(!vfs_read_all_disk(&fs,&bad,NULL,received,32,&got));
 bad=entry;bad.size++;assert(!vfs_read_all_disk(&fs,&bad,NULL,received,32,&got));
 bad=entry;strcpy(bad.name,"reused-inode");assert(!vfs_read_all_disk(&fs,&bad,NULL,received,32,&got));
 fat_fs_t changed=fs;block_device_t other={0};changed.device=&other;assert(!vfs_read_all_disk(&changed,&entry,NULL,received,32,&got));
 assert(atomic_load(&drops)==before&&!fs_depth);
 // Nested BFS callers and GUI/GFX domains retain all their original locks.
 kmutex_lock(&g_bfs_lock);assert(vfs_read_all_disk(&fs,&entry,NULL,received,32,&got)&&fs_depth==1);kmutex_unlock(&g_bfs_lock);
 kernel_domains_enter(KDOMAIN_GUI|KDOMAIN_GFX);assert(vfs_read_all_disk(&fs,&entry,NULL,received,32,&got));kernel_domains_exit(KDOMAIN_GUI|KDOMAIN_GFX);
 fat_fs_t fat=fs;fat.type=FAT_TYPE_FAT32;assert(vfs_read_all_disk(&fat,&entry,NULL,received,32,&got));
 iso9660_entry_t iso={0};assert(vfs_read_all_disk(NULL,NULL,&iso,received,32,&got));
 assert(atomic_load(&drops)==before&&!fs_depth&&kernel_domains_held_mask()==3);
 kernel_domains_exit(3);fat_check_report_t report;assert(bfs4_check(&fs,&report)&&!report.errors);
 assert(bfs4_unmount(&fs));fclose(disk);
 puts("PASS: delayed BFS4 read releases only TASK/VFS; GUI progresses, write/unlink/unmount wait, error restores recursive depths, invalid/nested/FAT/ISO/GUI guards remain safe");
}
'''
with tempfile.TemporaryDirectory(prefix='bk-readall-domains-') as temporary:
    out=Path(temporary)
    (out/'test.c').write_text(code)
    with (out/'disk.img').open('wb') as stream:stream.truncate(32*1024*1024)
    subprocess.run(['gcc','-m32','-O2','-pthread','-Wall','-Werror','-Wno-stringop-truncation',str(out/'test.c'),'-o',str(out/'test')],check=True)
    subprocess.run([str(out/'test'),str(out/'disk.img')],check=True,timeout=30)
