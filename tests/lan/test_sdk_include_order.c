#ifdef REVERSE_INCLUDE_ORDER
#include <bleskernos_lan_files_client.h>
#include <bleskernos_api.h>
#else
#include <bleskernos_api.h>
#include <bleskernos_lan_files_client.h>
#endif
bool check_anchor_page(int anchor,bk_file_entry_t *entry) {
    uint32_t count=0;bool more=false;
    return bk_file_list_page_anchored(anchor,"",0,entry,1,&count,&more);
}
