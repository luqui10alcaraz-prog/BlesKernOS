#include "control_common.h"
#include "sdk/include/bleskernos_lan.h"
#include "sdk/include/bleskernos_lan_shares.h"
typedef struct {
    gui_desktop_t *desktop;
    gui_window_t *window;
    gui_widget_t *fields[5], *mode, *profile_button;
    uint32_t profile;
    bool load;
    bool dhcp, apply, diagnose, ping;
    volatile uint32_t busy;
    bool result;
    uint32_t operation, job_profile;
    bool job_dhcp;
    char job_ip[5][32];
    uint8_t job_target[4];
    uint32_t job_rtt;
    char saved_ip[5][32], saved_identity[3][64];
    bool saved_dhcp, saved_visible, profile_selected;
    uint8_t tab, widget_count;
    gui_widget_t *widgets[40], *identity[3], *visible_button, *service_button, *autostart_button, *peer_address;
    uint8_t widget_tabs[40];
    bool visible, exit_after, auto_loaded, auto_value, auto_saved;
    uint32_t peer_count;
    uint32_t pci_count, pci_offset;
    bk_pci_info_t pci[2];
    char status[160];
    net_info_t info;
    bk_net_counters_t counters;
    uint8_t secondary_dns[4];
    bk_lan_shares_t shares;
    int share_selected;
    bool share_guest,share_write;
    bool files_running,files_connections_known;
    uint32_t files_connections;
    gui_widget_t *share_name,*share_root,*share_description,*share_guest_button,*share_write_button,*share_service_button;
} profile_t;
static profile_t *active;
static const cpl_tab_spec_t tabs[]={{"Configuracion",105},{"Identificacion",108},{"TCP/IP",70},{"Compartir",82},{"Estado",72}};
static gui_widget_t *add_tab(profile_t *p, gui_widget_t *widget, uint8_t tab) {
    if (widget && p->widget_count<40) { p->widgets[p->widget_count]=widget; p->widget_tabs[p->widget_count++]=tab; }
    return widget;
}
static void tab_visibility(profile_t *p) {
    for (uint32_t i=0;i<p->widget_count;i++) p->widgets[i]->visible=p->widget_tabs[i]==p->tab;
}
static void show_tcpip(gui_window_t *w UNUSED,uint32_t id UNUSED) {
    if (!active) return;
    active->tab=2; tab_visibility(active); bk_gui_window_invalidate(active->window);
}
static void show_status(gui_window_t *w UNUSED,uint32_t id UNUSED) {
    if (!active) return;
    active->tab=4; tab_visibility(active); bk_gui_window_invalidate(active->window);
}
static void share_select(profile_t *p,int index) {
    p->share_selected=index;
    if(index>=0 && index<(int)p->shares.count) {
        const bk_lan_share_t *s=&p->shares.entries[index];
        bk_gui_widget_set_text(p->share_name,s->name);bk_gui_widget_set_text(p->share_root,s->root);
        bk_gui_widget_set_text(p->share_description,s->description);
        p->share_guest=(s->flags&BK_LAN_SHARE_GUEST)!=0;p->share_write=(s->flags&BK_LAN_SHARE_WRITE)!=0;
    } else {
        bk_gui_widget_set_text(p->share_name,"");bk_gui_widget_set_text(p->share_root,"");
        bk_gui_widget_set_text(p->share_description,"");p->share_guest=false;p->share_write=false;
    }
    bk_gui_widget_set_text(p->share_guest_button,p->share_guest ? "Invitados: si" : "Invitados: no");
    bk_gui_widget_set_text(p->share_write_button,p->share_write ? "Lectura y escritura" : "Solo lectura");
    bk_gui_window_invalidate(p->window);
}
static bool network_event(gui_window_t *w,const gui_event_t *event,void *context) {
    profile_t *p=context;
    if (event->type==GUI_EVENT_MOUSE_DOWN && event->button==MOUSE_LEFT_BUTTON) {
        int tab=cpl_hit_tab(bk_gui_window_content_rect_raw(w),tabs,5,12,8,event->x,event->y);
        if (tab>=0) { p->tab=(uint8_t)tab; tab_visibility(p); bk_gui_window_invalidate(w); return true; }
        if(p->tab==3) {
            gui_rect_t c=bk_gui_window_content_rect_raw(w);
            int x=event->x-c.x,y=event->y-c.y;
            if(x>=24 && x<c.w-24 && y>=228 && y<300) {
                int index=(x>=c.w/2 ? 4 : 0)+(y-228)/18;
                if(index<(int)p->shares.count)share_select(p,index);
                return true;
            }
        }
    }
    return false;
}
static bool service_entry(bk_startup_info_t *entry) {
    for (uint32_t i=0;i<bk_startup_count();i++)
        if (bk_startup_get(i,entry) && !bk_runtime_strcmp(entry->path,"/SYSTEM/SERVICES/LAND.BEX")) return true;
    return false;
}
static void scan_adapters(profile_t *p) {
    p->pci_count=0;
    for (uint32_t i=0;i<bk_device_pci_count();i++) {
        bk_pci_info_t device;
        if (!bk_device_pci_info(i,&device) || device.class_code!=0x02U) continue;
        if (p->pci_count>=p->pci_offset && p->pci_count<p->pci_offset+2U)
            p->pci[p->pci_count-p->pci_offset]=device;
        p->pci_count++;
    }
}
static void next_adapters(gui_window_t *w UNUSED,uint32_t id UNUSED) {
    if (!active || active->pci_count<=2) return;
    active->pci_offset=(active->pci_offset+2U)%active->pci_count;
    scan_adapters(active); bk_gui_window_invalidate(active->window);
}
static void service_refresh(profile_t *p) {
    bk_startup_info_t e;
    if (!service_entry(&e)) {
        bk_gui_widget_set_text(p->service_button,"Servicio no disponible");
        bk_gui_widget_set_text(p->autostart_button,"Inicio no disponible"); return;
    }
    bk_gui_widget_set_text(p->service_button,e.pid ? "Detener servicio LAN" : "Iniciar servicio LAN");
    if (!p->auto_loaded) { p->auto_loaded=true; p->auto_value=p->auto_saved=e.enabled!=0; }
    bk_gui_widget_set_text(p->autostart_button,p->auto_value ? "Inicio automatico: si" : "Inicio automatico: no");
}
static void service_toggle(gui_window_t *w UNUSED,uint32_t id UNUSED) {
    bk_startup_info_t e; if (!active || !service_entry(&e)) return;
    bool ok=bk_service_control(e.id,e.pid ? BK_SERVICE_STOP : BK_SERVICE_START);
    bk_runtime_strcpy(active->status,ok ? "Solicitud enviada al administrador de servicios." : "No se pudo cambiar el estado del servicio.");
    bk_gui_window_invalidate(active->window);
}
static void autostart_toggle(gui_window_t *w UNUSED,uint32_t id UNUSED) {
    bk_startup_info_t e; if (!active || !service_entry(&e)) return;
    active->auto_value=!active->auto_value;
    bk_runtime_strcpy(active->status,"Aplicar guarda el inicio automatico.");
    service_refresh(active); bk_gui_window_invalidate(active->window);
}
static void visible_toggle(gui_window_t *w UNUSED,uint32_t id UNUSED) {
    if (!active) return;
    active->visible=!active->visible;
    bk_gui_widget_set_text(active->visible_button,active->visible ? "Visible en la red: si" : "Visible en la red: no");
}
static void close_panel(gui_window_t *w UNUSED,uint32_t id UNUSED) {
    if (active && !active->busy) bk_gui_close_window(active->window);
}
static void accept(gui_window_t *w UNUSED,uint32_t id UNUSED) {
    if (active && !active->busy) { active->exit_after=true; active->apply=true; }
}
static bool parse_ipv4(const char *s,uint8_t out[4]) {
    for (uint32_t i=0;i<4;i++) {
        uint32_t n=0,digits=0;
        while (*s>='0' && *s<='9') { n=n*10U+(uint32_t)(*s++-'0'); if (++digits>3 || n>255U) return false; }
        if (!digits) return false;
        out[i]=(uint8_t)n;
        if (i<3) { if (*s++!='.') return false; } else if (*s) return false;
    }
    return true;
}
static void request_discovery(gui_window_t *w UNUSED,uint32_t id UNUSED) {
    if (!active) return;
    bk_startup_info_t service;
    if (!service_entry(&service) || service.state!=BK_SERVICE_RUNNING) {
        bk_runtime_strcpy(active->status,"El servicio LAN no esta en ejecucion.");
        bk_gui_window_invalidate(active->window); return;
    }
    char address[32],temp[64]; bk_lan_request_t request={0};
    bk_gui_widget_get_text(active->peer_address,address,sizeof(address));
    if (address[0] && !parse_ipv4(address,request.address)) {
        bk_runtime_strcpy(active->status,"Direccion IPv4 invalida."); bk_gui_window_invalidate(active->window); return;
    }
    request.version=BK_LAN_REQUEST_VERSION; request.size=sizeof(request);
    request.client_pid=bk_sys_getpid(); request.nonce=bk_sys_uptime_ms();
    snprintf(temp,sizeof(temp),"/TEMP/LAN-%u.NEW",request.client_pid);
    bool ok=bk_file_write_all(temp,&request,sizeof(request)) && bk_file_rename(temp,BK_LAN_REQUEST_PATH);
    bk_runtime_strcpy(active->status,ok ? "Solicitud de descubrimiento enviada al servicio." : "No se pudo enviar la solicitud al servicio.");
    bk_gui_window_invalidate(active->window);
}
static void mode(gui_window_t *w UNUSED, uint32_t id UNUSED) {
    if (!active)
        return;
    active->dhcp = !active->dhcp;
    bk_gui_widget_set_text(active->mode, active->dhcp ? "DHCP automatico" : "IP fija");
}
static void profile(gui_window_t *w UNUSED, uint32_t id UNUSED) {
    if (active) {
        active->profile = (active->profile + 1) % 3;
        active->profile_selected = true;
        active->load = true;
        char label[24];
        snprintf(label, sizeof(label), "Perfil %u", active->profile + 1);
        bk_gui_widget_set_text(active->profile_button, label);
    }
}
static void apply(gui_window_t *w UNUSED, uint32_t id UNUSED) {
    if (active)
        active->apply = true;
}
static void renew_dhcp(gui_window_t *w UNUSED,uint32_t id UNUSED) {
    if (!active || active->busy) return;
    active->dhcp=true;
    bk_gui_widget_set_text(active->mode,"DHCP automatico");
    active->apply=true;
}
static void diagnose(gui_window_t *w UNUSED, uint32_t id UNUSED) {
    if (active)
        active->diagnose = true;
}
static void ping_target(gui_window_t *w UNUSED,uint32_t id UNUSED) {
    if (active) active->ping=true;
}
static void identity_load(profile_t *p) {
    char name[32], group[32]="WORKGROUP", description[64]="";
    snprintf(name,sizeof(name),"BLESK-%02X%02X%02X",p->info.mac[3],p->info.mac[4],p->info.mac[5]);
    p->visible=true;
    void *raw=NULL; uint32_t size=0;
    if (bk_file_read_all(BK_LAN_CONFIG_PATH,&raw,&size) && raw) {
        if (size<=1024) {
            const char *s=raw;
            for (uint32_t pos=0;pos<size;) {
                uint32_t begin=pos,eq=pos;
                while (pos<size && s[pos]!='\n' && s[pos]!='\r') pos++;
                while (eq<pos && s[eq]!='=') eq++;
                uint32_t k=eq-begin,n=eq<pos ? pos-eq-1U : 0;
                const char *v=s+(eq<pos ? eq+1U : pos); char *target=NULL; uint32_t cap=0; bool required=true;
                if (k==4 && !bk_runtime_strncmp(s+begin,"name",4)) { target=name; cap=sizeof(name); }
                else if (k==5 && !bk_runtime_strncmp(s+begin,"group",5)) { target=group; cap=sizeof(group); }
                else if (k==11 && !bk_runtime_strncmp(s+begin,"description",11)) { target=description; cap=sizeof(description); required=false; }
                else if (k==7 && !bk_runtime_strncmp(s+begin,"visible",7) && n==1 && (v[0]=='0'||v[0]=='1')) p->visible=v[0]=='1';
                if (target && n<cap && bk_lan_string_valid(v,n,required)) { for(uint32_t i=0;i<n;i++) target[i]=v[i]; target[n]=0; }
                while (pos<size && (s[pos]=='\n'||s[pos]=='\r')) pos++;
            }
        }
        bk_sys_free(raw);
    }
    bk_gui_widget_set_text(p->identity[0],name); bk_gui_widget_set_text(p->identity[1],group);
    bk_gui_widget_set_text(p->identity[2],description);
    bk_gui_widget_set_text(p->visible_button,p->visible ? "Visible en la red: si" : "Visible en la red: no");
    bk_runtime_strcpy(p->saved_identity[0],name);
    bk_runtime_strcpy(p->saved_identity[1],group);
    bk_runtime_strcpy(p->saved_identity[2],description);
    p->saved_visible=p->visible;
}
static bool identity_save(profile_t *p) {
    char name[32],group[32],description[64],data[256];
    bk_gui_widget_get_text(p->identity[0],name,sizeof(name));
    bk_gui_widget_get_text(p->identity[1],group,sizeof(group));
    bk_gui_widget_get_text(p->identity[2],description,sizeof(description));
    uint32_t a=bk_runtime_strlen(name), b=bk_runtime_strlen(group), c=bk_runtime_strlen(description);
    if (!bk_lan_string_valid(name,a,true) || !bk_lan_string_valid(group,b,true) ||
        !bk_lan_string_valid(description,c,false)) return false;
    int n=snprintf(data,sizeof(data),"name=%s\ngroup=%s\ndescription=%s\nvisible=%u\n",name,group,description,p->visible ? 1U : 0U);
    bool ok=n>0 && (uint32_t)n<sizeof(data) &&
        bk_file_write_all(BK_LAN_CONFIG_PATH ".NEW",data,(uint32_t)n) &&
        bk_file_rename(BK_LAN_CONFIG_PATH ".NEW",BK_LAN_CONFIG_PATH);
    if (ok) {
        bk_runtime_strcpy(p->saved_identity[0],name); bk_runtime_strcpy(p->saved_identity[1],group);
        bk_runtime_strcpy(p->saved_identity[2],description); p->saved_visible=p->visible;
    }
    return ok;
}
static bool files_service_entry(bk_startup_info_t *entry) {
    for(uint32_t i=0;i<bk_startup_count();i++)
        if(bk_startup_get(i,entry) && !bk_runtime_strcmp(entry->path,"/SYSTEM/SERVICES/LANFILES.BEX"))return true;
    return false;
}
static void files_status_refresh(profile_t *p) {
    bk_startup_info_t service;bk_lan_files_status_t status={0};
    p->files_running=files_service_entry(&service) && service.state==BK_SERVICE_RUNNING;
    p->files_connections_known=false;
    if(!p->files_running)return;
    int fd=bk_file_open(BK_LAN_FILES_STATUS_PATH,VFS_O_RDONLY);
    if(fd<0)return;
    bool ok=bk_file_size(fd)==(int32_t)sizeof(status) && bk_file_read(fd,&status,sizeof(status))==(int)sizeof(status);
    if(!bk_file_close(fd))ok=false;
    if(ok && status.version==BK_LAN_FILES_STATUS_VERSION && status.size==sizeof(status) &&
       status.publisher_pid==service.pid && status.active_connections<=3U) {
        p->files_connections_known=true;p->files_connections=status.active_connections;
    }
}
static bool shares_load(profile_t *p) {
    p->shares.enabled=false;p->shares.count=0;
    int fd=bk_file_open(BK_LAN_SHARES_CONFIG,VFS_O_RDONLY);
    if(fd<0)return true;
    int32_t length=bk_file_size(fd);bool ok=false;
    if(length>=8 && length<=(int32_t)BK_LAN_SHARES_DATA_MAX) {
        uint8_t *data=bk_sys_alloc((uint32_t)length);
        if(data) {
            uint32_t used=0;
            while(used<(uint32_t)length) {
                int n=bk_file_read(fd,data+used,(uint32_t)length-used);
                if(n<=0 || (uint32_t)n>(uint32_t)length-used)break;
                used+=(uint32_t)n;
            }
            ok=used==(uint32_t)length && bk_lan_shares_decode(data,used,&p->shares);
            bk_sys_free(data);
        }
    }
    bool closed=bk_file_close(fd);ok=ok && closed;
    if(!ok){p->shares.enabled=false;p->shares.count=0;}
    return ok;
}
static bool shares_save(profile_t *p) {
    uint8_t *data=bk_sys_alloc(BK_LAN_SHARES_DATA_MAX);
    if(!data)return false;
    uint32_t length=bk_lan_shares_encode(data,BK_LAN_SHARES_DATA_MAX,&p->shares);
    char temp[96];int n=snprintf(temp,sizeof(temp),"/SYSTEM/USER/CONFIG/SHARES-%u.NEW",bk_sys_getpid());
    bool ok=length && n>0 && (uint32_t)n<sizeof(temp) && bk_file_write_all(temp,data,length);
    bk_sys_free(data);
    if(ok)ok=bk_file_rename(temp,BK_LAN_SHARES_CONFIG);
    if(!ok && n>0 && (uint32_t)n<sizeof(temp))(void)bk_file_remove(temp);
    return ok;
}
static void share_new(gui_window_t *w UNUSED,uint32_t id UNUSED) {if(active)share_select(active,-1);}
static void share_guest_toggle(gui_window_t *w UNUSED,uint32_t id UNUSED) {
    if(!active)return;
    active->share_guest=!active->share_guest;
    bk_gui_widget_set_text(active->share_guest_button,active->share_guest ? "Invitados: si" : "Invitados: no");
}
static void share_write_toggle(gui_window_t *w UNUSED,uint32_t id UNUSED) {
    if(!active)return;
    active->share_write=!active->share_write;
    bk_gui_widget_set_text(active->share_write_button,active->share_write ? "Lectura y escritura" : "Solo lectura");
}
static void share_store(gui_window_t *w UNUSED,uint32_t id UNUSED) {
    profile_t *p=active;if(!p)return;
    bk_lan_share_t candidate={0};vfs_dir_entry_t entry;
    bk_gui_widget_get_text(p->share_name,candidate.name,sizeof(candidate.name));
    bk_gui_widget_get_text(p->share_root,candidate.root,sizeof(candidate.root));
    bk_gui_widget_get_text(p->share_description,candidate.description,sizeof(candidate.description));
    candidate.flags=(p->share_guest ? BK_LAN_SHARE_GUEST : 0U)|(p->share_write ? BK_LAN_SHARE_WRITE : 0U);
    if(!bk_lan_share_valid(&candidate) || !bk_file_stat(candidate.root,&entry) || entry.type!=VFS_NODE_DIR) {
        bk_runtime_strcpy(p->status,"Indique un nombre valido y una carpeta existente (no una unidad completa).");
        bk_gui_window_invalidate(p->window);return;
    }
    int anchor=bk_file_anchor_open(candidate.root);
    if(anchor<0) {
        bk_runtime_strcpy(p->status,"No se puede publicar esa carpeta o una unidad completa.");
        bk_gui_window_invalidate(p->window);return;
    }
    bk_file_close(anchor);
    int index=p->share_selected;
    if(index<0)index=p->shares.count;
    if(index>=BK_LAN_SHARES_MAX){bk_runtime_strcpy(p->status,"No hay espacio para mas recursos.");return;}
    for(uint32_t i=0;i<p->shares.count;i++)if((int)i!=index && bk_lan_share_name_equal(candidate.name,p->shares.entries[i].name)) {
        bk_runtime_strcpy(p->status,"Ya existe un recurso con ese nombre.");bk_gui_window_invalidate(p->window);return;
    }
    bk_lan_shares_t *backup=bk_sys_alloc(sizeof(*backup));if(!backup)return;
    *backup=p->shares;p->shares.entries[index]=candidate;
    if(index==(int)p->shares.count)p->shares.count++;
    bool saved=shares_save(p);
    kprintf("[NETWORKCPL] share-save=%u\n",saved);
    if(saved)bk_gui_files_changed();
    if(!saved)p->shares=*backup;
    bk_sys_free(backup);
    bk_runtime_strcpy(p->status,saved ? "Recurso guardado." : "No se pudo guardar el recurso.");
    if(saved)share_select(p,index);else bk_gui_window_invalidate(p->window);
}
static void share_remove(gui_window_t *w UNUSED,uint32_t id UNUSED) {
    profile_t *p=active;if(!p || p->share_selected<0 || p->share_selected>=(int)p->shares.count)return;
    bk_lan_shares_t *backup=bk_sys_alloc(sizeof(*backup));if(!backup)return;*backup=p->shares;
    for(uint32_t i=(uint32_t)p->share_selected+1U;i<p->shares.count;i++)p->shares.entries[i-1U]=p->shares.entries[i];
    p->shares.count--;
    bool saved=shares_save(p);if(!saved)p->shares=*backup;else bk_gui_files_changed();bk_sys_free(backup);
    bk_runtime_strcpy(p->status,saved ? "Recurso eliminado." : "No se pudo eliminar el recurso.");
    if(saved)share_select(p,-1);else bk_gui_window_invalidate(p->window);
}
static void share_service_toggle(gui_window_t *w UNUSED,uint32_t id UNUSED) {
    profile_t *p=active;bk_startup_info_t service;if(!p)return;
    if(!files_service_entry(&service)){bk_runtime_strcpy(p->status,"Servicio de archivos no instalado.");bk_gui_window_invalidate(p->window);return;}
    bool old=p->shares.enabled;p->shares.enabled=!old;
    if(!shares_save(p)){p->shares.enabled=old;bk_runtime_strcpy(p->status,"No se pudo guardar la configuracion.");}
    else {
        service.enabled=p->shares.enabled;
        bool ok=bk_startup_save(&service);
        if(ok && p->shares.enabled && !service.pid)ok=bk_service_control(service.id,BK_SERVICE_START);
        if(ok && !p->shares.enabled && service.pid)ok=bk_service_control(service.id,BK_SERVICE_STOP);
        kprintf("[NETWORKCPL] share-service=%u result=%u\n",p->shares.enabled,ok);
        bk_runtime_strcpy(p->status,ok ? "Configuracion aplicada." : "Configuracion guardada; revise el estado del servicio.");
    }
    bk_gui_widget_set_text(p->share_service_button,p->shares.enabled ? "Archivos: activados" : "Archivos: desactivados");
    bk_gui_window_invalidate(p->window);
}
static bool identity_changed(profile_t *p) {
    char value[64];
    if (p->visible!=p->saved_visible) return true;
    for (uint32_t i=0;i<3;i++) {
        bk_gui_widget_get_text(p->identity[i],value,sizeof(value));
        if (bk_runtime_strcmp(value,p->saved_identity[i])) return true;
    }
    return false;
}
/* Network operations can wait for packets for several seconds. Keep them off
 * the window event loop; only the window thread touches widgets or status. */
static void network_job(void *argument) {
    profile_t *p = argument;
    if (p->operation == 1)
        p->result = bk_network_profile_apply_v2(p->job_profile, p->job_dhcp,
            p->job_ip[0], p->job_ip[1], p->job_ip[2], p->job_ip[3],p->job_ip[4]);
    else if (p->operation==2) {
        uint8_t ip[4];
        p->result = bk_net_resolve("example.com", ip, 4000);
    } else p->result=bk_net_ping(p->job_target,4000,&p->job_rtt);
    __sync_synchronize();
    p->busy = 2;
}
static void paint(gui_window_t *w, gui_surface_t *s, void *context) {
    profile_t *p = context;
    gui_rect_t c = bk_gui_window_content_rect_raw(w);
    gui_rect_t page={c.x+8,c.y+30,c.w-16,c.h-110}; char line[160];
    cpl_draw_tabs(s,c,tabs,5,p->tab,page,12,8);
    if (p->tab==0) {
        snprintf(line,sizeof(line),"Adaptador activo: %s",p->info.device[0] ? p->info.device : "no detectado");
        cpl_draw_text_clipped(s,(gui_rect_t){c.x+24,c.y+60,c.w-48,20},line,CPL_TEXT);
        cpl_draw_text_wrapped(s,(gui_rect_t){c.x+24,c.y+90,c.w-48,48},p->info.stack_ready ? "Componentes: Ethernet, IPv4, TCP, UDP, DHCP, DNS y descubrimiento LAN." : "Pila TCP/IP no disponible; revise el controlador y el modulo de red.",CPL_TEXT,16,3);
        snprintf(line,sizeof(line),"Adaptadores PCI: %u de %u",p->pci_count ? p->pci_offset+1 : 0,p->pci_count);
        cpl_draw_text_clipped(s,(gui_rect_t){c.x+24,c.y+235,240,18},line,CPL_TEXT);
        for (uint32_t i=0;i<2 && p->pci_offset+i<p->pci_count;i++) {
            snprintf(line,sizeof(line),"PCI %u:%u.%u  fabricante %04X  dispositivo %04X",p->pci[i].bus,p->pci[i].slot,p->pci[i].function,p->pci[i].vendor_id,p->pci[i].device_id);
            cpl_draw_text_clipped(s,(gui_rect_t){c.x+24,c.y+255+(int)i*18,c.w-48,18},line,CPL_TEXT);
        }
        cpl_draw_text_wrapped(s,(gui_rect_t){c.x+24,c.y+300,c.w-48,40},"Solo un adaptador puede estar activo; seleccion y desactivacion individual no disponibles.",CPL_SHADOW,16,2);
    } else if (p->tab==1) {
        const char *labels[]={"Equipo", "Grupo de trabajo", "Descripcion"};
        for (int i=0;i<3;i++) cpl_draw_text_clipped(s,(gui_rect_t){c.x+24,c.y+66+i*42,140,18},labels[i],CPL_TEXT);
        cpl_draw_text_clipped(s,(gui_rect_t){c.x+24,c.y+251,c.w-48,20},"Sistema: BlesKernOS 0.10",CPL_TEXT);
    } else if (p->tab==2) {
        const char *names[]={"Direccion IP", "Mascara", "Gateway", "DNS principal", "DNS alternativo"};
        for (int i=0;i<5;i++) cpl_draw_text_clipped(s,(gui_rect_t){c.x+24,c.y+108+i*34,140,18},names[i],CPL_TEXT);
        cpl_draw_text_clipped(s,(gui_rect_t){c.x+24,c.y+314,c.w-48,18},"DHCP ignora los campos de direccion manual.",CPL_SHADOW);
    } else if (p->tab==3) {
        cpl_draw_text_clipped(s,(gui_rect_t){c.x+24,c.y+62,105,18},"Recurso",CPL_TEXT);
        cpl_draw_text_clipped(s,(gui_rect_t){c.x+24,c.y+96,105,18},"Carpeta",CPL_TEXT);
        cpl_draw_text_clipped(s,(gui_rect_t){c.x+24,c.y+130,105,18},"Descripcion",CPL_TEXT);
        cpl_draw_text_clipped(s,(gui_rect_t){c.x+24,c.y+198,c.w-48,18},
            "Sin invitados: acceso protegido aun no disponible.",CPL_SHADOW);
        cpl_draw_bevel(s,(gui_rect_t){c.x+24,c.y+224,c.w-48,80},CPL_WHITE,true);
        for(uint32_t i=0;i<p->shares.count;i++) {
            int x=c.x+28+(i>=4 ? (c.w-48)/2 : 0),y=c.y+228+(int)(i%4U)*18;
            gui_rect_t row={x,y,(c.w-56)/2,17};
            if((int)i==p->share_selected)bk_gui_gfx_fill_rect(s,row,CPL_BLUE);
            snprintf(line,sizeof(line),"%s  [%s]",p->shares.entries[i].name,
                     (p->shares.entries[i].flags&BK_LAN_SHARE_GUEST) ? "invitados" : "cerrado");
            cpl_draw_text_clipped(s,(gui_rect_t){x+4,y+2,row.w-8,14},line,
                (int)i==p->share_selected ? CPL_WHITE : CPL_TEXT);
        }
        if(p->files_connections_known)snprintf(line,sizeof(line),"Servicio: activo; conexiones: %u. Impresoras: no disponible.",p->files_connections);
        else snprintf(line,sizeof(line),"Servicio: %s. Impresoras: no disponible.",p->files_running ? "iniciando" : "detenido");
        cpl_draw_text_clipped(s,(gui_rect_t){c.x+24,c.y+350,c.w-48,18},line,CPL_SHADOW);
    } else {
        snprintf(line,sizeof(line),"MAC: %02X:%02X:%02X:%02X:%02X:%02X",p->info.mac[0],p->info.mac[1],p->info.mac[2],p->info.mac[3],p->info.mac[4],p->info.mac[5]);
        cpl_draw_text_clipped(s,(gui_rect_t){c.x+24,c.y+60,c.w-48,20},line,CPL_TEXT);
        snprintf(line,sizeof(line),"IPv4: %u.%u.%u.%u   Enlace: %s",p->info.address[0],p->info.address[1],p->info.address[2],p->info.address[3],!p->counters.link_known ? "desconocido" : p->info.link_up ? "activo" : "inactivo");
        cpl_draw_text_clipped(s,(gui_rect_t){c.x+24,c.y+88,c.w-48,20},line,CPL_TEXT);
        snprintf(line,sizeof(line),"Paquetes RX: %u  TX: %u  RX descartados: %u",p->info.rx_packets,p->info.tx_packets,p->info.rx_dropped);
        cpl_draw_text_clipped(s,(gui_rect_t){c.x+24,c.y+116,c.w-48,20},line,CPL_TEXT);
        snprintf(line,sizeof(line),"Bytes RX: %u  TX: %u  Envios fallidos: %u",p->counters.rx_bytes,p->counters.tx_bytes,p->counters.tx_failed);
        cpl_draw_text_clipped(s,(gui_rect_t){c.x+24,c.y+144,c.w-48,20},line,CPL_TEXT);
        cpl_draw_text_clipped(s,(gui_rect_t){c.x+24,c.y+168,c.w-48,18},"Velocidad y errores fisicos: no disponibles.",CPL_SHADOW);
        snprintf(line,sizeof(line),"Equipos: %u. IP vacia para buscar en la red:",p->peer_count);
        cpl_draw_text_clipped(s,(gui_rect_t){c.x+24,c.y+190,c.w-48,20},line,CPL_TEXT);
        snprintf(line,sizeof(line),"Mascara: %u.%u.%u.%u   Gateway: %u.%u.%u.%u",
                 p->info.netmask[0],p->info.netmask[1],p->info.netmask[2],p->info.netmask[3],
                 p->info.gateway[0],p->info.gateway[1],p->info.gateway[2],p->info.gateway[3]);
        cpl_draw_text_clipped(s,(gui_rect_t){c.x+24,c.y+292,c.w-48,20},line,CPL_TEXT);
        snprintf(line,sizeof(line),"DNS: %u.%u.%u.%u  Alternativo: %u.%u.%u.%u",p->info.dns[0],p->info.dns[1],p->info.dns[2],p->info.dns[3],p->secondary_dns[0],p->secondary_dns[1],p->secondary_dns[2],p->secondary_dns[3]);
        cpl_draw_text_clipped(s,(gui_rect_t){c.x+24,c.y+316,c.w-48,20},line,CPL_TEXT);
    }
    cpl_draw_text_wrapped(s,(gui_rect_t){c.x+16,c.y+c.h-78,c.w-32,35},p->status,CPL_TEXT,16,2);
}
static void iptext(char *s, const uint8_t *ip) {
    snprintf(s, 32, "%u.%u.%u.%u", ip[0], ip[1], ip[2], ip[3]);
}
void bleskernos_program_main(gui_desktop_t *desktop) {
    profile_t *p = bk_sys_alloc_zero(sizeof(*p));
    if (!p)
        return;
    active = p;
    p->desktop = desktop;
    p->dhcp = true;
    p->load = true;
    bk_net_get_info(&p->info);
    (void)bk_net_get_secondary_dns(p->secondary_dns);
    p->window = bk_gui_create_window(desktop, 90, 40, 525, 485, "Configuracion de red");
    if (!p->window) {
        active = NULL;
        bk_sys_free(p);
        return;
    }
    bk_proc_bind_window(p->window);
    bk_gui_set_window_min_size(p->window, 525, 485);
    bk_gui_window_set_compact_content(p->window,true);
    bk_gui_set_window_content(p->window, paint, p);
    bk_gui_set_window_event_handler(p->window,network_event,p);
    p->profile_button = add_tab(p,bk_gui_create_button(desktop,p->window,(gui_rect_t){226,55,160,25},"Perfil 1",profile),2);
    p->mode = add_tab(p,bk_gui_create_button(desktop,p->window,(gui_rect_t){24,55,190,25},"DHCP automatico",mode),2);
    add_tab(p,bk_gui_create_button(desktop,p->window,(gui_rect_t){24,270,180,25},"Renovar DHCP",renew_dhcp),2);
    const uint8_t *ips[] = {p->info.address, p->info.netmask, p->info.gateway, p->info.dns,p->secondary_dns};
    for (int i = 0; i < 5; i++) {
        char ip[32];
        iptext(ip, ips[i]);
        p->fields[i] = add_tab(p,bk_gui_create_textbox(desktop,p->window,
                           (gui_rect_t){164,101+i*34,325,26},ip,31,NULL),2);
    }
    p->identity[0]=add_tab(p,bk_gui_create_textbox(desktop,p->window,(gui_rect_t){164,59,325,26},"",31,NULL),1);
    p->identity[1]=add_tab(p,bk_gui_create_textbox(desktop,p->window,(gui_rect_t){164,101,325,26},"",31,NULL),1);
    p->identity[2]=add_tab(p,bk_gui_create_textbox(desktop,p->window,(gui_rect_t){164,143,325,26},"",63,NULL),1);
    p->visible_button=add_tab(p,bk_gui_create_button(desktop,p->window,(gui_rect_t){24,197,220,25},"",visible_toggle),1);
    p->service_button=add_tab(p,bk_gui_create_button(desktop,p->window,(gui_rect_t){24,147,210,25},"",service_toggle),0);
    p->autostart_button=add_tab(p,bk_gui_create_button(desktop,p->window,(gui_rect_t){250,147,220,25},"",autostart_toggle),0);
    add_tab(p,bk_gui_create_button(desktop,p->window,(gui_rect_t){24,190,210,25},"Propiedades TCP/IP",show_tcpip),0);
    add_tab(p,bk_gui_create_button(desktop,p->window,(gui_rect_t){250,190,220,25},"Estado y diagnostico",show_status),0);
    add_tab(p,bk_gui_create_button(desktop,p->window,(gui_rect_t){300,227,170,25},"Mas adaptadores",next_adapters),0);
    p->peer_address=add_tab(p,bk_gui_create_textbox(desktop,p->window,(gui_rect_t){24,215,155,25},"",31,NULL),4);
    add_tab(p,bk_gui_create_button(desktop,p->window,(gui_rect_t){190,215,140,25},"Buscar equipo",request_discovery),4);
    add_tab(p,bk_gui_create_button(desktop,p->window,(gui_rect_t){340,215,150,25},"Probar DNS",diagnose),4);
    add_tab(p,bk_gui_create_button(desktop,p->window,(gui_rect_t){24,252,306,25},"Ping a IP (vacia: gateway)",ping_target),4);
    p->share_name=add_tab(p,bk_gui_create_textbox(desktop,p->window,(gui_rect_t){130,55,360,25},"",31,NULL),3);
    p->share_root=add_tab(p,bk_gui_create_textbox(desktop,p->window,(gui_rect_t){130,89,360,25},"",255,NULL),3);
    p->share_description=add_tab(p,bk_gui_create_textbox(desktop,p->window,(gui_rect_t){130,123,360,25},"",63,NULL),3);
    p->share_guest_button=add_tab(p,bk_gui_create_button(desktop,p->window,(gui_rect_t){24,160,130,25},"Invitados: no",share_guest_toggle),3);
    p->share_write_button=add_tab(p,bk_gui_create_button(desktop,p->window,(gui_rect_t){160,160,150,25},"Solo lectura",share_write_toggle),3);
    p->share_service_button=add_tab(p,bk_gui_create_button(desktop,p->window,(gui_rect_t){316,160,174,25},"Archivos: desactivados",share_service_toggle),3);
    add_tab(p,bk_gui_create_button(desktop,p->window,(gui_rect_t){24,312,110,25},"Nuevo",share_new),3);
    add_tab(p,bk_gui_create_button(desktop,p->window,(gui_rect_t){144,312,160,25},"Guardar recurso",share_store),3);
    add_tab(p,bk_gui_create_button(desktop,p->window,(gui_rect_t){314,312,176,25},"Dejar de compartir",share_remove),3);
    gui_rect_t client=bk_gui_window_content_rect_raw(p->window);
    bk_gui_create_button(desktop,p->window,(gui_rect_t){client.w-300,client.h-38,90,25},"Aceptar",accept);
    bk_gui_create_button(desktop,p->window,(gui_rect_t){client.w-200,client.h-38,90,25},"Cancelar",close_panel);
    bk_gui_create_button(desktop,p->window,(gui_rect_t){client.w-100,client.h-38,90,25},"Aplicar",apply);
    identity_load(p); service_refresh(p); files_status_refresh(p); scan_adapters(p);
    if(!shares_load(p))bk_runtime_strcpy(p->status,"Configuracion de recursos invalida; servicio desactivado.");
    share_select(p,-1);
    const char *folder=bk_proc_launch_arg();
    if(folder && folder[0]=='/' && folder[1]) {
        kprintf("[NETWORKCPL] share-path-argument\n");
        p->tab=3;
        bool found=false;
        for(uint32_t i=0;i<p->shares.count;i++)if(bk_lan_share_name_equal(folder,p->shares.entries[i].root)) {
            share_select(p,(int)i);found=true;break;
        }
        if(!found) {
            const char *name=folder;
            for(const char *q=folder;*q;q++)if(*q=='/' && q[1])name=q+1;
            bk_gui_widget_set_text(p->share_root,folder);
            bk_gui_widget_set_text(p->share_name,name);
        }
    }
    bk_gui_widget_set_text(p->share_service_button,p->shares.enabled ? "Archivos: activados" : "Archivos: desactivados");
    tab_visibility(p);
    uint32_t last_refresh=0;
    while (!bk_proc_exit_requested() && p->window->listed) {
        uint32_t now=bk_sys_uptime_ms();
        if ((uint32_t)(now-last_refresh)>=2000U) {
            bk_net_get_info(&p->info); bk_net_get_counters(&p->counters); (void)bk_net_get_secondary_dns(p->secondary_dns); service_refresh(p);
            if(p->tab==3)files_status_refresh(p);
            last_refresh=now;
            if (p->tab==4) {
                void *raw=NULL; uint32_t size=0; bk_startup_info_t service;
                p->peer_count=0;
                if (bk_file_read_all(BK_LAN_SNAPSHOT_PATH,&raw,&size) && raw) {
                    if (size==sizeof(bk_lan_snapshot_t)) {
                        const bk_lan_snapshot_t *snapshot=raw;
                        if (snapshot->version==BK_LAN_SNAPSHOT_VERSION && snapshot->size==size &&
                            snapshot->count<=BK_LAN_PEERS_MAX && service_entry(&service) &&
                            service.state==BK_SERVICE_RUNNING && service.pid==snapshot->publisher_pid)
                            p->peer_count=snapshot->count;
                    }
                    bk_sys_free(raw);
                }
            }
            if (p->tab==0 || p->tab==3 || p->tab==4) bk_gui_window_invalidate(p->window);
        }
        if (p->busy == 2) {
            __sync_synchronize();
            if (p->operation == 1) {
                bk_runtime_strcpy(p->status, p->result ? "Perfil aplicado y guardado." :
                    "No se pudo aplicar/guardar. Revise la configuracion y el enlace.");
                if (p->result && p->profile==p->job_profile) {
                    for (uint32_t i=0;i<5;i++) bk_runtime_strcpy(p->saved_ip[i],p->job_ip[i]);
                    p->saved_dhcp=p->job_dhcp; p->profile_selected=false;
                }
                bk_net_get_info(&p->info);
            } else if (p->operation==2)
                bk_runtime_strcpy(p->status, p->result ? "DNS responde; example.com resuelto." :
                    "DNS no respondio. Revise enlace, gateway y servidor DNS.");
            else if (p->result)
                snprintf(p->status,sizeof(p->status),"El equipo respondio en %u ms.",p->job_rtt);
            else bk_runtime_strcpy(p->status,"El equipo no respondio al ping.");
            p->busy = 0;
            if (p->exit_after && p->result) bk_gui_close_window(p->window);
            p->exit_after=false;
            bk_gui_window_invalidate(p->window);
        }
        if (p->load) {
            p->load = false;
            bk_network_profile_v2_t saved;
            if (bk_network_profile_get_v2(p->profile, &saved)) {
                p->dhcp = saved.primary.dhcp;
                bk_gui_widget_set_text(p->mode, p->dhcp ? "DHCP automatico" : "IP fija");
                const char *values[] = {saved.primary.ip, saved.primary.mask, saved.primary.gateway, saved.primary.dns,saved.dns_secondary};
                for (int i = 0; i < 5; i++)
                    bk_gui_widget_set_text(p->fields[i], values[i]);
                bk_runtime_strcpy(p->status, "Perfil cargado. Aplicar lo activa.");
            } else
                bk_runtime_strcpy(p->status, "Perfil sin guardar; introduzca sus valores.");
            for (uint32_t i=0;i<5;i++) bk_gui_widget_get_text(p->fields[i],p->saved_ip[i],32);
            p->saved_dhcp=p->dhcp;
            bk_gui_window_invalidate(p->window);
        }
        if (p->apply) {
            p->apply = false;
            if (!p->busy) {
                bool id_changed=identity_changed(p);
                bool auto_changed=p->auto_loaded && p->auto_value!=p->auto_saved;
                bool net_changed=p->profile_selected || p->dhcp!=p->saved_dhcp;
                for (int i = 0; i < 5; i++)
                    bk_gui_widget_get_text(p->fields[i], p->job_ip[i], 32);
                for (int i=0;i<5;i++) if (bk_runtime_strcmp(p->job_ip[i],p->saved_ip[i])) net_changed=true;
                bk_startup_info_t service;
                bool auto_ok=true;
                if (auto_changed) {
                    auto_ok=service_entry(&service);
                    if (auto_ok) { service.enabled=p->auto_value; auto_ok=bk_startup_save(&service); }
                    if (auto_ok) p->auto_saved=p->auto_value;
                }
                if (!auto_ok) {
                    bk_runtime_strcpy(p->status,"No se pudo guardar el inicio automatico.");
                    p->exit_after=false;
                } else if (id_changed && !identity_save(p)) {
                    bk_runtime_strcpy(p->status,"Identificacion invalida o no se pudo guardar.");
                    p->exit_after=false;
                } else if (net_changed || p->tab==2) {
                    p->job_profile = p->profile;
                    p->job_dhcp = p->dhcp;
                    p->operation = 1;
                    p->busy = 1;
                    bk_runtime_strcpy(p->status, id_changed ? "Identificacion guardada; aplicando TCP/IP..." : "Aplicando configuracion...");
                    if (bk_proc_spawn_thread("network-apply", network_job, p) < 0) {
                        p->busy = 0;
                        p->exit_after=false;
                        bk_runtime_strcpy(p->status, "No se pudo iniciar la operacion.");
                    }
                } else {
                    bk_runtime_strcpy(p->status,id_changed || auto_changed ? "Configuracion guardada." : "No hay cambios pendientes.");
                    if (p->exit_after) bk_gui_close_window(p->window);
                    p->exit_after=false;
                }
            }
            bk_gui_window_invalidate(p->window);
        }
        if (p->diagnose) {
            p->diagnose = false;
            if (!p->busy) {
                p->operation = 2;
                p->busy = 1;
                bk_runtime_strcpy(p->status, "Consultando DNS...");
                if (bk_proc_spawn_thread("network-dns", network_job, p) < 0) {
                    p->busy = 0;
                    bk_runtime_strcpy(p->status, "No se pudo iniciar la operacion.");
                }
            }
            bk_gui_window_invalidate(p->window);
        }
        if (p->ping) {
            p->ping=false;
            if (!p->busy) {
                char value[32]; bk_gui_widget_get_text(p->peer_address,value,sizeof(value));
                bool valid=value[0] ? parse_ipv4(value,p->job_target) : true;
                if (!value[0]) for (uint32_t i=0;i<4;i++) p->job_target[i]=p->info.gateway[i];
                if (!(p->job_target[0]|p->job_target[1]|p->job_target[2]|p->job_target[3])) valid=false;
                if (!valid) bk_runtime_strcpy(p->status,"Indique una IP valida o configure un gateway.");
                else {
                    p->operation=3; p->busy=1;
                    bk_runtime_strcpy(p->status,"Comprobando conectividad...");
                    if (bk_proc_spawn_thread("network-ping",network_job,p)<0) {
                        p->busy=0; bk_runtime_strcpy(p->status,"No se pudo iniciar la operacion.");
                    }
                }
            }
            bk_gui_window_invalidate(p->window);
        }
        bk_sys_sleep_ms(20);
    }
    active = NULL;
    /* The worker owns p until it publishes completion. */
    while (p->busy == 1) bk_sys_sleep_ms(20);
    bk_gui_desktop_remove_window(desktop, p->window);
    bk_gui_window_destroy_raw(p->window);
    bk_sys_free(p);
}
