/* Vision LAN browser. Discovery is provided exclusively by LAND.BEX. */
#include "system_tools_common.h"
#include <bleskernos_lan_client.h>
#include <bleskernos_lan_files_client.h>
#include <bleskernos_lan_shortcut.h>
#include <bearssl_hash.h>

#define LAN_REMOTE_ITEMS 64U

typedef struct {
    bk_gui_desktop_t *desktop;
    bk_gui_window_t *window;
    bk_gui_window_t *property_window;
    bk_gui_widget_t *property_close;
    bk_lan_identity_t property_peer;
    bk_gui_widget_t *address, *refresh, *connect,*upload_button,*mkdir_button,*previous_button,*next_button;
    uint32_t refresh_id, connect_id, upload_id,mkdir_id, previous_id,next_id,nonce, last_poll;
    uint32_t last_click;
    bk_lan_snapshot_t current, incoming;
    volatile uint32_t job;
    bool available, incoming_ok, request, manual;
    bool context_open;
    int context_x, context_y;
    uint8_t target[4], selected_mac[6];
    int selected, scroll;
    char status[128];
    bk_gui_image_t network_icon,group_icon,computer_icon;
    bool have_network_icon,have_group_icon,have_computer_icon;
    bk_gui_image_t file_icon;
    bool have_file_icon;
    uint8_t mode,work_kind,remote_ip[4],pending_ip[4],remote_share_flags,pending_share_flags;
    char remote_host[32],remote_share[32],remote_path[256];
    char pending_host[32],pending_share[32],pending_path[256];
    bk_lan_files_entry_t remote[LAN_REMOTE_ITEMS],remote_incoming[LAN_REMOTE_ITEMS];
    uint32_t remote_count,remote_incoming_count;
    uint32_t remote_offset,pending_offset;
    int remote_selected;
    bool remote_ok,remote_limited;
    bk_gui_window_t *transfer_window;
    bk_gui_widget_t *transfer_path,*transfer_start,*transfer_cancel_button;
    char transfer_name[256],transfer_remote_path[256],transfer_share[32],transfer_host[32],transfer_local[260];
    uint8_t transfer_ip[4];
    volatile bool transfer_cancel;
    bool transfer_upload;
    volatile uint32_t transfer_state,transfer_done,transfer_total,transfer_phase;
    uint32_t transfer_last_draw,transfer_display_state,transfer_started;
    bool remote_marked[LAN_REMOTE_ITEMS],transfer_batch;
    char transfer_batch_names[LAN_REMOTE_ITEMS][256];
    uint32_t transfer_batch_count;
    volatile uint32_t transfer_batch_index;
    bk_gui_window_t *action_window;
    bk_gui_widget_t *action_text,*action_confirm,*action_cancel;
    uint8_t action_kind,pending_action,action_result;
    char action_selected[256],action_parent[256],action_share[32],action_host[32];
    char pending_source[256],pending_destination[256];
    uint8_t action_ip[4];
} neighborhood_t;
static neighborhood_t *active;
static void callback(bk_gui_window_t *w,uint32_t id);

#define LAN_ROW_HEIGHT 30
#define LAN_LIST_HEADER 24
static bk_gui_rect_t list_rect(bk_gui_rect_t c) {
    return (bk_gui_rect_t){c.x+12,c.y+50,c.w-24,c.h-190};
}
static int context_rows(const neighborhood_t *s) {return s->mode==2 ? 6 : 2;}
static void clipped_text(char *out,uint32_t capacity,const char *source) {
    st_copy(out,capacity,source);
    uint32_t length=st_length(out);
    while (length && !bk_lan_string_valid(out,length,false)) out[--length]=0;
}

static void worker(void *arg) {
    neighborhood_t *s=arg;
    if(s->work_kind) {
        bk_lan_files_client_t *client=bk_sys_alloc(sizeof(*client));
        s->remote_ok=false;s->remote_limited=false;s->remote_incoming_count=0;
        if(s->work_kind==3)s->action_result=BK_LAN_FILES_STATUS_IO;
        if(client && bk_lan_files_client_open(client,s->pending_ip)) {
            uint8_t status;
            if(s->work_kind==3) {
                uint8_t body[2U*(3U+BK_LAN_FILES_SHARE_NAME_MAX+BK_LAN_FILES_PATH_MAX)];
                uint32_t n=bk_lan_files_client_path(body,sizeof(body),s->pending_share,s->pending_source);
                if(n && s->pending_action==BK_LAN_FILES_RENAME) {
                    uint32_t second=bk_lan_files_client_path(body+n,sizeof(body)-n,s->pending_share,s->pending_destination);
                    if(!second)n=0;else n+=second;
                }
                s->action_result=BK_LAN_FILES_STATUS_IO;
                if(n && bk_lan_files_client_call(client,s->pending_action,body,n) && client->response_size==1U) {
                    s->action_result=client->response[0];s->remote_ok=s->action_result==BK_LAN_FILES_STATUS_OK;
                }
            } else if(s->work_kind==1) {
                bk_lan_files_share_name_t names[8];uint32_t count=0;
                if(bk_lan_files_client_shares(client,names,8,&count,&status)) {
                    for(uint32_t i=0;i<count;i++) {
                        st_zero(&s->remote_incoming[i],sizeof(s->remote_incoming[i]));
                        st_copy(s->remote_incoming[i].name,sizeof(s->remote_incoming[i].name),names[i].name);
                        s->remote_incoming[i].type=BK_FILE_NODE_DIRECTORY;
                        s->remote_incoming[i].attributes=names[i].flags;
                    }
                    s->remote_incoming_count=count;s->remote_ok=true;
                }
            } else {
                uint32_t next=s->pending_offset,count=0;
                s->remote_ok=true;
                if(s->work_kind==4) {
                    bk_lan_files_share_name_t names[8];uint32_t shares=0;bool found=false;
                    if(!bk_lan_files_client_shares(client,names,8,&shares,&status))s->remote_ok=false;
                    else for(uint32_t i=0;i<shares;i++)if(!bk_runtime_strcmp(names[i].name,s->pending_share)) {
                        s->pending_share_flags=names[i].flags;found=true;break;
                    }
                    if(!found)s->remote_ok=false;
                }
                while(s->remote_ok && s->remote_incoming_count<LAN_REMOTE_ITEMS) {
                    uint32_t previous=next;
                    if(!bk_lan_files_client_list(client,s->pending_share,s->pending_path,next,
                        s->remote_incoming+s->remote_incoming_count,
                        LAN_REMOTE_ITEMS-s->remote_incoming_count,&count,&next,&status)) {s->remote_ok=false;break;}
                    s->remote_incoming_count+=count;
                    if(!count)break;
                    if(next<=previous){s->remote_ok=false;break;}
                }
                if(s->remote_ok && s->remote_incoming_count==LAN_REMOTE_ITEMS) {
                    bk_lan_files_entry_t extra;uint32_t peek=0,after=0;
                    if(!bk_lan_files_client_list(client,s->pending_share,s->pending_path,next,
                                                 &extra,1,&peek,&after,&status))s->remote_ok=false;
                    else s->remote_limited=peek!=0;
                }
            }
            bk_lan_files_client_close(client);
        }
        if(client)bk_sys_free(client);
        __sync_synchronize();s->job=2;return;
    }
    if (s->request) {
        bool sent=bk_lan_request_discovery(s->manual ? s->target : NULL,++s->nonce);
        s->incoming_ok=bk_lan_snapshot_read(&s->incoming);
        if (!sent) s->incoming_ok=false;
    } else s->incoming_ok=bk_lan_snapshot_read(&s->incoming);
    if (s->incoming_ok) {
        for (uint32_t i=1;i<s->incoming.count;i++) {
            bk_lan_identity_t item=s->incoming.peers[i];
            uint32_t j=i;
            while (j) {
                bk_lan_identity_t *p=&s->incoming.peers[j-1U];
                int order=bk_runtime_strcmp(p->group,item.group);
                if (!order) order=bk_runtime_strcmp(p->name,item.name);
                if (order<=0) break;
                s->incoming.peers[j]=*p; j--;
            }
            s->incoming.peers[j]=item;
        }
    }
    __sync_synchronize(); s->job=2;
}
static void begin(neighborhood_t *s, bool request, bool manual) {
    if (s->job) return;
    s->work_kind=0;s->request=request; s->manual=manual; s->job=1;
    if (bk_proc_spawn_thread("lan-neighbors",worker,s)<0) {
        s->job=0; st_copy(s->status,sizeof(s->status),"No se pudo iniciar la consulta.");
    } else if (request) st_copy(s->status,sizeof(s->status),"Buscando equipos...");
    bk_gui_window_invalidate(s->window);
}
static void begin_remote(neighborhood_t *s,uint8_t kind) {
    if(s->job)return;
    s->work_kind=kind;s->job=1;
    if(bk_proc_spawn_thread("lan-files",worker,s)<0) {
        s->job=0;st_copy(s->status,sizeof(s->status),"No se pudo iniciar la conexion.");
    } else st_copy(s->status,sizeof(s->status),"Conectando con el equipo...");
    bk_gui_window_invalidate(s->window);
}
static void remote_prepare(neighborhood_t *s) {
    for(uint32_t i=0;i<4;i++)s->pending_ip[i]=s->remote_ip[i];
    st_copy(s->pending_host,sizeof(s->pending_host),s->remote_host);
    st_copy(s->pending_share,sizeof(s->pending_share),s->remote_share);
    st_copy(s->pending_path,sizeof(s->pending_path),s->remote_path);
    s->pending_share_flags=s->remote_share_flags;
    s->pending_offset=s->remote_offset;
}
static void remote_again(neighborhood_t *s,uint8_t kind) {
    remote_prepare(s);
    begin_remote(s,kind);
}
static void remote_back(neighborhood_t *s) {
    if(s->job)return;
    if(s->mode==1) {
        s->mode=0;s->scroll=0;s->last_poll=0;
        bk_gui_widget_set_visible(s->window,s->address,true);
        bk_gui_widget_set_visible(s->window,s->upload_button,false);
        bk_gui_widget_set_visible(s->window,s->mkdir_button,false);
        bk_gui_widget_set_visible(s->window,s->previous_button,false);
        bk_gui_widget_set_visible(s->window,s->next_button,false);
        bk_gui_widget_set_text(s->connect,"Buscar IP");begin(s,false,false);
    } else if(s->mode==2) {
        remote_prepare(s);
        uint32_t n=st_length(s->pending_path);
        s->pending_offset=0;
        if(!n){s->pending_share[0]=0;begin_remote(s,1);}
        else {
            while(n && s->pending_path[n-1]!='/')n--;
            s->pending_path[n ? n-1U : 0U]=0;
            begin_remote(s,2);
        }
    }
}
static bool transfer_upload(neighborhood_t *s,bk_lan_files_client_t *client,uint8_t *buffer) {
    uint32_t length=st_length(s->transfer_local),base=0,total=0,used=0;uint8_t hash_value[32],status;
    for(uint32_t i=0;i<length;i++)if(s->transfer_local[i]=='/')base=i+1U;
    if(!base || base>=length || s->transfer_local[0]!='/')return false;
    char remote[256];st_copy(remote,sizeof(remote),s->transfer_remote_path);
    uint32_t prefix=st_length(remote),name=length-base;
    if(prefix+name+(prefix ? 1U : 0U)>=sizeof(remote))return false;
    if(prefix)st_append(remote,sizeof(remote),"/");
    st_append(remote,sizeof(remote),s->transfer_local+base);
    int fd=bk_file_open(s->transfer_local,BK_FILE_READ_ONLY);
    if(fd<0)return false;
    int32_t file_size=bk_file_size(fd);bool ok=file_size>=0,opened=false,started=false;
    br_sha256_context hash;br_sha256_init(&hash);
    if(ok)total=(uint32_t)file_size;
    s->transfer_total=total;s->transfer_done=0;s->transfer_phase=1;
    while(ok && used<total && !s->transfer_cancel && !bk_proc_exit_requested()) {
        uint32_t want=total-used;if(want>BK_LAN_FILES_BODY_MAX-5U)want=BK_LAN_FILES_BODY_MAX-5U;
        int n=bk_file_read(fd,buffer,want);
        if(n<=0 || (uint32_t)n>want){ok=false;break;}
        br_sha256_update(&hash,buffer,(uint32_t)n);used+=(uint32_t)n;s->transfer_done=used;
    }
    if(s->transfer_cancel || used!=total || bk_proc_exit_requested())ok=false;
    br_sha256_out(&hash,hash_value);
    if(ok && bk_file_seek(fd,0,0)<0)ok=false;
    if(ok){opened=bk_lan_files_client_open(client,s->transfer_ip);ok=opened;}
    if(opened)client->cancel=&s->transfer_cancel;
    if(ok){started=bk_lan_files_client_upload_begin(client,s->transfer_share,remote,total,hash_value,&status);ok=started;}
    used=0;s->transfer_done=0;s->transfer_phase=2;
    while(ok && used<total && !s->transfer_cancel && !bk_proc_exit_requested()) {
        uint32_t want=total-used;if(want>BK_LAN_FILES_BODY_MAX-5U)want=BK_LAN_FILES_BODY_MAX-5U;
        int n=bk_file_read(fd,buffer,want);
        if(n<=0 || (uint32_t)n>want ||
           !bk_lan_files_client_upload_chunk(client,used,buffer,(uint32_t)n,&status)){ok=false;break;}
        used+=(uint32_t)n;s->transfer_done=used;
    }
    bool closed=bk_file_close(fd);
    if(!closed || used!=total || s->transfer_cancel || bk_proc_exit_requested())ok=false;
    if(started && ok)ok=bk_lan_files_client_upload_finish(client,true,&status);
    else if(started && client->socket>=0) {
        client->cancel=0;(void)bk_lan_files_client_upload_finish(client,false,&status);
    }
    if(opened)bk_lan_files_client_close(client);
    return ok;
}
static bool transfer_download_one(neighborhood_t *s,bk_lan_files_client_t *client,uint8_t *buffer,
                                  const char *local,const char *remote) {
    uint8_t expected[32],actual[32],status;
    char root[260],temp[256],destination[256];int fd=-1,anchor=-1;bool ok=false;
    uint32_t length=st_length(local),slash=0,total=0;
    for(uint32_t i=0;i<length;i++)if(local[i]=='/')slash=i;
    if(!client || !buffer || local[0]!='/' || slash<1 || slash+1U>=length ||
       slash>=sizeof(root) || length-slash-1U>=sizeof(destination))goto done;
    for(uint32_t i=0;i<slash;i++)root[i]=local[i];
    root[slash]=0;
    st_copy(destination,sizeof(destination),local+slash+1U);
    int n=snprintf(temp,sizeof(temp),".BKDOWN-%u-%u",bk_sys_getpid(),bk_sys_uptime_ms());
    if(n<=0 || (uint32_t)n>=sizeof(temp) || !bk_lan_files_client_open(client,s->transfer_ip))goto done;
    client->cancel=&s->transfer_cancel;s->transfer_phase=1;
    if(!bk_lan_files_client_hash(client,s->transfer_share,remote,&total,expected,&status) ||
       total>0x7fffffffU || s->transfer_cancel)goto close_client;
    s->transfer_total=total;s->transfer_done=0;s->transfer_phase=2;
    anchor=bk_file_anchor_open(root);
    if(anchor<0)goto close_client;
    fd=bk_file_open_anchored(anchor,temp,BK_FILE_WRITE_ONLY|BK_FILE_CREATE|BK_FILE_EXCLUSIVE);
    if(fd<0)goto close_client;
    br_sha256_context hash;br_sha256_init(&hash);
    while(s->transfer_done<total && !s->transfer_cancel && !bk_proc_exit_requested()) {
        uint32_t want=total-s->transfer_done,reported=0;
        if(want>BK_LAN_FILES_BODY_MAX-5U)want=BK_LAN_FILES_BODY_MAX-5U;
        int32_t got=bk_lan_files_client_read(client,s->transfer_share,remote,
                         s->transfer_done,buffer,want,&reported,&status);
        if(got<=0 || reported!=total || (uint32_t)got>want ||
           bk_file_write(fd,buffer,(uint32_t)got)!=got)goto close_client;
        br_sha256_update(&hash,buffer,(uint32_t)got);s->transfer_done+=(uint32_t)got;
    }
    br_sha256_out(&hash,actual);
    ok=!s->transfer_cancel && !bk_proc_exit_requested() && s->transfer_done==total &&
       !bk_memory_compare(expected,actual,sizeof(actual));
close_client:
    bk_lan_files_client_close(client);
    if(fd>=0) {
        bool finished=bk_file_finish_anchored(anchor,temp,destination,fd,ok);
        ok=ok && finished;fd=-1;
    }
    if(anchor>=0)bk_file_close(anchor);
done:
    return ok;
}
static void transfer_worker(void *arg) {
    neighborhood_t *s=arg;bk_lan_files_client_t *client=bk_sys_alloc(sizeof(*client));
    uint8_t *buffer=bk_sys_alloc(BK_LAN_FILES_BODY_MAX-5U);bool ok=false;
    if(client && buffer) {
        if(s->transfer_upload)ok=transfer_upload(s,client,buffer);
        else if(!s->transfer_batch)ok=transfer_download_one(s,client,buffer,s->transfer_local,s->transfer_remote_path);
        else {
            ok=true;
            for(uint32_t i=0;i<s->transfer_batch_count && ok && !s->transfer_cancel;i++) {
                char local[260],remote[256];const char *name=s->transfer_batch_names[i];
                uint32_t l=st_length(s->transfer_local),r=st_length(s->transfer_remote_path),n=st_length(name);
                if(!l || !n || l+n+2U>sizeof(local) || r+n+(r ? 2U : 1U)>sizeof(remote)) {ok=false;break;}
                st_copy(local,sizeof(local),s->transfer_local);
                if(local[l-1]!='/')st_append(local,sizeof(local),"/");
                st_append(local,sizeof(local),name);
                st_copy(remote,sizeof(remote),s->transfer_remote_path);
                if(r)st_append(remote,sizeof(remote),"/");
                st_append(remote,sizeof(remote),name);
                s->transfer_batch_index=i+1U;s->transfer_started=bk_sys_uptime_ms();
                ok=transfer_download_one(s,client,buffer,local,remote);
            }
        }
    }
    if(buffer)bk_sys_free(buffer);
    if(client)bk_sys_free(client);
    __sync_synchronize();s->transfer_state=s->transfer_cancel ? 4U : ok ? 2U : 3U;
}
static void transfer_paint(bk_gui_window_t *window,bk_gui_surface_t *surface,void *arg) {
    neighborhood_t *s=arg;bk_gui_rect_t c;char line[120],name[43];
    if(!bk_gui_window_content_rect(window,&c))return;
    bk_gui_surface_fill_rect(surface,c,ST_FACE);
    if(s->have_file_icon)bk_gui_surface_draw_image(surface,(bk_gui_rect_t){c.x+14,c.y+12,24,24},c,&s->file_icon);
    clipped_text(name,sizeof(name),s->transfer_name);
    if(s->transfer_batch)snprintf(line,sizeof(line),"Descargar archivos: %u / %u",s->transfer_batch_index,s->transfer_batch_count);
    else snprintf(line,sizeof(line),s->transfer_upload ? "Subir: %s" : "Descargar: %s",name);
    bk_gui_surface_draw_text(surface,c.x+48,c.y+12,line,ST_BLUE,0,false);
    snprintf(line,sizeof(line),s->transfer_upload ? "Destino: %s" : "Origen: %s",s->transfer_host);
    bk_gui_surface_draw_text(surface,c.x+48,c.y+29,line,ST_MUTED,0,false);
    bk_gui_surface_draw_text(surface,c.x+15,c.y+55,s->transfer_upload ? "Archivo local:" : s->transfer_batch ? "Carpeta:" : "Guardar en:",ST_TEXT,0,false);
    bk_gui_widget_set_bounds(window,s->transfer_path,(bk_gui_rect_t){100,48,c.w-116,24});
    uint32_t done=s->transfer_done,total=s->transfer_total;
    uint32_t percent=total ? (total>=100U ? done/(total/100U) : done*100U/total) : s->transfer_state==2 ? 100U : 0U;
    if(percent>100U)percent=100U;
    bk_gui_surface_draw_progress(surface,(bk_gui_rect_t){c.x+15,c.y+90,c.w-30,20},percent,BK_GUI_PROGRESS_CLASSIC,0);
    snprintf(line,sizeof(line),"%u / %u bytes",done,total);
    bk_gui_surface_draw_text(surface,c.x+15,c.y+118,line,ST_TEXT,0,false);
    const char *status=s->transfer_state==0 ? "El destino debe ser un archivo nuevo." :
        s->transfer_state==1 ? (s->transfer_phase==1 ? "Comprobando integridad del origen..." : s->transfer_upload ? "Subiendo..." : "Descargando...") :
        s->transfer_state==2 ? "Transferencia completa y verificada." :
        s->transfer_state==4 ? "Transferencia cancelada." : "Error, destino existente o conexion perdida.";
    bk_gui_surface_draw_text(surface,c.x+15,c.y+138,status,ST_MUTED,0,false);
    uint32_t seconds=(uint32_t)(bk_sys_uptime_ms()-s->transfer_started)/1000U;
    if(s->transfer_state==1 && seconds && done) {
        uint32_t rate=done/seconds;
        if(rate) {
            snprintf(line,sizeof(line),"%u bytes/s  |  Restante: %u s",rate,(total-done)/rate);
            bk_gui_surface_draw_text(surface,c.x+15,c.y+155,line,ST_MUTED,0,false);
        }
    }
    bk_gui_widget_set_bounds(window,s->transfer_start,(bk_gui_rect_t){c.w-205,c.h-36,88,24});
    bk_gui_widget_set_bounds(window,s->transfer_cancel_button,(bk_gui_rect_t){c.w-108,c.h-36,92,24});
}
static void create_transfer_window(neighborhood_t *s) {
    st_copy(s->transfer_share,sizeof(s->transfer_share),s->remote_share);
    st_copy(s->transfer_host,sizeof(s->transfer_host),s->remote_host);
    for(uint32_t i=0;i<4;i++)s->transfer_ip[i]=s->remote_ip[i];
    s->transfer_state=0;s->transfer_display_state=0;s->transfer_cancel=false;s->transfer_done=0;s->transfer_total=0;s->transfer_phase=0;
    s->transfer_window=bk_gui_create_window(s->desktop,170,130,480,240,"Transferencia de archivo");
    if(!s->transfer_window)return;
    s->transfer_path=bk_gui_create_textbox(s->desktop,s->transfer_window,(bk_gui_rect_t){100,48,360,24},s->transfer_local,255,callback);
    s->transfer_start=bk_gui_create_button(s->desktop,s->transfer_window,(bk_gui_rect_t){275,170,88,24},s->transfer_upload ? "Enviar" : "Guardar",callback);
    s->transfer_cancel_button=bk_gui_create_button(s->desktop,s->transfer_window,(bk_gui_rect_t){372,170,92,24},"Cancelar",callback);
    if(!s->transfer_path || !s->transfer_start || !s->transfer_cancel_button) {
        bk_gui_destroy_window(s->desktop,s->transfer_window);s->transfer_window=NULL;return;
    }
    bk_gui_set_window_content(s->transfer_window,transfer_paint,s);
    bk_gui_window_set_owner(s->transfer_window,bk_sys_getpid());
    bk_console_printf("[NETWORKVIEW] download-window\n");
    if(s->transfer_upload)bk_console_printf("[NETWORKVIEW] upload-window\n");
}
static void open_transfer(neighborhood_t *s) {
    if(s->transfer_window || s->remote_selected<0 || s->remote_selected>=(int)s->remote_count)return;
    const char *name=s->remote[s->remote_selected].name;
    uint32_t a=st_length(s->remote_path),b=st_length(name);
    if(a+b+(a ? 1U : 0U)>=sizeof(s->transfer_remote_path) || b+7U>=sizeof(s->transfer_local)) {
        st_copy(s->status,sizeof(s->status),"La ruta es demasiado larga.");return;
    }
    s->transfer_upload=false;s->transfer_batch=false;st_copy(s->transfer_name,sizeof(s->transfer_name),name);
    st_copy(s->transfer_remote_path,sizeof(s->transfer_remote_path),s->remote_path);
    if(a)st_append(s->transfer_remote_path,sizeof(s->transfer_remote_path),"/");
    st_append(s->transfer_remote_path,sizeof(s->transfer_remote_path),name);
    st_copy(s->transfer_local,sizeof(s->transfer_local),"/TEMP/");
    st_append(s->transfer_local,sizeof(s->transfer_local),name);
    create_transfer_window(s);
}
static void open_batch(neighborhood_t *s) {
    if(s->transfer_window || s->mode!=2)return;
    s->transfer_batch_count=0;s->transfer_batch_index=0;
    for(uint32_t i=0;i<s->remote_count;i++)if(s->remote_marked[i] && s->remote[i].type!=BK_FILE_NODE_DIRECTORY)
        st_copy(s->transfer_batch_names[s->transfer_batch_count++],sizeof(s->transfer_batch_names[0]),s->remote[i].name);
    if(!s->transfer_batch_count) {
        st_copy(s->status,sizeof(s->status),"Marque archivos en las casillas de la lista.");
        bk_gui_window_invalidate(s->window);return;
    }
    s->transfer_upload=false;s->transfer_batch=true;
    st_copy(s->transfer_name,sizeof(s->transfer_name),"Archivos marcados");
    st_copy(s->transfer_remote_path,sizeof(s->transfer_remote_path),s->remote_path);
    st_copy(s->transfer_local,sizeof(s->transfer_local),"/TEMP");
    create_transfer_window(s);
}
static void open_upload(neighborhood_t *s) {
    if(s->transfer_window || s->mode!=2)return;
    s->transfer_upload=true;s->transfer_batch=false;st_copy(s->transfer_name,sizeof(s->transfer_name),"Archivo local");
    st_copy(s->transfer_remote_path,sizeof(s->transfer_remote_path),s->remote_path);
    st_copy(s->transfer_local,sizeof(s->transfer_local),"/TEMP/");
    create_transfer_window(s);
}
static bool action_path(char *out,uint32_t capacity,const char *parent,const char *name) {
    uint32_t a=st_length(parent),b=st_length(name);
    if(!b || a+b+(a ? 1U : 0U)>=capacity || !bk_lan_string_valid(name,b,true))return false;
    for(uint32_t i=0;i<b;i++)if(name[i]=='/' || name[i]=='\\' || name[i]==':')return false;
    if((b==1 && name[0]=='.') || (b==2 && name[0]=='.' && name[1]=='.'))return false;
    st_copy(out,capacity,parent);if(a)st_append(out,capacity,"/");st_append(out,capacity,name);return true;
}
static void action_paint(bk_gui_window_t *window,bk_gui_surface_t *surface,void *arg) {
    neighborhood_t *s=arg;bk_gui_rect_t c;char line[120],name[44];
    if(!bk_gui_window_content_rect(window,&c))return;
    bk_gui_surface_fill_rect(surface,c,ST_FACE);
    clipped_text(name,sizeof(name),s->action_selected);
    if(s->action_kind==BK_LAN_FILES_REMOVE)snprintf(line,sizeof(line),"Eliminar '%s'?",name);
    else if(s->action_kind==BK_LAN_FILES_RENAME)snprintf(line,sizeof(line),"Nuevo nombre para '%s':",name);
    else st_copy(line,sizeof(line),"Nombre de la nueva carpeta:");
    bk_gui_surface_draw_text(surface,c.x+14,c.y+16,line,ST_TEXT,0,false);
    if(s->action_text)bk_gui_widget_set_bounds(window,s->action_text,(bk_gui_rect_t){14,42,c.w-28,24});
    bk_gui_widget_set_bounds(window,s->action_confirm,(bk_gui_rect_t){c.w-204,c.h-36,90,24});
    bk_gui_widget_set_bounds(window,s->action_cancel,(bk_gui_rect_t){c.w-106,c.h-36,92,24});
}
static void open_action(neighborhood_t *s,uint8_t kind) {
    if(s->action_window || s->job || s->mode!=2 || !(s->remote_share_flags&BK_LAN_FILES_SHARE_WRITE))return;
    if(kind!=BK_LAN_FILES_MKDIR && (s->remote_selected<0 || s->remote_selected>=(int)s->remote_count))return;
    s->action_kind=kind;
    st_copy(s->action_selected,sizeof(s->action_selected),kind==BK_LAN_FILES_MKDIR ? "" : s->remote[s->remote_selected].name);
    st_copy(s->action_parent,sizeof(s->action_parent),s->remote_path);
    st_copy(s->action_share,sizeof(s->action_share),s->remote_share);
    st_copy(s->action_host,sizeof(s->action_host),s->remote_host);
    for(uint32_t i=0;i<4;i++)s->action_ip[i]=s->remote_ip[i];
    s->action_window=bk_gui_create_window(s->desktop,200,150,400,165,
        kind==BK_LAN_FILES_MKDIR ? "Nueva carpeta" : kind==BK_LAN_FILES_RENAME ? "Renombrar" : "Eliminar");
    if(!s->action_window)return;
    s->action_text=kind==BK_LAN_FILES_REMOVE ? NULL :
        bk_gui_create_textbox(s->desktop,s->action_window,(bk_gui_rect_t){14,42,370,24},s->action_selected,255,callback);
    s->action_confirm=bk_gui_create_button(s->desktop,s->action_window,(bk_gui_rect_t){196,105,90,24},"Aceptar",callback);
    s->action_cancel=bk_gui_create_button(s->desktop,s->action_window,(bk_gui_rect_t){294,105,92,24},"Cancelar",callback);
    if(!s->action_confirm || !s->action_cancel || (kind!=BK_LAN_FILES_REMOVE && !s->action_text)) {
        bk_gui_destroy_window(s->desktop,s->action_window);s->action_window=NULL;return;
    }
    bk_gui_set_window_content(s->action_window,action_paint,s);bk_gui_window_set_owner(s->action_window,bk_sys_getpid());
    bk_console_printf("[NETWORKVIEW] action-dialog=%u\n",kind);
}
static void confirm_action(neighborhood_t *s) {
    char entered[256];entered[0]=0;
    if(s->job)return;
    if(s->action_text)bk_gui_widget_get_text(s->action_text,entered,sizeof(entered));
    if(!action_path(s->pending_source,sizeof(s->pending_source),s->action_parent,
                    s->action_kind==BK_LAN_FILES_MKDIR ? entered : s->action_selected) ||
       (s->action_kind==BK_LAN_FILES_RENAME &&
        !action_path(s->pending_destination,sizeof(s->pending_destination),s->action_parent,entered))) {
        (void)bk_gui_alert(BK_ALERT_WARNING,"Red","Nombre de archivo o carpeta no valido.",0);return;
    }
    for(uint32_t i=0;i<4;i++)s->pending_ip[i]=s->action_ip[i];
    st_copy(s->pending_share,sizeof(s->pending_share),s->action_share);
    st_copy(s->pending_host,sizeof(s->pending_host),s->action_host);
    s->pending_action=s->action_kind;
    bk_gui_close_window(s->action_window);begin_remote(s,3);
}
static void remote_properties(neighborhood_t *s) {
    if(s->remote_selected<0 || s->remote_selected>=(int)s->remote_count)return;
    bk_lan_files_entry_t *e=&s->remote[s->remote_selected];char message[384];
    snprintf(message,sizeof(message),"Nombre: %s\nTipo: %s\nTamano: %u bytes\nPermiso: %s",
             e->name,e->type==BK_FILE_NODE_DIRECTORY ? "Carpeta" : "Archivo",e->size,
             (s->remote_share_flags&BK_LAN_FILES_SHARE_WRITE) ? "Lectura y escritura" : "Solo lectura");
    (void)bk_gui_alert(BK_ALERT_INFO,"Propiedades",message,0);
}
static void open_remote_selected(neighborhood_t *s) {
    int index=s->remote_selected;
    if(s->job || index<0 || index>=(int)s->remote_count)return;
    if(s->remote[index].type!=BK_FILE_NODE_DIRECTORY){open_transfer(s);return;}
    remote_prepare(s);
    if(s->mode==1) {
        st_copy(s->pending_share,sizeof(s->pending_share),s->remote[index].name);
        s->pending_share_flags=s->remote[index].attributes;
        s->pending_path[0]=0;s->pending_offset=0;begin_remote(s,2);
    } else {
        uint32_t n=st_length(s->pending_path),m=st_length(s->remote[index].name);
        if(n+m+(n ? 1U : 0U)>=sizeof(s->pending_path))
            st_copy(s->status,sizeof(s->status),"La ruta es demasiado larga.");
        else {
            if(n)st_append(s->pending_path,sizeof(s->pending_path),"/");
            st_append(s->pending_path,sizeof(s->pending_path),s->remote[index].name);
            s->pending_offset=0;begin_remote(s,2);
        }
    }
}
static bool shortcut_on_local_network(const uint8_t address[4]) {
    bk_net_info_t net;uint32_t ip=0,local=0,mask=0;
    if(!bk_net_get_info(&net) || !net.configured || !net.link_up)return false;
    for(uint32_t i=0;i<4;i++) {ip=(ip<<8)|address[i];local=(local<<8)|net.address[i];mask=(mask<<8)|net.netmask[i];}
    uint32_t hostmask=~mask,host=ip&hostmask;
    return mask && !(hostmask&(hostmask+1U)) && (ip&mask)==(local&mask) && ip!=local &&
           address[0] && address[0]!=127U && address[0]<224U &&
           (hostmask<=1U || (host && host!=hostmask));
}
static bool shortcut_load(const char *path,bk_lan_shortcut_t *link) {
    uint8_t data[BK_LAN_SHORTCUT_MAX];uint32_t used=0;
    int fd=bk_file_open(path,BK_FILE_READ_ONLY);if(fd<0)return false;
    int32_t size=bk_file_size(fd);bool ok=size>=14 && size<=(int32_t)sizeof(data);
    while(ok && used<(uint32_t)size) {
        int n=bk_file_read(fd,data+used,(uint32_t)size-used);
        if(n<=0 || (uint32_t)n>(uint32_t)size-used){ok=false;break;}
        used+=(uint32_t)n;
    }
    bool closed=bk_file_close(fd);
    return ok && closed && used==(uint32_t)size && bk_lan_shortcut_decode(data,used,link);
}
static void create_shortcut(neighborhood_t *s) {
    bk_lan_shortcut_t link={0};
    if(!s->mode) {
        if(s->selected<0 || s->selected>=(int)s->current.count)return;
        const bk_lan_identity_t *peer=&s->current.peers[s->selected];
        for(uint32_t i=0;i<4;i++)link.address[i]=peer->ip[i];
        st_copy(link.host,sizeof(link.host),peer->name);
    } else {
        if(s->remote_selected<0 || s->remote_selected>=(int)s->remote_count ||
           s->remote[s->remote_selected].type!=BK_FILE_NODE_DIRECTORY)return;
        for(uint32_t i=0;i<4;i++)link.address[i]=s->remote_ip[i];
        st_copy(link.host,sizeof(link.host),s->remote_host);
        if(s->mode==1)st_copy(link.share,sizeof(link.share),s->remote[s->remote_selected].name);
        else {
            st_copy(link.share,sizeof(link.share),s->remote_share);
            if(!action_path(link.path,sizeof(link.path),s->remote_path,s->remote[s->remote_selected].name))return;
        }
    }
    uint8_t data[BK_LAN_SHORTCUT_MAX];uint32_t size=bk_lan_shortcut_encode(data,sizeof(data),&link);
    if(!size)return;
    char safe[21],temp[64],destination[96];uint32_t count=0;
    for(uint32_t i=0;link.host[i] && count<20U;i++) {
        uint8_t c=(uint8_t)link.host[i];
        safe[count++]=((c>='A'&&c<='Z') || (c>='a'&&c<='z') || (c>='0'&&c<='9') || c=='-' || c=='_') ? (char)c : '_';
    }
    safe[count]=0;
    uint32_t stamp=bk_sys_uptime_ms();
    int a=snprintf(temp,sizeof(temp),".BKLINK-%u-%u",bk_sys_getpid(),stamp);
    int b=snprintf(destination,sizeof(destination),"Red-%s-%u.LAN",safe,stamp);
    int anchor=bk_file_anchor_open("/SYSTEM/DESKTOP"),fd=-1;bool ok=false;
    if(anchor>=0 && a>0 && (uint32_t)a<sizeof(temp) && b>0 && (uint32_t)b<sizeof(destination)) {
        fd=bk_file_open_anchored(anchor,temp,BK_FILE_WRITE_ONLY|BK_FILE_CREATE|BK_FILE_EXCLUSIVE);
        if(fd>=0) {
            bool wrote=bk_file_write(fd,data,size)==(int)size;
            ok=bk_file_finish_anchored(anchor,temp,destination,fd,wrote) && wrote;
        }
    }
    if(anchor>=0)bk_file_close(anchor);
    if(ok)bk_gui_files_changed();
    st_copy(s->status,sizeof(s->status),ok ? "Acceso directo creado en el escritorio." : "No se pudo crear el acceso directo.");
    bk_gui_window_invalidate(s->window);
    bk_console_printf("[NETWORKVIEW] shortcut=%s\n",ok ? "PASS" : "FAIL");
}
static void callback(bk_gui_window_t *w UNUSED,uint32_t id) {
    neighborhood_t *s=active; if (!s) return;
    if(s->action_window && w==s->action_window) {
        if(id==bk_gui_widget_id(s->action_cancel))bk_gui_close_window(s->action_window);
        else if(id==bk_gui_widget_id(s->action_confirm))confirm_action(s);
        return;
    }
    if(s->transfer_window && w==s->transfer_window) {
        if(id==bk_gui_widget_id(s->transfer_cancel_button)) {
            if(s->transfer_state==1)s->transfer_cancel=true;
            else bk_gui_close_window(s->transfer_window);
        } else if(id==bk_gui_widget_id(s->transfer_start) && !s->transfer_state) {
            bk_gui_widget_get_text(s->transfer_path,s->transfer_local,sizeof(s->transfer_local));
            s->transfer_cancel=false;s->transfer_phase=0;s->transfer_state=1;
            s->transfer_started=bk_sys_uptime_ms();
            bk_gui_widget_set_enabled(s->transfer_start,false);
            bk_gui_widget_set_enabled(s->transfer_path,false);
            if(bk_proc_spawn_thread("lan-download",transfer_worker,s)<0)s->transfer_state=3;
            bk_gui_window_invalidate(s->transfer_window);
        }
        return;
    }
    if(s->property_window && w==s->property_window && s->property_close &&
       id==bk_gui_widget_id(s->property_close)) { bk_gui_close_window(s->property_window); return; }
    if (s->job) return;
    if(id==s->upload_id){open_upload(s);return;}
    if(id==s->mkdir_id){open_action(s,BK_LAN_FILES_MKDIR);return;}
    if(id==s->previous_id && s->mode==2 && s->remote_offset) {
        remote_prepare(s);s->pending_offset=s->remote_offset>LAN_REMOTE_ITEMS ? s->remote_offset-LAN_REMOTE_ITEMS : 0;
        begin_remote(s,2);return;
    }
    if(id==s->next_id && s->mode==2 && s->remote_limited) {
        remote_prepare(s);s->pending_offset=s->remote_offset+s->remote_count;
        begin_remote(s,2);return;
    }
    if (id==s->refresh_id) {if(s->mode)remote_again(s,s->mode);else begin(s,true,false);}
    else if (id==s->connect_id) {
        if(s->mode){remote_back(s);return;}
        char text[32]; bk_gui_widget_get_text(s->address,text,sizeof(text));
        if (!st_parse_ipv4(text,s->target)) {
            st_copy(s->status,sizeof(s->status),"Introduzca una IPv4 valida.");
            bk_gui_window_invalidate(s->window);
        } else begin(s,true,true);
    }
}
static void property_paint(bk_gui_window_t *w,bk_gui_surface_t *surface,void *arg) {
    neighborhood_t *s=arg;bk_gui_rect_t c;char ip[32],line[110],description[36];
    if(!bk_gui_window_content_rect(w,&c))return;
    bk_gui_surface_fill_rect(surface,c,ST_FACE);
    if(s->have_computer_icon)
        bk_gui_surface_draw_image(surface,(bk_gui_rect_t){c.x+16,c.y+13,32,32},c,&s->computer_icon);
    bk_gui_surface_draw_text(surface,c.x+58,c.y+17,s->property_peer.name,ST_BLUE,0,false);
    bk_gui_surface_draw_text(surface,c.x+58,c.y+34,"Equipo de la red local",ST_MUTED,0,false);
    st_draw_panel(surface,(bk_gui_rect_t){c.x+12,c.y+58,c.w-24,110},ST_PANEL);
    st_ipv4_text(ip,sizeof(ip),s->property_peer.ip);
    snprintf(line,sizeof(line),"Grupo: %s",s->property_peer.group);
    bk_gui_surface_draw_text(surface,c.x+22,c.y+68,line,ST_TEXT,0,false);
    snprintf(line,sizeof(line),"Direccion IP: %s",ip);
    bk_gui_surface_draw_text(surface,c.x+22,c.y+86,line,ST_TEXT,0,false);
    snprintf(line,sizeof(line),"Sistema: %s",s->property_peer.os);
    bk_gui_surface_draw_text(surface,c.x+22,c.y+104,line,ST_TEXT,0,false);
    clipped_text(description,sizeof(description),s->property_peer.description);
    snprintf(line,sizeof(line),"Descripcion: %s",description);
    bk_gui_surface_draw_text(surface,c.x+22,c.y+122,line,ST_TEXT,0,false);
    snprintf(line,sizeof(line),"Servicios anunciados: 0x%x",s->property_peer.services);
    bk_gui_surface_draw_text(surface,c.x+22,c.y+140,line,ST_TEXT,0,false);
    if(s->property_close)bk_gui_widget_set_bounds(w,s->property_close,(bk_gui_rect_t){c.w-102,c.h-36,88,24});
}
static void open_properties(neighborhood_t *s) {
    if(s->selected<0 || s->selected>=(int)s->current.count)return;
    s->property_peer=s->current.peers[s->selected];
    if(s->property_window && bk_gui_window_is_open(s->property_window)) {
        bk_gui_window_invalidate(s->property_window);
        bk_gui_focus_window(s->desktop,s->property_window);return;
    }
    s->property_window=bk_gui_create_window(s->desktop,190,125,430,250,"Propiedades del equipo");
    if(!s->property_window)return;
    s->property_close=bk_gui_create_button(s->desktop,s->property_window,
        (bk_gui_rect_t){315,186,88,24},"Cerrar",callback);
    if(!s->property_close){bk_gui_destroy_window(s->desktop,s->property_window);s->property_window=NULL;return;}
    bk_gui_set_window_content(s->property_window,property_paint,s);
    bk_gui_window_set_owner(s->property_window,bk_sys_getpid());
}
static void paint(bk_gui_window_t *w UNUSED,bk_gui_surface_t *surface,void *arg) {
    neighborhood_t *s=arg; bk_gui_rect_t c; char ip[32],line[160],group[20],name[22];
    if (!bk_gui_window_content_rect(s->window,&c)) return;
    bk_gui_surface_fill_rect(surface,c,ST_FACE);
    if(s->have_network_icon)
        bk_gui_surface_draw_image(surface,(bk_gui_rect_t){c.x+14,c.y+8,32,32},c,&s->network_icon);
    bk_gui_surface_draw_text(surface,c.x+55,c.y+11,"Entorno de red",ST_BLUE,0,false);
    bk_gui_surface_draw_text(surface,c.x+55,c.y+28,s->mode ? s->remote_host : "Equipos disponibles en la red local",ST_MUTED,0,false);
    bk_gui_rect_t list=list_rect(c);
    st_draw_panel(surface,list,ST_PANEL);
    bk_gui_surface_fill_rect(surface,(bk_gui_rect_t){list.x+2,list.y+2,list.w-4,LAN_LIST_HEADER-2},ST_FACE);
    bk_gui_surface_draw_text(surface,list.x+10,list.y+8,s->mode ? "Nombre" : "Grupo de trabajo",ST_TEXT,0,false);
    bk_gui_surface_draw_text(surface,list.x+200,list.y+8,s->mode ? "Tipo" : "Equipo",ST_TEXT,0,false);
    bk_gui_surface_draw_text(surface,list.x+403,list.y+8,s->mode ? "Tamano" : "Direccion IPv4",ST_TEXT,0,false);
    if(s->mode && !s->remote_count)
        bk_gui_surface_draw_text(surface,list.x+14,list.y+LAN_LIST_HEADER+14,
            s->mode==1 ? "No hay recursos para invitados." : "La carpeta esta vacia.",ST_MUTED,0,false);
    if(!s->mode && !s->current.count)
        bk_gui_surface_draw_text(surface,list.x+14,list.y+LAN_LIST_HEADER+14,
            s->available ? "No hay equipos descubiertos." : "Servicio LAN no disponible.",ST_MUTED,0,false);
    int rows=(list.h-LAN_LIST_HEADER-4)/LAN_ROW_HEIGHT;
    if(s->mode)for(int i=0;i<rows && i+s->scroll<(int)s->remote_count;i++) {
        int index=i+s->scroll,y=list.y+LAN_LIST_HEADER+2+i*LAN_ROW_HEIGHT;
        bk_lan_files_entry_t *item=&s->remote[index];
        if(index==s->remote_selected)bk_gui_surface_fill_rect(surface,(bk_gui_rect_t){list.x+2,y,list.w-4,LAN_ROW_HEIGHT},ST_SELECT);
        uint32_t color=index==s->remote_selected ? ST_SELECT_TXT : ST_TEXT;
        bool directory=item->type==BK_FILE_NODE_DIRECTORY;
        if(s->mode==2 && !directory) {
            bk_gui_surface_fill_rect(surface,(bk_gui_rect_t){list.x+6,y+9,12,12},ST_PANEL);
            bk_gui_surface_draw_rect(surface,(bk_gui_rect_t){list.x+6,y+9,12,12},ST_DARK);
            if(s->remote_marked[index])bk_gui_surface_draw_text(surface,list.x+8,y+10,"x",ST_TEXT,0,false);
        }
        if(directory && s->have_group_icon)bk_gui_surface_draw_image(surface,(bk_gui_rect_t){list.x+23,y+7,16,16},list,&s->group_icon);
        else if(!directory && s->have_file_icon)bk_gui_surface_draw_image(surface,(bk_gui_rect_t){list.x+23,y+7,16,16},list,&s->file_icon);
        clipped_text(name,sizeof(name),item->name);
        bk_gui_surface_draw_text(surface,list.x+45,y+10,name,color,0,false);
        bk_gui_surface_draw_text(surface,list.x+200,y+10,s->mode==1 ?
            (item->attributes&BK_LAN_FILES_SHARE_WRITE ? "Lectura y escritura" : "Solo lectura") :
            directory ? "Carpeta" : "Archivo",color,0,false);
        if(!directory){snprintf(line,sizeof(line),"%u bytes",item->size);bk_gui_surface_draw_text(surface,list.x+403,y+10,line,color,0,false);}
    }
    if(!s->mode)for (int i=0;i<rows && i+s->scroll<(int)s->current.count;i++) {
        int index=i+s->scroll,y=list.y+LAN_LIST_HEADER+2+i*LAN_ROW_HEIGHT; bk_lan_identity_t *p=&s->current.peers[index];
        if(index==s->selected) bk_gui_surface_fill_rect(surface,(bk_gui_rect_t){list.x+2,y,list.w-4,LAN_ROW_HEIGHT},ST_SELECT);
        uint32_t color=index==s->selected ? ST_SELECT_TXT : ST_TEXT;
        st_ipv4_text(ip,sizeof(ip),p->ip);
        clipped_text(group,sizeof(group),p->group);clipped_text(name,sizeof(name),p->name);
        if(s->have_group_icon)bk_gui_surface_draw_image(surface,(bk_gui_rect_t){list.x+8,y+7,16,16},list,&s->group_icon);
        if(s->have_computer_icon)bk_gui_surface_draw_image(surface,(bk_gui_rect_t){list.x+200,y+4,22,22},list,&s->computer_icon);
        bk_gui_surface_draw_text(surface,list.x+30,y+10,group,color,0,false);
        bk_gui_surface_draw_text(surface,list.x+228,y+10,name,color,0,false);
        bk_gui_surface_draw_text(surface,list.x+403,y+10,ip,color,0,false);
    }
    int y=list.y+list.h+8;
    if(s->mode) {
        snprintf(line,sizeof(line),"%s%s%s",s->remote_share,s->remote_path[0] ? " / " : "",s->remote_path);
        bk_gui_surface_draw_text(surface,c.x+16,y,s->mode==1 ? "Recursos compartidos" : line,ST_BLUE,0,false);
    } else if(s->selected>=0 && s->selected<(int)s->current.count) {
        bk_lan_identity_t *p=&s->current.peers[s->selected];
        snprintf(line,sizeof(line),"%s  |  %s",p->name,p->os);
        bk_gui_surface_draw_text(surface,c.x+16,y,line,ST_BLUE,0,false);
        snprintf(line,sizeof(line),"%s  |  servicios: 0x%x",p->description,p->services);
        bk_gui_surface_draw_text(surface,c.x+16,y+17,line,ST_TEXT,0,false);
    } else bk_gui_surface_draw_text(surface,c.x+16,y,"Seleccione un equipo para ver sus propiedades.",ST_MUTED,0,false);
    bk_gui_surface_draw_text(surface,c.x+16,y+37,s->status,ST_MUTED,0,false);
    bk_gui_widget_set_bounds(s->window,s->address,(bk_gui_rect_t){142,c.h-36,130,24});
    bk_gui_widget_set_bounds(s->window,s->upload_button,(bk_gui_rect_t){142,c.h-36,130,24});
    bk_gui_widget_set_bounds(s->window,s->mkdir_button,(bk_gui_rect_t){16,c.h-36,120,24});
    bk_gui_widget_set_bounds(s->window,s->previous_button,(bk_gui_rect_t){400,c.h-70,84,24});
    bk_gui_widget_set_bounds(s->window,s->next_button,(bk_gui_rect_t){490,c.h-70,90,24});
    bk_gui_widget_set_bounds(s->window,s->refresh,(bk_gui_rect_t){286,c.h-36,100,24});
    bk_gui_widget_set_bounds(s->window,s->connect,(bk_gui_rect_t){394,c.h-36,115,24});
    if(!s->mode)bk_gui_surface_draw_text(surface,c.x+16,c.y+c.h-30,"Direccion IPv4:",ST_TEXT,0,false);
    if(s->context_open) {
        bk_gui_rect_t menu={s->context_x,s->context_y,160,context_rows(s)*24};
        bk_gui_surface_fill_rect(surface,menu,ST_FACE);
        bk_gui_surface_draw_rect(surface,menu,ST_DARK);
        if(s->mode==2) {
            const char *labels[]={"Abrir / descargar","Renombrar...","Eliminar...","Propiedades","Crear acceso directo","Descargar marcados"};
            for(uint32_t i=0;i<6;i++)bk_gui_surface_draw_text(surface,menu.x+6,menu.y+6+(int)i*24,labels[i],
                ((i==1 || i==2) && !(s->remote_share_flags&BK_LAN_FILES_SHARE_WRITE)) ||
                (i==4 && s->remote_selected>=0 && s->remote[s->remote_selected].type!=BK_FILE_NODE_DIRECTORY) ? ST_MUTED : ST_TEXT,0,false);
        } else {
            bk_gui_surface_draw_text(surface,menu.x+6,menu.y+6,s->mode ? "Abrir" : "Propiedades",ST_TEXT,0,false);
            bk_gui_surface_draw_text(surface,menu.x+6,menu.y+30,"Crear acceso directo",ST_TEXT,0,false);
        }
    }
}
static uint8_t event(bk_gui_window_t *w UNUSED,const bk_gui_event_t *e,void *arg) {
    neighborhood_t *s=arg; bk_gui_rect_t c;
    if(!bk_gui_window_content_rect(s->window,&c)) return false;
    bk_gui_rect_t list=list_rect(c);
    if(e->type==BK_GUI_EVENT_KEY && e->key==BK_KEY_F5) { if(s->mode)remote_again(s,s->mode);else begin(s,true,false); return true; }
    if(e->type==BK_GUI_EVENT_KEY && e->key==BK_KEY_ENTER && bk_gui_widget_is_focused(s->window,s->address)) {
        callback(s->window,s->connect_id); return true;
    }
    if(e->type==BK_GUI_EVENT_KEY && e->key==BK_KEY_ESCAPE && s->context_open) {
        s->context_open=false;bk_gui_window_invalidate(s->window);return true;
    }
    if(e->type==BK_GUI_EVENT_MOUSE_UP && s->context_open) {
        bk_gui_rect_t menu={s->context_x,s->context_y,160,context_rows(s)*24};
        bool inside=st_rect_contains(menu,e->x,e->y);
        int item=inside ? (e->y-menu.y)/24 : -1;
        s->context_open=false;bk_gui_window_invalidate(s->window);
        if(s->mode==2 && item>=0) {
            if(item==0)open_remote_selected(s);
            else if(item==1)open_action(s,BK_LAN_FILES_RENAME);
            else if(item==2)open_action(s,BK_LAN_FILES_REMOVE);
            else if(item==3)remote_properties(s);
            else if(item==4)create_shortcut(s);
            else if(item==5)open_batch(s);
        } else if(s->mode==1 && item>=0) {
            if(item==0)open_remote_selected(s);else if(item==1)create_shortcut(s);
        } else if(!s->mode && item>=0 && s->selected>=0 && s->selected<(int)s->current.count) {
            if(item==0)open_properties(s);else if(item==1)create_shortcut(s);
        }
        return true;
    }
    if(e->type==BK_GUI_EVENT_MOUSE_UP && st_rect_contains(list,e->x,e->y)) {
        if(e->y<list.y+LAN_LIST_HEADER+2)return true;
        int index=s->scroll+(e->y-list.y-LAN_LIST_HEADER-2)/LAN_ROW_HEIGHT;
        if(s->mode) {
            if(index>=0 && index<(int)s->remote_count) {
                if(s->mode==2 && e->button!=2 && e->x>=list.x+4 && e->x<list.x+21 &&
                   s->remote[index].type!=BK_FILE_NODE_DIRECTORY) {
                    s->remote_marked[index]=!s->remote_marked[index];
                    s->last_click=0;bk_gui_window_invalidate(s->window);return true;
                }
                uint32_t now=bk_sys_uptime_ms();
                bool twice=e->button!=2 && index==s->remote_selected && s->last_click && (uint32_t)(now-s->last_click)<500U;
                s->last_click=now ? now : 1U;s->remote_selected=index;
                if(twice)open_remote_selected(s);
                if(e->button==2) {
                    s->context_x=e->x;s->context_y=e->y;
                    if(s->context_x+160>list.x+list.w)s->context_x=list.x+list.w-160;
                    if(s->context_y+context_rows(s)*24>list.y+list.h)s->context_y=list.y+list.h-context_rows(s)*24;
                    s->context_open=true;
                }
                bk_gui_window_invalidate(s->window);
            }
            return true;
        }
        if(index>=0 && index<(int)s->current.count) {
            uint32_t now=bk_sys_uptime_ms();
            if(index==s->selected && s->last_click && (uint32_t)(now-s->last_click)<500U && !s->job && e->button!=2) {
                for(uint32_t i=0;i<4;i++)s->pending_ip[i]=s->current.peers[index].ip[i];
                st_copy(s->pending_host,sizeof(s->pending_host),s->current.peers[index].name);
                s->pending_share[0]=0;s->pending_path[0]=0;begin_remote(s,1);
            }
            s->last_click=now ? now : 1U;
            s->selected=index;
            for(int i=0;i<6;i++) s->selected_mac[i]=s->current.peers[index].mac[i];
            if(e->button==2) {
                s->context_x=e->x; s->context_y=e->y;
                if(s->context_x+160>list.x+list.w)s->context_x=list.x+list.w-160;
                if(s->context_y+48>list.y+list.h)s->context_y=list.y+list.h-48;
                s->context_open=true;
            }
            bk_gui_window_invalidate(s->window);
        }
        return true;
    }
    if(e->type==BK_GUI_EVENT_MOUSE_WHEEL && st_rect_contains(list,e->x,e->y)) {
        int max=(int)(s->mode ? s->remote_count : s->current.count)-(list.h-LAN_LIST_HEADER-4)/LAN_ROW_HEIGHT; if(max<0)max=0;
        s->scroll += e->dy<0 ? 1 : -1;
        if(s->scroll<0)s->scroll=0;
        if(s->scroll>max)s->scroll=max;
        bk_gui_window_invalidate(s->window); return true;
    }
    return false;
}
void bleskernos_program_main(bk_gui_desktop_t *desktop) {
    neighborhood_t *s=bk_sys_alloc(sizeof(*s)); if(!s)return;
    st_zero(s,sizeof(*s));
    if(!desktop)desktop=bk_gui_desktop();
    if(!desktop){bk_sys_free(s);return;}
    s->desktop=desktop; s->selected=-1;s->remote_selected=-1;
    s->have_network_icon=bk_graphics_icon_load("KDE1/base/applnk/Settings/Information/network",&s->network_icon);
    s->have_group_icon=bk_graphics_icon_load("KDE1/base/pics/mini-folder_blue",&s->group_icon);
    s->have_computer_icon=bk_graphics_icon_load("32/InternetSettings",&s->computer_icon);
    s->have_file_icon=bk_graphics_icon_load("16/FileText",&s->file_icon);
    st_copy(s->status,sizeof(s->status),"Consultando servicio LAN...");
    s->window=bk_gui_create_window(desktop,70,50,660,430,"Entorno de red");
    if(!s->window){
        if(s->have_network_icon)bk_gui_image_free(&s->network_icon);
        if(s->have_group_icon)bk_gui_image_free(&s->group_icon);
        if(s->have_computer_icon)bk_gui_image_free(&s->computer_icon);
        if(s->have_file_icon)bk_gui_image_free(&s->file_icon);
        bk_sys_free(s);return;
    } active=s;
    s->refresh=bk_gui_create_button(desktop,s->window,(bk_gui_rect_t){286,350,100,24},"Actualizar",callback);
    s->address=bk_gui_create_textbox(desktop,s->window,(bk_gui_rect_t){142,394,130,24},"",31,callback);
    s->connect=bk_gui_create_button(desktop,s->window,(bk_gui_rect_t){394,350,115,24},"Buscar IP",callback);
    s->upload_button=bk_gui_create_button(desktop,s->window,(bk_gui_rect_t){142,350,130,24},"Subir archivo...",callback);
    s->mkdir_button=bk_gui_create_button(desktop,s->window,(bk_gui_rect_t){16,350,120,24},"Nueva carpeta",callback);
    s->previous_button=bk_gui_create_button(desktop,s->window,(bk_gui_rect_t){400,320,84,24},"Anterior",callback);
    s->next_button=bk_gui_create_button(desktop,s->window,(bk_gui_rect_t){490,320,90,24},"Siguiente",callback);
    if(!s->refresh || !s->address || !s->connect || !s->upload_button || !s->mkdir_button || !s->previous_button || !s->next_button) {
        active=NULL; bk_gui_destroy_window(desktop,s->window);
        if(s->have_network_icon)bk_gui_image_free(&s->network_icon);
        if(s->have_group_icon)bk_gui_image_free(&s->group_icon);
        if(s->have_computer_icon)bk_gui_image_free(&s->computer_icon);
        if(s->have_file_icon)bk_gui_image_free(&s->file_icon);
        bk_sys_free(s); return;
    }
    s->refresh_id=bk_gui_widget_id(s->refresh);s->connect_id=bk_gui_widget_id(s->connect);
    s->upload_id=bk_gui_widget_id(s->upload_button);bk_gui_widget_set_visible(s->window,s->upload_button,false);
    s->mkdir_id=bk_gui_widget_id(s->mkdir_button);bk_gui_widget_set_visible(s->window,s->mkdir_button,false);
    s->previous_id=bk_gui_widget_id(s->previous_button);s->next_id=bk_gui_widget_id(s->next_button);
    bk_gui_widget_set_visible(s->window,s->previous_button,false);bk_gui_widget_set_visible(s->window,s->next_button,false);
    bk_gui_set_window_content(s->window,paint,s);bk_gui_set_window_event_handler(s->window,event,s);
    bk_gui_set_window_min_size(s->window,600,360);
    bk_gui_window_set_owner(s->window,bk_sys_getpid());
    char launch_path[260];bk_lan_shortcut_t shortcut;
    bool has_argument=bk_proc_launch_arg_copy(launch_path,sizeof(launch_path)) && launch_path[0];
    if(has_argument && shortcut_load(launch_path,&shortcut) && shortcut_on_local_network(shortcut.address)) {
        bk_console_printf("[NETWORKVIEW] shortcut-open share=%s\n",shortcut.share[0] ? shortcut.share : "-");
        for(uint32_t i=0;i<4;i++)s->pending_ip[i]=shortcut.address[i];
        st_copy(s->pending_host,sizeof(s->pending_host),shortcut.host);
        st_copy(s->pending_share,sizeof(s->pending_share),shortcut.share);
        st_copy(s->pending_path,sizeof(s->pending_path),shortcut.path);
        s->pending_offset=0;begin_remote(s,shortcut.share[0] ? 4 : 1);
    } else if(has_argument) {
        st_copy(s->status,sizeof(s->status),"Acceso directo invalido o equipo fuera de la red local.");
        s->last_poll=bk_sys_uptime_ms();bk_gui_window_invalidate(s->window);
    } else begin(s,false,false);
    while(!bk_proc_exit_requested() && bk_gui_window_is_open(s->window)) {
        if(s->action_window && !bk_gui_window_is_open(s->action_window)) {
            bk_gui_destroy_window(desktop,s->action_window);s->action_window=NULL;s->action_text=NULL;
        }
        if(s->transfer_window && !bk_gui_window_is_open(s->transfer_window)) {
            if(s->transfer_state==1)s->transfer_cancel=true;
            else {bk_gui_destroy_window(desktop,s->transfer_window);s->transfer_window=NULL;}
        }
        if(s->transfer_window && bk_gui_window_is_open(s->transfer_window)) {
            uint32_t now=bk_sys_uptime_ms();
            if(s->transfer_state!=s->transfer_display_state) {
                s->transfer_display_state=s->transfer_state;
                if(s->transfer_state>=2) {
                    bk_gui_widget_set_text(s->transfer_cancel_button,"Cerrar");
                    bk_console_printf("[NETWORKVIEW] download-state=%u bytes=%u\n",s->transfer_state,s->transfer_done);
                    if(s->transfer_batch)bk_console_printf("[NETWORKVIEW] batch-state=%u files=%u\n",s->transfer_state,s->transfer_batch_index);
                    if(s->transfer_upload) {
                        bk_console_printf("[NETWORKVIEW] upload-state=%u bytes=%u\n",s->transfer_state,s->transfer_done);
                        if(s->transfer_state==2 && s->mode==2 && !s->job)remote_again(s,2);
                    }
                }
                bk_gui_window_invalidate(s->transfer_window);
            } else if(s->transfer_state==1 && (uint32_t)(now-s->transfer_last_draw)>=250U) {
                s->transfer_last_draw=now;bk_gui_window_invalidate(s->transfer_window);
            }
        }
        if(s->property_window && !bk_gui_window_is_open(s->property_window)) {
            bk_gui_destroy_window(desktop,s->property_window);s->property_window=NULL;s->property_close=NULL;
        }
        if(s->job==2) {
            __sync_synchronize();
            if(s->work_kind) {
                if(s->work_kind==3) {
                    bool success=s->remote_ok;s->job=0;
                    bk_console_printf("[NETWORKVIEW] action-result=%u status=%u\n",s->pending_action,s->action_result);
                    st_copy(s->status,sizeof(s->status),success ? "Operacion completada." :
                            s->action_result==BK_LAN_FILES_STATUS_DENIED ? "Acceso denegado." : "No se pudo completar la operacion.");
                    bk_gui_window_invalidate(s->window);
                    if(success && s->mode==2 && !bk_runtime_strcmp(s->remote_share,s->action_share) &&
                       !bk_runtime_strcmp(s->remote_path,s->action_parent))remote_again(s,2);
                    continue;
                }
                if(s->remote_ok) {
                    for(uint32_t i=0;i<s->remote_incoming_count;i++)s->remote[i]=s->remote_incoming[i];
                    s->remote_count=s->remote_incoming_count;s->remote_selected=-1;s->scroll=0;s->last_click=0;
                    st_zero(s->remote_marked,sizeof(s->remote_marked));
                    for(uint32_t i=0;i<4;i++)s->remote_ip[i]=s->pending_ip[i];
                    st_copy(s->remote_host,sizeof(s->remote_host),s->pending_host);
                    st_copy(s->remote_share,sizeof(s->remote_share),s->pending_share);
                    st_copy(s->remote_path,sizeof(s->remote_path),s->pending_path);
                    s->mode=s->work_kind==4 ? 2 : s->work_kind;
                    s->remote_share_flags=s->pending_share_flags;
                    s->remote_offset=s->mode==2 ? s->pending_offset : 0;
                    bk_console_printf("[NETWORKVIEW] remote-mode=%u count=%u\n",s->mode,s->remote_count);
                    bk_gui_widget_set_visible(s->window,s->address,false);
                    bk_gui_widget_set_visible(s->window,s->upload_button,s->mode==2);
                    bk_gui_widget_set_enabled(s->upload_button,(s->remote_share_flags&BK_LAN_FILES_SHARE_WRITE)!=0);
                    bk_gui_widget_set_visible(s->window,s->mkdir_button,s->mode==2);
                    bk_gui_widget_set_enabled(s->mkdir_button,(s->remote_share_flags&BK_LAN_FILES_SHARE_WRITE)!=0);
                    bk_gui_widget_set_visible(s->window,s->previous_button,s->mode==2 && s->remote_offset>0);
                    bk_gui_widget_set_visible(s->window,s->next_button,s->mode==2 && s->remote_limited);
                    bk_gui_widget_set_text(s->connect,"Volver");
                    if(s->mode==2 && s->remote_count)
                        snprintf(s->status,sizeof(s->status),"Elementos %u a %u%s",s->remote_offset+1U,s->remote_offset+s->remote_count,s->remote_limited ? "; hay mas." : ".");
                    else snprintf(s->status,sizeof(s->status),"%u elemento(s).",s->remote_count);
                } else st_copy(s->status,sizeof(s->status),"No se pudo abrir el recurso o el equipo no responde.");
                s->job=0;bk_gui_window_invalidate(s->window);continue;
            }
            bool changed=s->available!=s->incoming_ok || s->request;
            if (s->incoming_ok && !changed) {
                const uint8_t *a=(const uint8_t *)&s->current,*b=(const uint8_t *)&s->incoming;
                for (uint32_t i=0;i<sizeof(s->current);i++) if(a[i]!=b[i]) { changed=true; break; }
            }
            s->available=s->incoming_ok;
            if(s->available) {
                s->current=s->incoming; s->selected=-1;
                if(s->scroll>=(int)s->current.count) s->scroll=0;
                for(uint32_t i=0;i<s->current.count;i++) {
                    bool same=true;for(int j=0;j<6;j++) if(s->selected_mac[j]!=s->current.peers[i].mac[j])same=false;
                    if(same)s->selected=(int)i;
                }
                snprintf(s->status,sizeof(s->status),"%u equipo(s) encontrado(s).",s->current.count);
            } else { s->current.count=0;s->selected=-1;st_copy(s->status,sizeof(s->status),"Servicio LAN no disponible o consulta fallida."); }
            s->last_poll=bk_sys_uptime_ms();s->job=0;
            if(changed)bk_gui_window_invalidate(s->window);
        }
        if(!s->mode && !s->job && (uint32_t)(bk_sys_uptime_ms()-s->last_poll)>=2000U) begin(s,false,false);
        bk_sys_sleep_ms(50);
    }
    active=NULL;s->transfer_cancel=true;
    while(s->job==1 || s->transfer_state==1)bk_sys_sleep_ms(20);
    if(s->action_window)bk_gui_destroy_window(desktop,s->action_window);
    if(s->transfer_window)bk_gui_destroy_window(desktop,s->transfer_window);
    if(s->property_window)bk_gui_destroy_window(desktop,s->property_window);
    bk_gui_destroy_window(desktop,s->window);
    if(s->have_network_icon)bk_gui_image_free(&s->network_icon);
    if(s->have_group_icon)bk_gui_image_free(&s->group_icon);
    if(s->have_computer_icon)bk_gui_image_free(&s->computer_icon);
    if(s->have_file_icon)bk_gui_image_free(&s->file_icon);
    bk_sys_free(s);
}
