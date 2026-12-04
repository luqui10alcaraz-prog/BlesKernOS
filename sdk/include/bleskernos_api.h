#ifndef BLESKERNOS_APPLICATION_API_H
#define BLESKERNOS_APPLICATION_API_H

/*
 * ABI publica para aplicaciones nativas ET_REL de BlesKernOS.
 *
 * Este archivo es deliberadamente independiente del kernel: no incluye
 * drivers, VFS, GUI ni estructuras privadas. Los programas reciben copias de
 * la informacion del sistema y nunca punteros a dispositivos/controladores.
 */
#ifndef TYPES_H
typedef unsigned char      uint8_t;
typedef unsigned short     uint16_t;
typedef unsigned int       uint32_t;
typedef unsigned long long uint64_t;
typedef signed int         int32_t;
typedef uint32_t           size_t;
#ifndef __bool_true_false_are_defined
typedef uint8_t            bool;
#define true  1
#define false 0
#define __bool_true_false_are_defined 1
#endif
#define NULL ((void *)0)
#endif

/* Este callback forma parte de la ABI y debe declararse incluso cuando
 * TYPES_H ya fue incluido por el kernel antes de este encabezado. */
#ifndef BK_THREAD_ENTRY_T_DEFINED
#define BK_THREAD_ENTRY_T_DEFINED
typedef void (*bk_thread_entry_t)(void *argument);
#endif

#ifndef UNUSED
#define UNUSED __attribute__((unused))
#endif
#ifndef NORETURN
#define NORETURN __attribute__((noreturn))
#endif

#include "bleskernos_admin.h"
#include "bleskernos_defrag.h"
#include "bleskernos_font.h"
#include "bleskernos_input.h"

#define BK_APPLICATION_API_VERSION 41U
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
#define BK_PATH_MAX                260U
#define BK_NAME_MAX                256U
#define BK_DIRECTORY_MAX           128U

#define BK_SETUP_PROGRESS_PATH_MAX 260U

typedef enum {
    BKL_SETUP_PHASE_IDLE = 0,
    BKL_SETUP_PHASE_OPENING,
    BKL_SETUP_PHASE_READING_HEADER,
    BKL_SETUP_PHASE_DECODING,
    BKL_SETUP_PHASE_VERIFYING,
    BKL_SETUP_PHASE_COMMITTING,
    BKL_SETUP_PHASE_FILE_DONE,
    BKL_SETUP_PHASE_PACKAGE_DONE,
    BKL_SETUP_PHASE_ERROR
} bkl_setup_phase_t;

typedef struct {
    uint32_t generation;
    uint32_t active;
    uint32_t phase;
    uint32_t file_index;
    uint32_t file_total;
    uint32_t file_bytes_done;
    uint32_t file_bytes_total;
    uint32_t stream_bytes_read;
    uint32_t part_index;
    uint32_t part_total;
    char path[BK_SETUP_PROGRESS_PATH_MAX];
} bkl_setup_progress_t;
#define BK_FILE_READ_ONLY          0x0001U
#define BK_FILE_WRITE_ONLY         0x0002U
#define BK_FILE_READ_WRITE         0x0003U
#define BK_FILE_CREATE             0x0010U
#define BK_FILE_TRUNCATE           0x0020U
#define BK_FILE_DIRECTORY          0x0040U
#define BK_FILE_EXCLUSIVE          0x0080U

#define BK_KEY_BACKSPACE 0x08U
#define BK_KEY_TAB       0x09U
#define BK_KEY_ENTER     0x0DU
#define BK_KEY_ESCAPE    0x1BU
#define BK_KEY_DELETE    0x7FU
#define BK_KEY_F5        0x84U
#define BK_KEY_UP        0x90U
#define BK_KEY_DOWN      0x91U
#define BK_KEY_LEFT      0x92U
#define BK_KEY_RIGHT     0x93U
#define BK_KEY_HOME      0x94U
#define BK_KEY_END       0x95U
#define BK_KEY_PGUP      0x96U
#define BK_KEY_PGDN      0x97U

typedef enum {
    BK_ALERT_INFO = 0,
    BK_ALERT_WARNING,
    BK_ALERT_ERROR,
    BK_ALERT_NETWORK
} bk_alert_kind_t;

typedef enum {
    BK_FILE_NODE_NONE = 0,
    BK_FILE_NODE_FILE,
    BK_FILE_NODE_DIRECTORY
} bk_file_node_type_t;

typedef struct {
    char name[BK_NAME_MAX];
    uint32_t size;
    bk_file_node_type_t type;
    uint8_t attributes;
} bk_file_entry_t;

typedef enum {
    BK_PROCESS_UNUSED = 0,
    BK_PROCESS_READY,
    BK_PROCESS_RUNNING,
    BK_PROCESS_SLEEPING,
    BK_PROCESS_ZOMBIE
} bk_process_state_t;

typedef struct {
    uint32_t pid;
    uint32_t process_id;
    char name[24];
    bk_process_state_t state;
    uint32_t cpu_ticks;
    uint32_t memory_bytes;
    bool system;
    bool user;
    bool exit_requested;
} bk_process_info_t;

typedef struct {
    size_t total_bytes;
    size_t used_bytes;
    size_t free_bytes;
    size_t reserved_bytes;
} bk_memory_info_t;

#define BK_PERF_IO_TYPE_COUNT 6U
#define BK_PERF_IRQ_COUNT 16U
#define BK_PERF_BENCH_CPU        0x00000001U
#define BK_PERF_BENCH_MEMORY     0x00000002U
#define BK_PERF_BENCH_DRAW       0x00000004U
#define BK_PERF_BENCH_VIDEO      0x00000008U
#define BK_GFX_CAP_BITBLT_COPY_HW (1U << 8)
#define BK_GFX_CAP_PRESENT_VRAM_BLIT (1U << 15)
#define BK_PERF_BENCH_DISK       0x00000010U
#define BK_PERF_BENCH_SCHEDULER  0x00000020U
#define BK_PERF_BENCH_FILESYSTEM 0x00000040U
#define BK_PERF_BENCH_TIMER      0x00000080U

typedef struct {
    uint32_t read_calls;
    uint32_t read_sectors;
    uint32_t read_failures;
    uint32_t read_average_us;
    uint32_t read_max_us;
    uint32_t write_calls;
    uint32_t write_sectors;
    uint32_t write_failures;
    uint32_t write_average_us;
    uint32_t write_max_us;
} bk_perf_io_snapshot_t;

typedef struct {
    uint32_t struct_size;
    uint32_t enabled;
    uint32_t tsc_supported;
    uint32_t elapsed_ms;
    uint32_t cpu_percent;
    uint32_t tsc_mhz;
    uint32_t memory_total_bytes;
    uint32_t memory_used_bytes;
    uint32_t memory_free_bytes;
    uint32_t heap_total_blocks;
    uint32_t heap_used_blocks;
    uint32_t heap_free_blocks;
    uint32_t gfx_width;
    uint32_t gfx_height;
    uint32_t gfx_bpp;
    uint32_t gfx_capabilities;
    char gfx_driver[24];
    uint32_t gui_loops;
    uint32_t gui_events;
    uint32_t gui_mouse_moves;
    uint32_t gui_frames;
    uint32_t gui_fps;
    uint32_t gui_content_frames;
    uint32_t gui_full_frames;
    uint32_t gui_cursor_only_frames;
    uint32_t gui_hw_cursor_frames;
    uint32_t gui_gpu_frames;
    uint32_t gui_dirty_percent;
    uint32_t frame_average_us;
    uint32_t frame_max_us;
    uint32_t frame_share_percent;
    uint32_t compose_average_us;
    uint32_t compose_max_us;
    uint32_t compose_share_percent;
    uint32_t present_average_us;
    uint32_t present_max_us;
    uint32_t present_share_percent;
    uint32_t gpu_average_us;
    uint32_t gpu_max_us;
    uint32_t gpu_share_percent;
    uint32_t fpu_average_us;
    uint32_t fpu_max_us;
    uint32_t fpu_share_percent;
    uint32_t scheduler_ticks;
    uint32_t scheduler_busy_ticks;
    uint32_t scheduler_switches;
    uint32_t scheduler_fast_quantum;
    uint32_t scheduler_preempt_blocked;
    uint32_t irq_total;
    uint32_t irq[BK_PERF_IRQ_COUNT];
    bk_perf_io_snapshot_t io[BK_PERF_IO_TYPE_COUNT];
} bk_perf_snapshot_t;

typedef struct {
    uint32_t struct_size;
    uint32_t available_mask;
    uint32_t total_score;
    uint32_t cpu_score;
    uint32_t memory_score;
    uint32_t draw_score;
    uint32_t video_score;
    uint32_t disk_score;
    uint32_t scheduler_score;
    uint32_t filesystem_score;
    uint32_t timer_score;
    uint32_t cpu_mhz;
    uint32_t cpu_kiter_s;
    uint32_t memory_copy_mib_s;
    uint32_t memory_fill_mib_s;
    uint32_t draw_mpix_s;
    uint32_t video_present_mib_s;
    uint32_t disk_read_mib_s;
    uint32_t scheduler_yields_s;
    uint32_t filesystem_lists_s;
    uint32_t filesystem_entries;
    uint32_t timer_average_late_us;
    uint32_t timer_max_late_us;
    char grade[16];
    char bottleneck[32];
    char gfx_driver[24];
    char disk_name[16];
} bk_perf_benchmark_t;

#include "bleskernos_benchmark.h"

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

typedef struct {
    struct { uint16_t year; uint8_t month; uint8_t day; } date;
    struct { uint8_t hour; uint8_t minute; uint8_t second; } time;
} bk_datetime_t;

typedef struct {
    char code[8];
    char name[32];
} bk_language_info_t;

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
    char device_name[16];
    uint8_t table_index;
    bool bootable;
    uint8_t type;
    char type_name[24];
    uint32_t first_sector;
    uint32_t sector_count;
    uint64_t size_bytes;
} bk_partition_info_t;

typedef struct {
    bool mounted;
    char mount_name[16];
    char device_name[16];
    char filesystem[9];
    char volume_label[12];
    uint8_t fat_bits;
    uint16_t bytes_per_sector;
    uint8_t sectors_per_cluster;
    uint32_t total_sectors;
    uint32_t total_clusters;
    uint64_t total_bytes;
    uint64_t free_bytes;
    bool read_only;
} bk_volume_info_t;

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

typedef struct {
    bool completed;
    bool boot_sector_valid;
    bool fat_copies_match;
    bool backup_boot_matches;
    uint32_t files;
    uint32_t directories;
    uint32_t allocated_clusters;
    uint32_t referenced_clusters;
    uint32_t free_clusters;
    uint32_t bad_clusters;
    uint32_t reserved_clusters;
    uint32_t fragmented_files;
    uint32_t total_fragments;
    uint32_t largest_free_run;
    uint32_t lost_clusters;
    uint32_t crosslinked_clusters;
    uint32_t circular_chains;
    uint32_t invalid_chains;
    uint32_t size_mismatches;
    uint32_t directory_errors;
    uint32_t fat_mismatch_sectors;
    uint32_t io_errors;
    uint32_t errors;
    uint32_t warnings;
} bk_volume_check_report_t;

typedef struct {
    bool attempted;
    bool completed;
    bool read_only;
    bool scan_incomplete;
    bool fat_copies_synchronized;
    bool backup_boot_repaired;
    uint32_t chains_truncated;
    uint32_t lost_clusters_freed;
    uint32_t unrepaired_crosslinks;
    uint32_t write_errors;
    uint32_t errors_before;
    uint32_t errors_after;
} bk_volume_repair_report_t;

typedef struct {
    bool configured;
    bool link_up;
    bool stack_ready;
    bool tls_ready;
    char device[16];
    uint16_t mtu;
    uint8_t mac[6];
    uint8_t address[4];
    uint8_t netmask[4];
    uint8_t gateway[4];
    uint8_t dns[4];
    uint32_t rx_packets;
    uint32_t tx_packets;
    uint32_t rx_dropped;
} bk_net_info_t;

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

/* Tipos opacos y geometría de la API GUI para aplicaciones Ring 3. */
typedef struct bk_gui_desktop bk_gui_desktop_t;
typedef struct bk_gui_window bk_gui_window_t;
typedef struct bk_gui_surface bk_gui_surface_t;
typedef struct bk_gui_widget bk_gui_widget_t;
typedef struct {
    uint32_t *pixels;
    uint16_t width;
    uint16_t height;
} bk_gui_image_t;
typedef struct {
    int x;
    int y;
    int w;
    int h;
} bk_gui_rect_t;
typedef struct {
    int x;
    int y;
} bk_gui_point_t;
typedef enum {
    BK_GUI_EVENT_NONE = 0,
    BK_GUI_EVENT_MOUSE_MOVE,
    BK_GUI_EVENT_MOUSE_DOWN,
    BK_GUI_EVENT_MOUSE_UP,
    BK_GUI_EVENT_MOUSE_WHEEL,
    BK_GUI_EVENT_KEY,
    BK_GUI_EVENT_KEY_UP,
    BK_GUI_EVENT_FOCUS_GAIN,
    BK_GUI_EVENT_FOCUS_LOST,
    BK_GUI_EVENT_RESIZE,
    BK_GUI_EVENT_CLOSE,
    BK_GUI_EVENT_FILE_DROP,
    BK_GUI_EVENT_FILES_CHANGED
} bk_gui_event_type_t;
typedef struct {
    bk_gui_event_type_t type;
    int x;
    int y;
    int dx;
    int dy;
    uint8_t buttons;
    uint8_t button;
    uint8_t key;
    bool shift;
    bool ctrl;
    bool alt;
} bk_gui_event_t;
typedef void (*bk_gui_paint_t)(bk_gui_window_t *window,
                               bk_gui_surface_t *surface, void *context);
typedef bool (*bk_gui_event_handler_t)(bk_gui_window_t *window,
                                       const bk_gui_event_t *event,
                                       void *context);
typedef void (*bk_gui_widget_callback_t)(bk_gui_window_t *window,
                                         uint32_t widget_id);
typedef void (*bk_gui_menu_callback_t)(bk_gui_window_t *window,
                                       uint32_t item_id, void *context);
#define BK_GUI_TEXT_ACTION_COPY  1U
#define BK_GUI_TEXT_ACTION_PASTE 2U
typedef struct {
    bk_gui_rect_t bounds;
    uint32_t value;
    uint32_t visible;
    uint32_t total;
} bk_gui_scrollbar_t;
typedef struct {
    bool active;
    int grab_offset;
} bk_gui_scrollbar_drag_t;
#define BK_GUI_SCROLLBAR_SIZE 16

/* Sistema, consola y runtime minimo. */
uint32_t bk_sys_api_version(void);
uint32_t bk_sys_capabilities(void);
void bk_sys_log(const char *message);
uint32_t bk_sys_getpid(void);
/* Query a BKFS share through the optional LAN mount provider. Returns 0 or a
 * negative error and writes guest/write flags only on success. */
#define BK_NETWORK_SHARE_GUEST 1U
#define BK_NETWORK_SHARE_WRITE 2U
int32_t bk_network_share_probe(const uint8_t ip[4],const char *share,uint32_t *flags);
/* Mount slot 0..7 at /NET0../NET7. Returns 0 or a negative error. */
int32_t bk_network_mount(uint32_t slot,const uint8_t ip[4],const char *share);
int32_t bk_network_unmount(uint32_t slot);
uint32_t bk_sys_ticks(void);
uint32_t bk_sys_uptime_ms(void);
void bk_sys_sleep_ms(uint32_t milliseconds);
void bk_sys_yield(void);
void bk_sys_reboot(void);
void bk_sys_shutdown(void);
void *bk_sys_alloc(size_t size);
void bk_sys_free(void *pointer);
bool bk_sys_memory_info(bk_memory_info_t *info);
int32_t bk_console_read(char *buffer,uint32_t length);
void bk_console_putchar(char character);
void bk_console_write(const char *text);
void bk_console_printf(const char *format, ...);
size_t bk_string_length(const char *text);
int bk_string_compare(const char *left, const char *right);
char *bk_string_copy_n(char *destination, const char *source, size_t capacity);
char *bk_string_concat(char *destination, const char *source);
int bk_memory_compare(const void *left, const void *right, size_t size);

/* Archivos y aplicaciones. */
int bk_file_open(const char *path, uint32_t flags);
/* Opens beneath root after symlink resolution. The caller must independently
 * authorize the root and requested read/write flags. Empty relative paths
 * are allowed only for directory opens. Returns a descriptor or a negative value. */
int bk_file_open_confined(const char *root, const char *relative, uint32_t flags);
/* At most 256 entries; root authorization is the caller's responsibility. */
bool bk_file_list_dir_confined(const char *root, const char *relative,
                               bk_file_entry_t *entries, uint32_t max_entries, uint32_t *count);
bool bk_file_list_dir_page_confined(const char *root, const char *relative, uint32_t start,
                                    bk_file_entry_t *entries, uint32_t capacity, uint32_t *count, bool *more);
bool bk_file_mkdir_confined(const char *root, const char *relative);
bool bk_file_remove_confined(const char *root, const char *relative);
/* Fails if the destination exists. */
bool bk_file_rename_confined(const char *root, const char *old_relative, const char *new_relative);
/* Consumes an exclusive temporary descriptor; commit never replaces a target.
 * On invalid user pointers the descriptor is not consumed. */
bool bk_file_finish_confined(const char *root, const char *temporary, const char *destination,
                              int fd, bool commit);
/* The anchor must be closed with bk_file_close. Operations fail if the
 * anchored directory is moved, replaced or redirected. */
int bk_file_anchor_open(const char *root);
bool bk_file_anchor_retain(int anchor);
int bk_file_open_anchored(int anchor, const char *relative, uint32_t flags);
bool bk_file_list_page_anchored(int anchor, const char *relative, uint32_t start,
                                bk_file_entry_t *entries, uint32_t capacity, uint32_t *count, bool *more);
bool bk_file_mkdir_anchored(int anchor, const char *relative);
bool bk_file_remove_anchored(int anchor, const char *relative);
bool bk_file_rename_anchored(int anchor, const char *from, const char *to);
bool bk_file_finish_anchored(int anchor, const char *temp, const char *dest, int fd, bool commit);
int bk_file_read(int descriptor, void *buffer, uint32_t size);
int bk_file_write(int descriptor, const void *buffer, uint32_t size);
int32_t bk_file_seek(int descriptor, int32_t offset, uint32_t origin);
int32_t bk_file_tell(int descriptor);
int32_t bk_file_size(int descriptor);
bool bk_file_close(int descriptor);
bool bk_file_read_all(const char *path, void **buffer, uint32_t *size);
bool bk_file_write_all(const char *path, const void *buffer, uint32_t size);
bool bk_file_stat(const char *path, bk_file_entry_t *entry);
bool bk_file_list_dir(const char *path, bk_file_entry_t *entries,
                      uint32_t capacity, uint32_t *count);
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
typedef void (*bk_file_dialog_callback_t)(const char *path, void *context);
/* Selector asincrono en modo lista. Muestra carpetas, archivos compatibles
   primero y luego el resto; path es NULL al cerrar o cancelar. */
bool bk_file_dialog_open(bk_gui_desktop_t *desktop, const char *title,
                         const char *initial_path, const char *extension,
                         uint32_t flags, bk_file_dialog_callback_t callback,
                         void *context);
bool bk_setup_extract_package(const char *path);
bool bk_setup_get_progress(bkl_setup_progress_t *progress);
bool bk_app_launch(const char *path, const char *argument);
/* Ejecuta un BEX/ELF o PE y espera su terminacion. Devuelve el exit status,
   o -1 si no pudo cargar/esperar el proceso. command_line debe incluir argv[0]
   cuando path apunta a un ejecutable Win32. */
int bk_app_run_sync(const char *path, const char *command_line);
bool bk_proc_launch_arg_copy(char *buffer, uint32_t capacity);
int bk_proc_spawn_thread(const char *name, bk_thread_entry_t entry,
                         void *argument);


/* Idioma global. Las cadenas devueltas son validas hasta cambiar de idioma. */
const char *bk_lang_get(const char *key);
const char *bk_lang_translate(const char *source);
const char *bk_lang_current(void);
uint32_t bk_lang_generation(void);
uint32_t bk_lang_count(void);
bool bk_lang_info(uint32_t index, bk_language_info_t *info);
bool bk_lang_set(const char *code);

/* Red publica. HTTP y HTTPS entregan la respuesta HTTP completa. */
#define BK_NET_SOCKET_TCP 1U
#define BK_NET_SOCKET_UDP 2U
bool bk_net_get_info(bk_net_info_t *info);
#include "bleskernos_net_counters.h"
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
#include "bleskernos_socket_info.h"
uint32_t bk_net_socket_snapshot(bk_socket_info_t *out,uint32_t capacity);
int32_t bk_net_tls_last_error(void);

/* Portapapeles de texto global compartido por aplicaciones nativas. */
#define BK_CLIPBOARD_TEXT_CAPACITY 4096U
bool bk_clipboard_set_text(const char *text);
uint32_t bk_clipboard_get_text(char *buffer, uint32_t capacity);
void bk_clipboard_clear(void);
uint32_t bk_clipboard_generation(void);

/* Descompresion segura para recursos web y archivos. */
int32_t bk_data_inflate_zlib(const void *input, uint32_t input_length,
                             void *output, uint32_t output_capacity);
int32_t bk_data_inflate_gzip(const void *input, uint32_t input_length,
                             void *output, uint32_t output_capacity);

/* Procesos, reloj y sonido. */
uint32_t bk_proc_count(void);
bool bk_proc_info(uint32_t index, bk_process_info_t *info);
uint32_t bk_proc_snapshot(bk_process_info_t *infos, uint32_t capacity);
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

/* Perfilador estructurado: no escribe en COM1. */
bool bk_perf_enabled(void);
void bk_perf_set_enabled(bool enabled);
void bk_perf_reset(void);
bool bk_perf_snapshot(bk_perf_snapshot_t *snapshot, bool reset_interval);
int bk_perf_benchmark(bk_perf_benchmark_t *result);
int bk_perf_benchmark_detailed(bk_perf_benchmark_detail_t *result, uint32_t size);

void bk_proc_exit(void) NORETURN;
void bk_proc_exit_status(int status) NORETURN;
bool bk_time_datetime(bk_datetime_t *datetime);
bool bk_time_can_set_datetime(void);
bool bk_time_set_datetime(const bk_datetime_t *datetime);
bool bk_sound_tone(uint32_t frequency_hz, uint32_t duration_ms);
const char *bk_sound_pcm_name(void);
bool bk_sound_pcm_available(void);
bool bk_sound_pcm_busy(void);
bool bk_sound_play_pcm_u8(const uint8_t *samples, uint32_t length,
                          uint16_t sample_rate_hz, uint8_t volume);
void bk_sound_stop(void);

/* Preferencias de entrada portables. El rango de sensibilidad es 1..10. */
void bk_input_mouse_set_sensitivity(uint8_t sensitivity);
uint8_t bk_input_mouse_get_sensitivity(void);

/* Hardware y volumenes: siempre copian DTO publicos. */
uint32_t bk_device_block_count(void);
bool bk_device_block_info(uint32_t index, bk_block_info_t *info);
uint32_t bk_device_partition_count(void);
bool bk_device_partition_info(uint32_t index, bk_partition_info_t *info);
bool bk_device_pci_info(uint32_t index, bk_pci_info_t *info);
typedef struct {
    uint32_t id,parent_id;uint16_t vendor_id,product_id;
    uint8_t address,speed,device_class,device_subclass,interfaces,port;
    bool connected;
} bk_usb_info_t;
uint32_t bk_device_usb_count(void);
bool bk_device_usb_info(uint32_t index,bk_usb_info_t *info);
uint32_t bk_device_pci_count(void);
uint32_t bk_device_driver_count(void);
bool bk_device_driver_info(uint32_t index, bk_driver_info_t *info);
bool bk_device_volume_info(bk_volume_info_t *info);
bool bk_device_defrag_begin(bool optimize);
bool bk_device_defrag_step(void);
bool bk_device_defrag_status(bk_defrag_info_t *info);
bool bk_device_defrag_cancel(void);
bool bk_device_check_volume(bk_volume_check_report_t *report);
bool bk_device_repair_volume(bk_volume_repair_report_t *repair,
                             bk_volume_check_report_t *after);
bool bk_device_mount_volume(const char *device_name);
bool bk_device_format_fat(const char *device_name, const char *volume_label);

/* Transporte LPT seguro. Los motores PCL/ESC-P/PostScript viven en Ring 3. */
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

/* Ventanas y dibujo: todos los objetos permanecen opacos para la app. */
bk_gui_desktop_t *bk_gui_desktop(void);
bool bk_gui_file_drag_start(bk_gui_window_t *window,const char *path);
/* Copies the alpha silhouette before returning; pixels remain owned by caller. */
bool bk_gui_file_drag_start_icon(bk_gui_window_t *window,const char *path,
                                  const uint32_t *pixels,unsigned width,unsigned height);
void bk_gui_file_drag_cancel(bk_gui_window_t *window);
/* path must have room for 260 bytes. */
bool bk_gui_file_drop_take(bk_gui_window_t *window,const bk_gui_event_t *event,char *path);
uint32_t bk_gui_files_sequence(void);
void bk_gui_files_changed(void);
bk_gui_window_t *bk_gui_create_window(bk_gui_desktop_t *desktop, int x, int y,
                                      int w, int h, const char *title);
/* Aviso modal global del sistema. El texto se copia antes de regresar, por lo
   que title/message pueden vivir en la pila de la aplicacion. */
bool bk_gui_alert(bk_alert_kind_t kind, const char *title,
                  const char *message, int32_t code);
bool bk_gui_error(const char *title, const char *message);
bool bk_gui_network_error(const char *operation, int32_t code);
void bk_gui_set_window_content(bk_gui_window_t *window, bk_gui_paint_t paint,
                               void *context);
void bk_gui_set_window_event_handler(bk_gui_window_t *window,
                                     bk_gui_event_handler_t handler,
                                     void *context);
/* Opt-in para KEY_UP, foco, resize y solicitud de cierre. Una ventana que no
   lo habilita conserva exactamente la semantica historica de la ABI 0.8. */
void bk_gui_window_set_extended_events(bk_gui_window_t *window, bool enabled);
/* Opt-in fast path for opaque/full-frame games and video clients. */
void bk_gui_window_set_streaming(bk_gui_window_t *window, bool enabled);
/* Use GUI drawing helpers; direct pixel indexing requires the full surface. */
void bk_gui_window_set_compact_content(bk_gui_window_t *window, bool enabled);
bool bk_gui_window_present_xrgb(bk_gui_window_t *window,
                                const uint32_t *pixels,
                                uint16_t width, uint16_t height);
void bk_gui_set_window_min_size(bk_gui_window_t *window, int min_w, int min_h);
void bk_gui_close_window(bk_gui_window_t *window);
void bk_gui_focus_window(bk_gui_desktop_t *desktop, bk_gui_window_t *window);
int bk_gui_add_menu(bk_gui_window_t *window, const char *label);
bool bk_gui_add_menu_item(bk_gui_window_t *window, int menu, uint32_t id,
                          const char *label, bk_gui_menu_callback_t callback,
                          void *context);
void bk_gui_destroy_window(bk_gui_desktop_t *desktop, bk_gui_window_t *window);
bool bk_gui_window_is_open(const bk_gui_window_t *window);
void bk_gui_window_set_owner(bk_gui_window_t *window, uint32_t pid);
void bk_gui_window_invalidate(bk_gui_window_t *window);
/* Associates a GFX3D/TinyGL surface with a rectangle of this window. The
 * compositor samples the GPU surface directly; ownership remains with the
 * application. Pass a screen-space rectangle returned by the paint layout. */
bool bk_gui_window_set_gpu_viewport(bk_gui_window_t *window,
                                    uint32_t surface_handle,
                                    uint16_t surface_width,
                                    uint16_t surface_height,
                                    bk_gui_rect_t screen_rect);
void bk_gui_window_clear_gpu_viewport(bk_gui_window_t *window);
bool bk_gui_gpu_viewport_supported(void);
bool bk_gui_window_set_video_viewport(bk_gui_window_t *window,uint32_t source,
                                     uint16_t width,uint16_t height,bk_gui_rect_t screen_rect);
void bk_gui_window_set_text_context(
    bk_gui_window_t *window, bk_gui_rect_t bounds, bool has_selection,
    bool editable, bk_gui_menu_callback_t callback, void *context);
void bk_gui_window_clear_text_context(bk_gui_window_t *window);
bool bk_gui_window_begin_immediate_paint(bk_gui_window_t *window,
                                         bk_gui_surface_t **surface);
void bk_gui_window_end_immediate_paint(bk_gui_window_t *window,
                                       bk_gui_surface_t *surface);
/* Runtime window mode changes for accelerated clients.  set_bounds keeps
 * the same window/context and only changes compositor geometry. */
bool bk_gui_window_set_bounds(bk_gui_window_t *window, bk_gui_rect_t bounds);
void bk_gui_window_set_borderless(bk_gui_window_t *window, bool borderless,
                                  uint8_t drag_height);
bool bk_gui_window_bounds(const bk_gui_window_t *window, bk_gui_rect_t *bounds);
bool bk_gui_window_content_rect(const bk_gui_window_t *window,
                                bk_gui_rect_t *rect);
void bk_gui_surface_clear(bk_gui_surface_t *surface, uint32_t color);
void bk_gui_surface_fill_rect(bk_gui_surface_t *surface, bk_gui_rect_t rect,
                              uint32_t color);
void bk_gui_surface_draw_rect(bk_gui_surface_t *surface, bk_gui_rect_t rect,
                              uint32_t color);
void bk_gui_surface_draw_line(bk_gui_surface_t *surface, int x0, int y0,
                              int x1, int y1, uint32_t color);
void bk_gui_surface_draw_polyline(bk_gui_surface_t *surface,
                                  const bk_gui_point_t *points,
                                  uint32_t count, uint32_t color);
void bk_gui_surface_draw_text(bk_gui_surface_t *surface, int x, int y,
                              const char *text, uint32_t foreground,
                              uint32_t background, bool fill_background);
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

bool bk_font_draw_text(bk_gui_surface_t *surface, uint32_t id, uint16_t size,
                       int x, int y, const char *text, uint32_t length,
                       uint32_t foreground, bk_gui_rect_t clip);
/* Optional synthetic styles and coverage blending; existing API stays crisp. */
bool bk_font_draw_text_styled(bk_gui_surface_t *surface, uint32_t id, uint16_t size,
                       int x, int y, const char *text, uint32_t length,
                       uint32_t foreground, bk_gui_rect_t clip, uint32_t style,
                       int letter_spacing, int word_spacing);

uint16_t bk_gui_text_width_px(const char *text, uint32_t length,
                              uint16_t pixel_height, bool monospace, bool bold);
void bk_gui_surface_draw_text_px(bk_gui_surface_t *surface, int x, int y,
                                 const char *text, uint32_t length,
                                 uint32_t foreground, uint16_t pixel_height,
                                 bool bold, bool italic, bool monospace,
                                 bk_gui_rect_t clip);
bool bk_gui_image_decode_bmp(bk_gui_image_t *image, const void *data,
                             uint32_t length);
bool bk_gui_image_decode_png(bk_gui_image_t *image, const void *data,
                             uint32_t length);
bool bk_gui_image_decode_gif(bk_gui_image_t *image, const void *data,
                             uint32_t length);
bool bk_gui_image_decode_jpeg(bk_gui_image_t *image, const void *data,
                              uint32_t length);
bool bk_gui_image_decode_svg(bk_gui_image_t *image, const void *data,
                             uint32_t length);
void bk_gui_image_free(bk_gui_image_t *image);
/* Cursor de recurso compartido. El recurso debe medir como maximo 32x32.
 * El cursor vuelve automaticamente a la flecha cuando termina el proceso. */
bool bk_gui_cursor_set_resource(const char *resource_name,
                                int hotspot_x, int hotspot_y);
void bk_gui_cursor_reset(void);
/* Global stock cursor roles (Retrosmart); custom images still use bk_gui_cursor_set_resource.
 * WAIT and PROGRESS animate at their source timing. Existing IDs stay stable. */
#define BK_GUI_CURSOR_ARROW 0U
#define BK_GUI_CURSOR_WAIT 1U
#define BK_GUI_CURSOR_SIZE_WE 2U
#define BK_GUI_CURSOR_SIZE_NS 3U
#define BK_GUI_CURSOR_SIZE_NWSE 4U
#define BK_GUI_CURSOR_SIZE_NESW 5U
#define BK_GUI_CURSOR_PROGRESS 6U
#define BK_GUI_CURSOR_TEXT 7U
#define BK_GUI_CURSOR_POINTER 8U
#define BK_GUI_CURSOR_HELP 9U
#define BK_GUI_CURSOR_MOVE 10U
#define BK_GUI_CURSOR_NOT_ALLOWED 11U
#define BK_GUI_CURSOR_CROSSHAIR 12U
#define BK_GUI_CURSOR_ALIAS 13U
#define BK_GUI_CURSOR_ALL_SCROLL 14U
#define BK_GUI_CURSOR_BOTTOM_LEFT_CORNER 15U
#define BK_GUI_CURSOR_BOTTOM_RIGHT_CORNER 16U
#define BK_GUI_CURSOR_BOTTOM_SIDE 17U
#define BK_GUI_CURSOR_CELL 18U
#define BK_GUI_CURSOR_CENTER_PTR 19U
#define BK_GUI_CURSOR_CLOSEDHAND 20U
#define BK_GUI_CURSOR_COL_RESIZE 21U
#define BK_GUI_CURSOR_COLOR_PICKER 22U
#define BK_GUI_CURSOR_CONTEXT_MENU 23U
#define BK_GUI_CURSOR_COPY 24U
#define BK_GUI_CURSOR_DND_MOVE 25U
#define BK_GUI_CURSOR_DND_NO_DROP 26U
#define BK_GUI_CURSOR_DOWN_ARROW 27U
#define BK_GUI_CURSOR_DRAFT 28U
#define BK_GUI_CURSOR_LEFT_ARROW 29U
#define BK_GUI_CURSOR_LEFT_SIDE 30U
#define BK_GUI_CURSOR_NO_DROP 31U
#define BK_GUI_CURSOR_OPENHAND 32U
#define BK_GUI_CURSOR_PENCIL 33U
#define BK_GUI_CURSOR_PIRATE 34U
#define BK_GUI_CURSOR_RIGHT_ARROW 35U
#define BK_GUI_CURSOR_RIGHT_PTR 36U
#define BK_GUI_CURSOR_RIGHT_SIDE 37U
#define BK_GUI_CURSOR_ROW_RESIZE 38U
#define BK_GUI_CURSOR_TOP_LEFT_CORNER 39U
#define BK_GUI_CURSOR_TOP_RIGHT_CORNER 40U
#define BK_GUI_CURSOR_TOP_SIDE 41U
#define BK_GUI_CURSOR_UP_ARROW 42U
#define BK_GUI_CURSOR_VERTICAL_TEXT 43U
#define BK_GUI_CURSOR_WAYLAND_CURSOR 44U
#define BK_GUI_CURSOR_X_CURSOR 45U
#define BK_GUI_CURSOR_ZOOM_IN 46U
#define BK_GUI_CURSOR_ZOOM_OUT 47U
void bk_gui_cursor_set_style(uint8_t style);
/*
 * Recursos compartidos de /SYSTEM/GRAPHICS.PAK.
 * Los nombres no distinguen mayusculas (p. ej. "Folder", "HelpBook",
 * "Network"). La imagen resultante pertenece a la aplicacion y debe liberarse
 * con bk_gui_image_free().
 */
bool bk_graphics_icon_load(const char *name, bk_gui_image_t *image);
uint32_t bk_graphics_icon_count(void);
bool bk_graphics_icon_name(uint32_t index, char *buffer, uint32_t capacity);
void bk_gui_surface_draw_image(bk_gui_surface_t *surface,
                               bk_gui_rect_t destination,
                               bk_gui_rect_t clip,
                               const bk_gui_image_t *image);
/* Opaque XRGB framebuffer blit/scaler: no per-pixel alpha work. */
void bk_gui_surface_draw_xrgb(bk_gui_surface_t *surface,
                              bk_gui_rect_t destination,
                              bk_gui_rect_t clip,
                              const uint32_t *pixels,
                              uint16_t width, uint16_t height);
/* Barras de progreso nativas. INSTALLER usa bloques 3D; CLASSIC es una
 * barra continua con brillo animado. animation_phase puede ser 0 para una
 * barra estatica o incrementarse en cada repintado. */
#define BK_GUI_PROGRESS_INSTALLER 1U
#define BK_GUI_PROGRESS_CLASSIC   2U
void bk_gui_surface_draw_progress(bk_gui_surface_t *surface,
                                  bk_gui_rect_t rect,
                                  uint32_t percent,
                                  uint32_t style,
                                  uint32_t animation_phase);
uint16_t bk_gui_text_width(const char *text);
/* Draw inactive tabs first, then the page, then its active tab. */
void bk_gui_surface_draw_tab(bk_gui_surface_t *surface, bk_gui_rect_t tab,
    const char *label, bool selected, bk_gui_rect_t page);
/* Sliders notify on release; applications own persistence and radio groups. */
bk_gui_widget_t *bk_gui_create_slider(bk_gui_desktop_t *desktop, bk_gui_window_t *window,
    bk_gui_rect_t bounds, int32_t minimum, int32_t maximum, int32_t step,
    int32_t value, bk_gui_widget_callback_t callback);
bk_gui_widget_t *bk_gui_create_choice(bk_gui_desktop_t *desktop, bk_gui_window_t *window,
    bk_gui_rect_t bounds, const char *text, bool radio, bk_gui_widget_callback_t callback);
int32_t bk_gui_slider_get_value(const bk_gui_widget_t *widget);
void bk_gui_slider_set_value(bk_gui_widget_t *widget, int32_t value);
void bk_gui_choice_set_checked(bk_gui_widget_t *widget, bool checked);
bool bk_gui_choice_is_checked(const bk_gui_widget_t *widget);

bk_gui_widget_t *bk_gui_create_button(bk_gui_desktop_t *desktop,
                                      bk_gui_window_t *window,
                                      bk_gui_rect_t bounds,
                                      const char *text,
                                      bk_gui_widget_callback_t callback);
bk_gui_widget_t *bk_gui_create_textbox(bk_gui_desktop_t *desktop,
                                       bk_gui_window_t *window,
                                       bk_gui_rect_t bounds,
                                       const char *text, uint16_t max_length,
                                       bk_gui_widget_callback_t callback);
uint32_t bk_gui_widget_id(const bk_gui_widget_t *widget);
void bk_gui_widget_set_bounds(bk_gui_window_t *window,
                              bk_gui_widget_t *widget,
                              bk_gui_rect_t bounds);
void bk_gui_widget_set_text(bk_gui_widget_t *widget, const char *text);
bool bk_gui_widget_set_icon(bk_gui_widget_t *widget,
                            const char *resource_name);
bool bk_gui_widget_get_text(const bk_gui_widget_t *widget, char *buffer,
                            uint32_t capacity);
void bk_gui_widget_set_enabled(bk_gui_widget_t *widget, bool enabled);
void bk_gui_widget_set_visible(bk_gui_window_t *window,
                               bk_gui_widget_t *widget, bool visible);
void bk_gui_widget_set_focus(bk_gui_window_t *window,
                             bk_gui_widget_t *widget, bool focused);
bool bk_gui_widget_is_focused(const bk_gui_window_t *window,
                              const bk_gui_widget_t *widget);
void bk_gui_scrollbar_init_vertical(bk_gui_scrollbar_t *bar,
                                     bk_gui_rect_t bounds, uint32_t value,
                                     uint32_t visible, uint32_t total);
void bk_gui_scrollbar_paint_vertical(bk_gui_surface_t *surface,
                                      const bk_gui_scrollbar_t *bar);
bool bk_gui_scrollbar_handle_event_vertical(
    const bk_gui_scrollbar_t *bar, bk_gui_scrollbar_drag_t *drag,
    const bk_gui_event_t *event, uint32_t wheel_step, uint32_t *new_value);
void bk_gui_request_paint(void);
void bk_proc_bind_window(bk_gui_window_t *window);
bool bk_proc_exit_requested(void);

/* Alias fuente temporales; no exponen ningun tipo privado. */
#ifndef BK_API_NO_LEGACY_ALIASES
typedef bk_file_entry_t vfs_dir_entry_t;
typedef bk_process_info_t bk_proc_info_t;
typedef bk_memory_info_t system_memory_info_t;
typedef bk_datetime_t rtc_datetime_t;
#define VFS_MAX_PATH        BK_PATH_MAX
#define VFS_MAX_DIR_ENTRIES BK_DIRECTORY_MAX
#define VFS_NODE_DIR        BK_FILE_NODE_DIRECTORY
#define kprintf             bk_console_printf
#define bk_runtime_strlen   bk_string_length
#define bk_runtime_strcmp   bk_string_compare
#define bk_runtime_strncpy  bk_string_copy_n
#define bk_runtime_strcat   bk_string_concat
#define bk_runtime_memcmp   bk_memory_compare
#endif

#endif
