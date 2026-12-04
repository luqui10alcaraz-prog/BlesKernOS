#ifndef BK_API_H
#define BK_API_H

#include "types.h"
#include "../../sdk/include/bleskernos_vm.h"
#include "../../sdk/include/bleskernos_input.h"
#include "memory.h"
#include "vfs.h"
#include "gfx.h"
#include "mouse.h"
#include "keyboard.h"
#include "rtc.h"
#include "task.h"
#include "../../gui/gui.h"
#include "file_dialog.h"
#include "block.h"
#include "ata.h"
#include "pci.h"
#include "driver.h"
#include "iso9660.h"
#include "elf_loader.h"
#include "about_dialog.h"
#include "startup_sound.h"
#include "sound.h"
#include "sdr.h"
#include "user_config.h"
#include "datetime_prefs.h"
#include "language.h"
#include "network.h"
#include "clipboard.h"
#include "graphics_resources.h"
#include "shell.h"
#include "vga.h"
#include "lpt.h"
#include "bkl_progress.h"
#include "perfmon.h"
#include "../libc/include/stdio.h"
#include "../../gui/image.h"
#include "../../programs/programs.h"

#include "../../sdk/include/bleskernos_admin.h"
#include "../../sdk/include/bleskernos_display_setup.h"
#include "../../sdk/include/bleskernos_font.h"

#define BK_API_VERSION 41

/*
 * API publica y estable para aplicaciones. Los controladores del kernel no
 * forman parte de esta ABI: una aplicacion debe incluir este archivo y usar
 * exclusivamente simbolos bk_*.
 */
#define BK_API_CAP_SYSTEM   0x00000001U
#define BK_API_CAP_FILES    0x00000002U
#define BK_API_CAP_GUI      0x00000004U
#define BK_API_CAP_GRAPHICS 0x00000008U
#define BK_API_CAP_INPUT    0x00000010U
#define BK_API_CAP_SOUND    0x00000020U
#define BK_API_CAP_TIME     0x00000040U
#define BK_API_CAP_PROCESS  0x00000080U
#define BK_API_CAP_APP      0x00000100U
#define BK_API_CAP_NETWORK  0x00000200U
#define BK_API_CAP_LANGUAGE 0x00000400U
#define BK_API_CAP_PRINT    0x00000800U
#define BK_API_CAP_PERFORMANCE 0x00001000U
#define BK_API_CAP_ALERTS   0x00002000U
#define BK_API_CAP_SDR      0x00004000U
#define BK_API_CAP_ALL      0x00007FFFU

typedef enum {
    BK_ALERT_INFO = 0,
    BK_ALERT_WARNING,
    BK_ALERT_ERROR,
    BK_ALERT_NETWORK
} bk_alert_kind_t;

#define BK_FILE_READ_ONLY   VFS_O_RDONLY
#define BK_FILE_WRITE_ONLY  VFS_O_WRONLY
#define BK_FILE_READ_WRITE  VFS_O_RDWR
#define BK_FILE_MAX_PATH    VFS_MAX_PATH
#define BK_FILE_MAX_NAME    VFS_MAX_NAME

typedef vfs_dir_entry_t bk_file_entry_t;
typedef gfx_info_t bk_gfx_info_t;
typedef gfx_display_mode_t bk_gfx_mode_t;
typedef mouse_state_t bk_mouse_state_t;
typedef kbd_key_event_t bk_key_event_t;
typedef kbd_modifiers_t bk_key_modifiers_t;
typedef rtc_datetime_t bk_datetime_t;

typedef struct {
    uint16_t base;
    uint8_t raw_status;
    bool present;
    bool busy;
    bool selected;
    bool paper_out;
    bool error;
    bool acknowledged;
} bk_print_lpt_info_t;

/* ABI extendida: conserva bk_print_lpt_info_t para binarios 0.8 existentes. */
typedef struct {
    uint32_t struct_size;
    char name[16];
    uint16_t base;
    uint8_t raw_status;
    bool present;
    bool busy;
    bool selected;
    bool paper_out;
    bool error;
    bool acknowledged;
    bool virtual_port;
} bk_print_port_info_t;
typedef gui_image_t bk_gui_image_t;
typedef net_info_t bk_net_info_t;
typedef perfmon_snapshot_t bk_perf_snapshot_t;
typedef perfmon_benchmark_result_t bk_perf_benchmark_t;

typedef struct {
    uint32_t struct_size;
    char name[32];
    char tuner[24];
    uint16_t vendor_id;
    uint16_t product_id;
    uint32_t min_frequency_hz;
    uint32_t max_frequency_hz;
    uint32_t frequency_hz;
    uint32_t sample_rate_hz;
    int32_t gain_tenth_db;
    bool streaming;
} bk_sdr_info_t;

typedef enum {
    BK_PROC_UNUSED = 0,
    BK_PROC_READY,
    BK_PROC_RUNNING,
    BK_PROC_SLEEPING,
    BK_PROC_ZOMBIE
} bk_proc_state_t;

typedef struct {
    uint32_t pid;
    uint32_t process_id;
    char name[24];
    bk_proc_state_t state;
    uint32_t cpu_ticks;
    uint32_t memory_bytes;
    bool system;
    bool user;
    bool exit_requested;
} bk_proc_info_t;

/* DTO seguros para aplicaciones Ring 3. No exponen las tablas internas de
 * dispositivos que ahora viven en paginas supervisor. Mantenerlos sincronizados
 * con sdk/include/bleskernos_api.h. */
typedef enum {
    BK_BLOCK_NONE = 0,
    BK_BLOCK_ATA,
    BK_BLOCK_FLOPPY,
    BK_BLOCK_ATAPI,
    BK_BLOCK_USB,
    BK_BLOCK_SD
} bk_block_type_t;

typedef struct {
    char name[16];
    char type_name[16];
    bk_block_type_t type;
    uint32_t sector_count;
    uint16_t sector_size;
    bool read_only;
    bool removable;
} bk_block_info_t;

typedef struct {
    uint8_t bus;
    uint8_t slot;
    uint8_t function;
    uint16_t vendor_id;
    uint16_t device_id;
    uint8_t revision_id;
    uint8_t prog_if;
    uint8_t subclass;
    uint8_t class_code;
    uint8_t interrupt_line;
    char class_name[48];
} bk_pci_info_t;

typedef struct {
    char name[32];
    char path[260];
    char description[96];
    uint16_t version_major;
    uint16_t version_minor;
    bool active;
} bk_driver_info_t;

typedef void (*bk_thread_entry_t)(void *argument);

/* 10 system APIs */
uint32_t bk_sys_api_version(void);
uint32_t bk_sys_capabilities(void);
void bk_sys_log(const char *message);
int32_t bk_console_read(char *buffer,uint32_t length);
void bk_console_putchar(char character);
void bk_console_write(const char *text);
uint32_t bk_sys_getpid(void);
void bk_sys_yield(void);
void bk_sys_sleep_ticks(uint32_t ticks);
void bk_sys_sleep_ms(uint32_t milliseconds);
uint32_t bk_sys_ticks(void);
uint32_t bk_sys_tick_frequency(void);
uint32_t bk_sys_uptime_ms(void);
void bk_sys_reboot(void);
void bk_sys_shutdown(void);
void *bk_sys_alloc(size_t size);
void *bk_sys_alloc_zero(size_t size);
void *bk_sys_realloc(void *ptr, size_t size);
void bk_sys_free(void *ptr);
bool bk_sys_memory_info(system_memory_info_t *info);

/* 10 file APIs */
int bk_file_open(const char *path, uint32_t flags);
int bk_file_open_confined(const char *root, const char *relative, uint32_t flags);
bool bk_file_list_dir_confined(const char *root, const char *relative,
                               vfs_dir_entry_t *entries, uint32_t max_entries, uint32_t *count);
bool bk_file_list_dir_page_confined(const char *root, const char *relative, uint32_t start,
                                    vfs_dir_entry_t *entries, uint32_t capacity, uint32_t *count, bool *more);
bool bk_file_mkdir_confined(const char *root, const char *relative);
bool bk_file_remove_confined(const char *root, const char *relative);
bool bk_file_rename_confined(const char *root, const char *old_relative, const char *new_relative);
bool bk_file_finish_confined(const char *root, const char *temporary, const char *destination,
                              int fd, bool commit);
int bk_file_anchor_open(const char *root);
bool bk_file_anchor_retain(int anchor);
int bk_file_open_anchored(int anchor, const char *relative, uint32_t flags);
bool bk_file_list_page_anchored(int anchor, const char *relative, uint32_t start,
                                vfs_dir_entry_t *entries, uint32_t capacity, uint32_t *count, bool *more);
bool bk_file_mkdir_anchored(int anchor, const char *relative);
bool bk_file_remove_anchored(int anchor, const char *relative);
bool bk_file_rename_anchored(int anchor, const char *from, const char *to);
bool bk_file_finish_anchored(int anchor, const char *temp, const char *dest, int fd, bool commit);
int bk_file_read(int fd, void *buffer, uint32_t size);
int bk_file_write(int fd, const void *buffer, uint32_t size);
int32_t bk_file_seek(int fd, int32_t offset, uint32_t origin);
int32_t bk_file_tell(int fd);
int32_t bk_file_size(int fd);
bool bk_file_close(int fd);
bool bk_file_read_all(const char *path, void **buffer, uint32_t *size);
bool bk_file_write_all(const char *path, const void *buffer, uint32_t size);
bool bk_file_stat(const char *path, vfs_dir_entry_t *entry);
bool bk_file_list_dir(const char *path, vfs_dir_entry_t *entries,
                      uint32_t max_entries, uint32_t *count);
bool bk_file_chdir(const char *path);
const char *bk_file_getcwd(void);
bool bk_file_mkdir(const char *path);
bool bk_file_remove(const char *path);
int bk_file_transfer_check(const char *source,const char *directory);
/* API 40: native command maintenance. */
bool bk_file_get_mode(const char *path, uint16_t *mode);
bool bk_file_set_mode(const char *path, uint16_t mode);
bool bk_file_touch(const char *path, bool create);
bool bk_file_space_path(const char *path, uint64_t *total, uint64_t *free_bytes);
bool bk_file_sync(void);
bool bk_device_attach_volume(const char *name);
bool bk_device_unmount_volume(const char *name);
/* index 1..4, type 0 deletes; returns 0, 1 (reboot to refresh), or negative error. */
int32_t bk_device_partition_edit(const char *name, uint32_t index,
    uint32_t first, uint32_t sectors, uint32_t type);
bool bk_file_rename(const char *old_path, const char *new_path);
bool bk_setup_extract_package(const char *path);
bool bk_setup_get_progress(bkl_setup_progress_t *progress);
bool bk_file_space(uint64_t *total_bytes, uint64_t *free_bytes);
bool bk_device_format_fat(const char *device_name, const char *volume_label);

/* Transporte de impresion. El lenguaje/rasterizado permanece en Ring 3. */
uint32_t bk_print_lpt_count(void);
bool bk_print_lpt_info(uint32_t index, bk_print_lpt_info_t *info);
bool bk_print_port_info(uint32_t index, bk_print_port_info_t *info);
/* IEEE1284 identity; bounded UTF-8/ASCII output, no language guessing. */
bool bk_print_device_id(uint32_t index, char *buffer, uint32_t capacity);
int32_t bk_print_lpt_write(uint32_t index, const void *data, uint32_t length,
                           uint32_t idle_timeout_ms);
void bk_print_spooler_set_ready(bool ready);
bool bk_print_spooler_is_ready(void);

/* Software-defined radio receiver API. I/Q is unsigned 8-bit I,Q. */
uint32_t bk_sdr_count(void);
bool bk_sdr_info(uint32_t index, bk_sdr_info_t *info);
int32_t bk_sdr_open(uint32_t index);
void bk_sdr_close(int32_t handle);
bool bk_sdr_set_frequency(int32_t handle, uint32_t frequency_hz);
bool bk_sdr_set_sample_rate(int32_t handle, uint32_t sample_rate_hz);
bool bk_sdr_set_gain(int32_t handle, int32_t gain_tenth_db);
int32_t bk_sdr_read(int32_t handle, void *buffer, uint32_t capacity,
                    uint32_t timeout_ms);


/* Idioma global y catalogos de /SYSTEM/LENG. */
const char *bk_lang_get(const char *key);
const char *bk_lang_translate(const char *source);
const char *bk_lang_current(void);
uint32_t bk_lang_generation(void);
uint32_t bk_lang_count(void);
bool bk_lang_info(uint32_t index, bk_language_info_t *info);
bool bk_lang_set(const char *code);

/* Red publica para aplicaciones. */
#define BK_NET_SOCKET_TCP 1U
#define BK_NET_SOCKET_UDP 2U
bool bk_net_get_info(bk_net_info_t *info);
bool bk_net_get_counters(bk_net_counters_t *out);
bool bk_net_get_secondary_dns(uint8_t address[4]);
bool bk_net_dhcp(uint32_t timeout_ms);
bool bk_net_ping(const uint8_t address[4], uint32_t timeout_ms,
                 uint32_t *round_trip_ms);
bool bk_net_resolve(const char *hostname, uint8_t address[4],
                    uint32_t timeout_ms);
int bk_net_socket_open(uint8_t type);
bool bk_net_socket_connect(int socket, const uint8_t address[4],
                           uint16_t port, uint32_t timeout_ms);
bool bk_net_socket_bind(int socket, const uint8_t address[4], uint16_t port);
bool bk_net_socket_listen(int socket, uint8_t backlog);
int bk_net_socket_accept(int socket, uint8_t address[4], uint16_t *port,
                         uint32_t timeout_ms);
int32_t bk_net_socket_send(int socket, const void *data, uint32_t length,
                           uint32_t timeout_ms);
int32_t bk_net_socket_receive(int socket, void *data, uint32_t capacity,
                              uint32_t timeout_ms);
int32_t bk_net_socket_sendto(int socket, const uint8_t address[4], uint16_t port,
                             const void *data, uint32_t length,
                             uint32_t timeout_ms);
int32_t bk_net_socket_receivefrom(int socket, uint8_t address[4], uint16_t *port,
                                  void *data, uint32_t capacity,
                                  uint32_t timeout_ms);
bool bk_net_socket_readable(int socket);
void bk_net_socket_close(int socket);
int32_t bk_net_http_get(const char *url, void *data, uint32_t capacity,
                        uint32_t timeout_ms);
int32_t bk_net_http_exchange(const char *url, const void *request,
                             uint32_t request_length, void *data,
                             uint32_t capacity, uint32_t timeout_ms);
/* Same exchange and errors, with UI owned by the caller (API 39). */
int32_t bk_net_http_exchange_quiet(const char *url, const void *request,
                                   uint32_t request_length, void *data,
                                   uint32_t capacity, uint32_t timeout_ms);
#include "../../sdk/include/bleskernos_socket_info.h"
uint32_t bk_net_socket_snapshot(bk_socket_info_t *out,uint32_t capacity);
int32_t bk_net_tls_last_error(void);

/* Portapapeles de texto global compartido por aplicaciones nativas. */
bool bk_clipboard_set_text(const char *text);
uint32_t bk_clipboard_get_text(char *buffer, uint32_t capacity);
void bk_clipboard_clear(void);
uint32_t bk_clipboard_generation(void);

/* Descompresion segura para recursos web y archivos. */
int32_t bk_data_inflate_zlib(const void *input, uint32_t input_length,
                             void *output, uint32_t output_capacity);
int32_t bk_data_inflate_gzip(const void *input, uint32_t input_length,
                             void *output, uint32_t output_capacity);

/* Servicio grafico Vision. El proceso VISION.BEX posee el ciclo de vida y
 * llama al motor del kernel por pasos pequenos. */
bool bk_vision_claim(void);
bool bk_vision_initialize_engine(void);
bool bk_vision_start_shell(void);
void bk_vision_publish_ready(void);
bool bk_vision_step(void);
typedef struct {
    uint32_t ticks,frequency,paint_generation,last_input;
    bool layout_refresh;
} bk_vision_frame_t;
bool bk_vision_frame_begin(bk_vision_frame_t *frame);
uint32_t bk_vision_paint_generation(void);
void bk_vision_worker_begin(void);
void bk_vision_worker_end(void);
void bk_vision_frame_end(void);
void bk_vision_note_input(void);
void bk_vision_release(void);
gui_desktop_t *bk_vision_desktop(void);
bool bk_vision_setup_mode(void);
bool bk_vision_take_layout_refresh(void);
/* Private preference mailbox between the public bridge and Vision. */
bool bk_vision_take_desktop_preferences(uint32_t *background, uint8_t *mode,
                                       char *path, uint32_t capacity);
void bk_vision_publish_desktop_preferences(uint32_t background, uint8_t mode,
                                           const char *path);

/* GUI y widgets publicos */
gui_desktop_t *bk_gui_desktop(void);
bool bk_gui_file_drag_start(gui_window_t *window,const char *path);
/* Copies the alpha silhouette before returning; pixels remain owned by caller. */
bool bk_gui_file_drag_start_icon(gui_window_t *window,const char *path,
                                  const uint32_t *pixels,unsigned width,unsigned height);
void bk_gui_file_drag_cancel(gui_window_t *window);
/* path must have room for 260 bytes. */
bool bk_gui_file_drop_take(gui_window_t *window,const gui_event_t *event,char *path);
uint32_t bk_gui_files_sequence(void);
void bk_gui_files_changed(void);
void bk_gui_request_paint(void);
gui_program_t *bk_gui_register_program(gui_desktop_t *desktop,
                                       const char *name, void *state,
                                       gui_program_paint_t paint,
                                       gui_program_event_t handle_event,
                                       gui_program_destroy_t destroy);
void bk_gui_unregister_program(gui_desktop_t *desktop, gui_program_t *program);
void bk_gui_invalidate_all(gui_desktop_t *desktop);
gui_window_t *bk_gui_create_window(gui_desktop_t *desktop, int x, int y,
                                   int w, int h, const char *title);
bool bk_gui_alert(bk_alert_kind_t kind, const char *title,
                  const char *message, int32_t code);
bool bk_gui_error(const char *title, const char *message);
bool bk_gui_network_error(const char *operation, int32_t code);
void bk_gui_close_window(gui_window_t *window);
void bk_gui_focus_window(gui_desktop_t *desktop, gui_window_t *window);
void bk_gui_set_window_content(gui_window_t *window,
                               gui_window_content_paint_t paint,
                               void *context);
void bk_gui_set_window_event_handler(gui_window_t *window,
                                     gui_window_event_t handler,
                                     void *context);
void bk_gui_window_set_extended_events(gui_window_t *window, bool enabled);
void bk_gui_window_set_streaming(gui_window_t *window, bool enabled);
/* Use GUI drawing helpers; direct pixel indexing requires the full surface. */
void bk_gui_window_set_compact_content(gui_window_t *window, bool enabled);
bool bk_gui_window_present_xrgb(gui_window_t *window,
                                const uint32_t *pixels,
                                uint16_t width, uint16_t height);
void bk_gui_set_window_min_size(gui_window_t *window, int min_w, int min_h);
int bk_gui_add_menu(gui_window_t *window, const char *label);
bool bk_gui_add_menu_item(gui_window_t *window, int menu, uint32_t id,
                          const char *label, gui_menu_callback_t callback,
                          void *context);
void bk_gui_destroy_window(gui_desktop_t *desktop, gui_window_t *window);
bool bk_gui_window_is_open(const gui_window_t *window);
void bk_gui_window_set_owner(gui_window_t *window, uint32_t pid);
void bk_gui_window_invalidate(gui_window_t *window);
bool bk_gui_window_set_gpu_viewport(gui_window_t *window,
                                    uint32_t surface_handle,
                                    uint16_t surface_width,
                                    uint16_t surface_height,
                                    gui_rect_t screen_rect);
void bk_gui_window_clear_gpu_viewport(gui_window_t *window);
bool bk_gui_gpu_viewport_supported(void);
bool bk_gui_window_set_video_viewport(gui_window_t *window,uint32_t source,
                                     uint16_t width,uint16_t height,gui_rect_t screen_rect);
void bk_gui_window_set_text_context(
    gui_window_t *window, gui_rect_t bounds, bool has_selection,
    bool editable, gui_menu_callback_t callback, void *context);
void bk_gui_window_clear_text_context(gui_window_t *window);
/* Presentacion sincrona para tareas Ring 3 que realizan una operacion
 * bloqueante dentro de un callback. La aplicacion dibuja en la superficie
 * devuelta y finaliza con bk_gui_window_end_immediate_paint(). */
bool bk_gui_window_begin_immediate_paint(gui_window_t *window,
                                         gui_surface_t **surface);
void bk_gui_window_end_immediate_paint(gui_window_t *window,
                                       gui_surface_t *surface);
bool bk_gui_window_set_bounds(gui_window_t *window, gui_rect_t bounds);
void bk_gui_window_set_borderless(gui_window_t *window, bool borderless,
                                  uint8_t drag_height);
bool bk_gui_window_bounds(const gui_window_t *window, gui_rect_t *bounds);
bool bk_gui_window_content_rect(const gui_window_t *window, gui_rect_t *rect);
void bk_gui_surface_clear(gui_surface_t *surface, uint32_t color);
void bk_gui_surface_putpixel(gui_surface_t *surface, int x, int y,
                             uint32_t color);
void bk_gui_surface_fill_rect(gui_surface_t *surface, gui_rect_t rect,
                              uint32_t color);
void bk_gui_surface_draw_rect(gui_surface_t *surface, gui_rect_t rect,
                              uint32_t color);
void bk_gui_surface_draw_line(gui_surface_t *surface, int x0, int y0,
                              int x1, int y1, uint32_t color);
void bk_gui_surface_draw_polyline(gui_surface_t *surface,
                                  const gui_point_t *points, uint32_t count,
                                  uint32_t color);
void bk_gui_surface_draw_text(gui_surface_t *surface, int x, int y,
                              const char *text, uint32_t fg, uint32_t bg,
                              bool fill_bg);
/* Real fonts in /SYSTEM/FONTS. Text is UTF-8; length is bytes, at most 4096.
 * size is the TrueType em size in pixels (8..72), y is the top of the line.
 * IDs are stable during a boot; query names instead of hard-coding IDs.
 * Invalid/missing fonts return false/0; fonts are cached on demand.
 */
uint32_t bk_font_count(void);
bool bk_font_info(uint32_t id, bk_font_info_t *info);
uint16_t bk_font_line_height(uint32_t id, uint16_t size);
uint16_t bk_font_text_width(uint32_t id, uint16_t size,
                            const char *text, uint32_t length);
/* Returns one 1/64-pixel advance per UTF-8 character; zero on failure.
 * Caller supplies at least capacity uint32_t slots, at most 4096. */
uint32_t bk_font_text_advances(uint32_t id, uint16_t size,
                              const char *text, uint32_t length,
                              uint32_t *advances, uint32_t capacity);

bool bk_font_draw_text(gui_surface_t *surface, uint32_t id, uint16_t size,
                       int x, int y, const char *text, uint32_t length,
                       uint32_t foreground, gui_rect_t clip);
/* Optional synthetic styles and coverage blending; existing API stays crisp. */
bool bk_font_draw_text_styled(gui_surface_t *surface, uint32_t id, uint16_t size,
                       int x, int y, const char *text, uint32_t length,
                       uint32_t foreground, gui_rect_t clip, uint32_t style,
                       int letter_spacing, int word_spacing);

uint16_t bk_gui_text_width_px(const char *text, uint32_t length,
                              uint16_t pixel_height, bool monospace, bool bold);
void bk_gui_surface_draw_text_px(gui_surface_t *surface, int x, int y,
                                 const char *text, uint32_t length,
                                 uint32_t foreground, uint16_t pixel_height,
                                 bool bold, bool italic, bool monospace,
                                 gui_rect_t clip);
bool bk_gui_image_decode_bmp(gui_image_t *image, const void *data,
                             uint32_t length);
bool bk_gui_image_decode_png(gui_image_t *image, const void *data,
                             uint32_t length);
bool bk_gui_image_decode_gif(gui_image_t *image, const void *data,
                             uint32_t length);
bool bk_gui_image_decode_jpeg(gui_image_t *image, const void *data,
                              uint32_t length);
bool bk_gui_image_decode_svg(gui_image_t *image, const void *data,
                             uint32_t length);
void bk_gui_image_free(gui_image_t *image);
bool bk_gui_cursor_set_resource(const char *resource_name,
                                int hotspot_x, int hotspot_y);
void bk_gui_cursor_reset(void);
void bk_gui_cursor_set_style(uint8_t style);
void bk_gui_surface_draw_image(gui_surface_t *surface, gui_rect_t destination,
                               gui_rect_t clip, const gui_image_t *image);
void bk_gui_surface_draw_xrgb(gui_surface_t *surface, gui_rect_t destination,
                              gui_rect_t clip, const uint32_t *pixels,
                              uint16_t width, uint16_t height);
#define BK_GUI_PROGRESS_INSTALLER 1U
#define BK_GUI_PROGRESS_CLASSIC   2U
void bk_gui_surface_draw_progress(gui_surface_t *surface, gui_rect_t rect,
                                  uint32_t percent, uint32_t style,
                                  uint32_t animation_phase);
uint16_t bk_gui_text_width(const char *text);
gui_widget_t *bk_gui_create_button(gui_desktop_t *desktop,
                                   gui_window_t *window, gui_rect_t bounds,
                                   const char *text,
                                   gui_widget_callback_t callback);
gui_widget_t *bk_gui_create_textbox(gui_desktop_t *desktop,
                                    gui_window_t *window, gui_rect_t bounds,
                                    const char *text, uint16_t max_length,
                                    gui_widget_callback_t callback);
uint32_t bk_gui_widget_id(const gui_widget_t *widget);
void bk_gui_widget_set_bounds(gui_window_t *window, gui_widget_t *widget,
                              gui_rect_t bounds);
void bk_gui_widget_set_text(gui_widget_t *widget, const char *text);
bool bk_gui_widget_set_icon(gui_widget_t *widget, const char *resource_name);
bool bk_gui_widget_get_text(const gui_widget_t *widget, char *buffer,
                            uint32_t capacity);
void bk_gui_widget_set_enabled(gui_widget_t *widget, bool enabled);
void bk_gui_widget_set_visible(gui_window_t *window, gui_widget_t *widget,
                               bool visible);
void bk_gui_widget_set_focus(gui_window_t *window, gui_widget_t *widget,
                             bool focused);
bool bk_gui_widget_is_focused(const gui_window_t *window,
                              const gui_widget_t *widget);
void bk_gui_scrollbar_init_vertical(gui_scrollbar_t *bar,
                                     gui_rect_t bounds, uint32_t value,
                                     uint32_t visible, uint32_t total);
void bk_gui_scrollbar_paint_vertical(gui_surface_t *surface,
                                      const gui_scrollbar_t *bar);
bool bk_gui_scrollbar_handle_event_vertical(
    const gui_scrollbar_t *bar, gui_scrollbar_drag_t *drag,
    const gui_event_t *event, uint32_t wheel_step, uint32_t *new_value);

/* 10 graphics/input APIs */
bool bk_gfx_info(gfx_info_t *info);
bool bk_gfx_set_mode(uint16_t width, uint16_t height, uint8_t bpp);
void bk_gfx_clear(uint32_t rgb);
void bk_gfx_putpixel(int x, int y, uint32_t rgb);
uint32_t bk_gfx_getpixel(int x, int y);
void bk_gfx_fill_rect(int x, int y, int w, int h, uint32_t rgb);
bool bk_gfx_present_rect(int x, int y, int w, int h);
bool bk_gfx_flush(void);
bool bk_gfx_copy_rect(int src_x, int src_y, int dst_x, int dst_y, int w, int h);
void bk_gfx_draw_line(int x0, int y0, int x1, int y1, uint32_t rgb);
void bk_gfx_draw_text(int x, int y, const char *text, uint8_t fg,
                      uint8_t bg, bool fill_bg);
bool bk_input_mouse(mouse_state_t *state);
bool bk_input_key_event(kbd_key_event_t *event);
bool bk_input_key_modifiers(kbd_modifiers_t *modifiers);
void bk_input_mouse_set_position(int32_t x, int32_t y);
void bk_input_mouse_set_sensitivity(uint8_t sensitivity);
uint8_t bk_input_mouse_get_sensitivity(void);

/* 10 sound/time/process APIs */
bool bk_sound_has_sb16(void);
bool bk_sound_pcm_available(void);
bool bk_sound_pcm_busy(void);
const char *bk_sound_pcm_name(void);
bool bk_sound_play_pcm_u8(const uint8_t *samples, uint32_t length,
                          uint16_t sample_rate_hz, uint8_t volume);
bool bk_sound_tone(uint32_t frequency_hz, uint32_t duration_ms);
void bk_sound_stop(void);

/* Sonidos de eventos del sistema */
typedef enum {
    BK_SYSTEM_SOUND_WINDOW_OPEN = 0,
    BK_SYSTEM_SOUND_WINDOW_CLOSE,
    BK_SYSTEM_SOUND_WINDOW_MINIMIZE,
    BK_SYSTEM_SOUND_WINDOW_RESTORE,
    BK_SYSTEM_SOUND_WINDOW_RESIZE,
    BK_SYSTEM_SOUND_BUTTON,
    BK_SYSTEM_SOUND_SCROLL,
    BK_SYSTEM_SOUND_EVENT_COUNT
} bk_system_sound_event_t;

bool bk_system_sounds_enabled(void);
bool bk_system_sounds_set_enabled(bool enabled);
uint8_t bk_system_sound_master_volume(void);
bool bk_system_sound_set_master_volume(uint8_t percent);
bool bk_system_sound_event_enabled(bk_system_sound_event_t event);
bool bk_system_sound_event_set_enabled(bk_system_sound_event_t event, bool enabled);
bool bk_system_sound_event_available(bk_system_sound_event_t event);
bool bk_system_sound_event_play(bk_system_sound_event_t event);
void bk_system_sound_resize_begin(void);
void bk_system_sound_resize_end(void);
bool bk_time_datetime(rtc_datetime_t *datetime);
bool bk_time_can_set_datetime(void);
bool bk_time_set_datetime(const rtc_datetime_t *datetime);
uint32_t bk_proc_count(void);
const task_t *bk_proc_get(uint32_t index);
bool bk_proc_info(uint32_t index, bk_proc_info_t *info);
uint32_t bk_proc_snapshot(bk_proc_info_t *infos, uint32_t capacity);
bool bk_proc_request_exit(uint32_t pid);
uint32_t bk_proc_cpu_usage(void);
uint32_t bk_proc_cpu_count(void);
uint32_t bk_proc_cpu_usage_core(uint32_t cpu_index);
uint32_t bk_proc_current_cpu(void);
int32_t bk_proc_set_affinity(uint32_t pid, uint32_t cpu_mask);
uint32_t bk_proc_get_affinity(uint32_t pid);
uint32_t bk_proc_runqueue_depth(uint32_t cpu_index);
uint32_t bk_proc_scheduler_steals(uint32_t cpu_index);
uint32_t bk_proc_scheduler_migrations(uint32_t cpu_index);
uint32_t bk_proc_scheduler_ipis(uint32_t cpu_index);
bool bk_perf_enabled(void);
void bk_perf_set_enabled(bool enabled);
void bk_perf_reset(void);
bool bk_perf_snapshot(bk_perf_snapshot_t *snapshot, bool reset_interval);
int bk_perf_benchmark(bk_perf_benchmark_t *result);
int bk_perf_benchmark_detailed(bk_perf_benchmark_detail_t *result, uint32_t size);
bool bk_proc_exit_requested(void);

/* Consultas de hardware por copia. Las variantes *_at heredadas devuelven
 * punteros internos y no deben usarse desde aplicaciones Ring 3. */
uint32_t bk_device_block_count(void);
bool bk_device_block_info(uint32_t index, bk_block_info_t *info);
typedef struct {
    uint32_t id,parent_id;uint16_t vendor_id,product_id;
    uint8_t address,speed,device_class,device_subclass,interfaces,port;
    bool connected;
} bk_usb_info_t;
uint32_t bk_device_usb_count(void);
bool bk_device_usb_info(uint32_t index,bk_usb_info_t *info);
uint32_t bk_device_pci_count(void);
bool bk_device_pci_info(uint32_t index, bk_pci_info_t *info);
uint32_t bk_device_driver_count(void);
bool bk_device_driver_info(uint32_t index, bk_driver_info_t *info);

void bk_proc_set_memory_hint(uint32_t bytes);
void bk_proc_bind_window(gui_window_t *window);
const char *bk_proc_launch_arg(void);
int bk_proc_spawn_thread(const char *name, bk_thread_entry_t entry,
                         void *argument);
void bk_proc_exit(void) NORETURN;
void bk_proc_exit_status(int status) NORETURN;

bool bk_app_launch(const char *path, const char *argument);
int bk_app_run_sync(const char *path, const char *command_line);
bool bk_shell_take_exit_request(void);

#ifndef BK_API_IMPLEMENTATION
#include "api_compat.h"
#endif

#endif
