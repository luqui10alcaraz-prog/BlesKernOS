#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "sdk/include/bleskernos_lan_files_ops.h"
static bool path(const char *share,const char *relative) {
    uint8_t body[512];bk_lan_files_path_t parsed;uint32_t used;
    uint32_t a=(uint32_t)strlen(share),b=(uint32_t)strlen(relative);
    body[0]=(uint8_t)a;body[1]=(uint8_t)(b>>8);body[2]=(uint8_t)b;
    memcpy(body+3,share,a);memcpy(body+3+a,relative,b);
    bool ok=bk_lan_files_parse_path(body,3+a+b,&parsed,&used);
    if(ok)assert(used==3+a+b && !strcmp(parsed.share,share) && !strcmp(parsed.path,relative));
    return ok;
}
int main(void) {
    assert(path("Publico",""));assert(path("Publico","carpeta/foto.png"));
    assert(!path("","a"));assert(!path("..","a"));assert(!path("a/b","x"));
    assert(!path("a","../x"));assert(!path("a","a/../x"));
    assert(!path("a","/x"));assert(!path("a","a//b"));assert(!path("a","a/"));
    assert(!path("a","a\\b"));assert(!path("a","c:x"));assert(!path("a","a\nb"));
    uint8_t bad[]={1,0,2,'a','x'};bk_lan_files_path_t out;uint32_t used=0;
    assert(!bk_lan_files_parse_path(bad,sizeof(bad),&out,&used));
    puts("LAN file request paths: PASS");
}
