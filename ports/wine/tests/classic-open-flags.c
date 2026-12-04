#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#define C(x) do { if (!(x)) { fprintf(stderr,"[OPENFAST] FAIL %d errno=%d\n",__LINE__,errno); return 1; } } while (0)
int main(void) {
 if (mkdir("/tmp",0755)<0 && errno!=EEXIST) { perror("mkdir"); return 1; }  const char *base="/tmp/OPF.DAT",*link="/tmp/OPL.LNK",*dead="/tmp/OPD.LNK";
 int fd=open(base,O_CREAT|O_EXCL|O_RDWR,0600); C(fd>=0); C(write(fd,"abc",3)==3); C(close(fd)==0);
 C(symlink(base,link)==0); C(symlink("/tmp/OPA.DAT",dead)==0);
 char b[4]={0}; fd=open(link,O_RDONLY); C(fd>=0); C(read(fd,b,3)==3 && !memcmp(b,"abc",3)); C(close(fd)==0);
 errno=0; C(open(link,O_RDONLY|O_NOFOLLOW)==-1 && errno==ELOOP);
 errno=0; C(open(dead,O_CREAT|O_EXCL|O_WRONLY,0600)==-1 && errno==EEXIST);
 errno=0; C(open(link,O_CREAT|O_EXCL|O_WRONLY,0600)==-1 && errno==EEXIST);
 errno=0; C(open(base,O_DIRECTORY|O_RDONLY)==-1 && errno==ENOTDIR);
 C(unlink(link)==0 && unlink(dead)==0 && unlink(base)==0);
 puts("[OPENFAST] PASS normal symlink nofollow excl and directory"); return 0;
}
