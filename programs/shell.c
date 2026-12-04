#include "../sdk/include/bleskernos_version.h"
#include "../kernel/include/api.h"
#include "../kernel/include/network.h"
#include "../kernel/include/perfmon.h"
/* The real kernel shell is programs/shell.c (see Makefile). Keep recovery
 * builtins here: kernel/console/shell.c is an older, unlinked implementation. */
#include "../kernel/include/recovery_console.h"
#include "../kernel/include/vga.h"
#include "../kernel/include/memory.h"
#include "../kernel/include/pager.h"
#include "../kernel/include/pit.h"
#include "../kernel/include/swap.h"
#include "../kernel/include/pci.h"
#include "../kernel/include/block.h"
#include "../kernel/include/usb_storage.h"
#include "../kernel/include/vfs.h"
#include "../kernel/include/gfx.h"
#include "../kernel/include/gfx3d.h"

#define SHELL_ALIAS_MAX 16
#define SHELL_VAR_MAX 16
#define SHELL_NAME_MAX 24

typedef struct {
    char name[SHELL_NAME_MAX];
    char value[SHELL_MAX_CMD];
} shell_pair_t;

static char history[SHELL_HISTORY_LEN][SHELL_MAX_CMD];
static int history_count;
static int history_idx;
static shell_pair_t aliases[SHELL_ALIAS_MAX];
static shell_pair_t variables[SHELL_VAR_MAX];
static bool exit_requested;
static bool append_argument(char *output,uint32_t capacity,const char *argument);
static char previous_cwd[VFS_MAX_PATH] = "/";

static void copy_text(char *dst, uint32_t capacity, const char *src) {
    if (!dst || !capacity) return;
    bk_runtime_strncpy(dst, src ? src : "", capacity - 1U);
    dst[capacity - 1U] = '\0';
}

static bool append_text(char *dst, uint32_t capacity, const char *src) {
    uint32_t used = (uint32_t)bk_runtime_strlen(dst);
    uint32_t add = (uint32_t)bk_runtime_strlen(src ? src : "");
    if (used + add >= capacity) return false;
    bk_runtime_strcat(dst, src ? src : "");
    return true;
}

static int pair_find(shell_pair_t *pairs, int count, const char *name) {
    for (int i = 0; i < count; i++)
        if (pairs[i].name[0] && bk_runtime_strcmp(pairs[i].name, name) == 0)
            return i;
    return -1;
}

static bool pair_set(shell_pair_t *pairs, int count, const char *name,
                     const char *value) {
    int slot = pair_find(pairs, count, name);
    if (slot < 0) {
        for (int i = 0; i < count; i++) {
            if (!pairs[i].name[0]) { slot = i; break; }
        }
    }
    if (slot < 0 || !name || !name[0]) return false;
    copy_text(pairs[slot].name, sizeof(pairs[slot].name), name);
    copy_text(pairs[slot].value, sizeof(pairs[slot].value), value);
    return true;
}

static void pair_remove(shell_pair_t *pairs, int count, const char *name) {
    int slot = pair_find(pairs, count, name);
    if (slot >= 0) bk_runtime_memset(&pairs[slot], 0, sizeof(pairs[slot]));
}

static void history_add(const char *command) {
    int slot;
    if (!command || !command[0]) return;
    if (history_count && bk_runtime_strcmp(
            history[(history_count - 1) % SHELL_HISTORY_LEN], command) == 0)
        return;
    slot = history_count % SHELL_HISTORY_LEN;
    copy_text(history[slot], sizeof(history[slot]), command);
    history_count++;
    history_idx = history_count;
}

static void erase_input(size_t count) {
    while (count--) vga_putchar('\b');
}

static void readline(char *buffer, size_t capacity) {
    size_t pos = 0;
    bk_runtime_memset(buffer, 0, capacity);
    history_idx = history_count;
    for (;;) {
        char c = bk_input_getchar();
        if (c == '\n' || c == '\r') {
            vga_putchar('\n');
            buffer[pos] = '\0';
            return;
        }
        if (c == '\b') {
            if (pos) { buffer[--pos] = '\0'; vga_putchar('\b'); }
            continue;
        }
        if (c == KEY_UP || c == KEY_DOWN) {
            int oldest = history_count > SHELL_HISTORY_LEN
                       ? history_count - SHELL_HISTORY_LEN : 0;
            if (c == KEY_UP && history_idx > oldest) history_idx--;
            if (c == KEY_DOWN && history_idx < history_count) history_idx++;
            erase_input(pos);
            pos = 0;
            buffer[0] = '\0';
            if (history_idx < history_count) {
                const char *item = history[history_idx % SHELL_HISTORY_LEN];
                copy_text(buffer, capacity, item);
                pos = bk_runtime_strlen(buffer);
                vga_puts(buffer);
            }
            continue;
        }
        if (c >= 32 && pos + 1 < capacity) {
            buffer[pos++] = c;
            buffer[pos] = '\0';
            vga_putchar(c);
        }
    }
}

static int parse_args(char *line, char **argv, int maximum) {
    int argc = 0;
    char *read = line;
    char *write = line;
    while (*read && argc < maximum) {
        char quote = 0;
        while (*read == ' ' || *read == '\t' || *read == '\n' || *read == '\r') read++;
        if (!*read) break;
        argv[argc++] = write;
        while (*read) {
            if (!quote && (*read == ' ' || *read == '\t' ||
                           *read == '\n' || *read == '\r')) break;
            if (*read == '\\' && read[1]) {
                read++;
                *write++ = *read++;
                continue;
            }
            if (*read == '\'' || *read == '"') {
                if (!quote) { quote = *read++; continue; }
                if (quote == *read) { quote = 0; read++; continue; }
            }
            *write++ = *read++;
        }
        /* read puede coincidir con write cuando no hubo comillas. Guardar y
           saltar los separadores antes de escribir el NUL evita perder todos
           los argumentos posteriores al primero. */
        char *next = read;
        while (*next == ' ' || *next == '\t' || *next == '\n' || *next == '\r') next++;
        *write++ = '\0';
        read = next;
    }
    argv[argc] = NULL;
    return argc;
}

static void expand_variables(const char *source, char *output,
                             uint32_t capacity) {
    uint32_t out = 0;
    for (uint32_t i = 0; source && source[i] && out + 1 < capacity;) {
        if (source[i] != '$') { output[out++] = source[i++]; continue; }
        i++;
        char name[SHELL_NAME_MAX];
        uint32_t n = 0;
        while (source[i] && n + 1 < sizeof(name) &&
               ((source[i] >= 'A' && source[i] <= 'Z') ||
                (source[i] >= 'a' && source[i] <= 'z') ||
                (source[i] >= '0' && source[i] <= '9') || source[i] == '_'))
            name[n++] = source[i++];
        name[n] = '\0';
        int slot = pair_find(variables, SHELL_VAR_MAX, name);
        const char *value = slot >= 0 ? variables[slot].value : "";
        while (*value && out + 1 < capacity) output[out++] = *value++;
    }
    output[out] = '\0';
}

static int cmd_cd(int argc, char **argv) {
    const char *path = argc > 1 ? argv[1] : "/";
    char old[VFS_MAX_PATH];
    if (argc > 2) { kprintf("cd: uso: cd [directorio]\n"); return 2; }
    if (bk_runtime_strcmp(path, "~") == 0) path = "/";
    else if (bk_runtime_strcmp(path, "-") == 0) path = previous_cwd;
    copy_text(old, sizeof(old), bk_file_getcwd());
    if (!bk_file_chdir(path)) {
        kprintf("cd: '%s': directorio inexistente o inaccesible\n", path);
        return 1;
    }
    copy_text(previous_cwd, sizeof(previous_cwd), old);
    (void)pair_set(variables, SHELL_VAR_MAX, "OLDPWD", previous_cwd);
    (void)pair_set(variables, SHELL_VAR_MAX, "PWD", bk_file_getcwd());
    if (argc > 1 && bk_runtime_strcmp(argv[1], "-") == 0)
        kprintf("%s\n", bk_file_getcwd());
    return 0;
}

static int cmd_pwd(int argc UNUSED, char **argv UNUSED) {
    kprintf("%s\n", bk_file_getcwd());
    return 0;
}

static int cmd_clear(int argc UNUSED, char **argv UNUSED) { vga_clear(); return 0; }

static int cmd_history(int argc UNUSED, char **argv UNUSED) {
    int first = history_count > SHELL_HISTORY_LEN
              ? history_count - SHELL_HISTORY_LEN : 0;
    for (int i = first; i < history_count; i++)
        kprintf("%u  %s\n", i + 1, history[i % SHELL_HISTORY_LEN]);
    return 0;
}

static int cmd_alias(int argc, char **argv) {
    if (argc == 1) {
        for (int i = 0; i < SHELL_ALIAS_MAX; i++)
            if (aliases[i].name[0])
                kprintf("alias %s='%s'\n", aliases[i].name, aliases[i].value);
        return 0;
    }
    char *equal = argv[1];
    while (*equal && *equal != '=') equal++;
    if (*equal == '=') {
        *equal++ = '\0';
        return pair_set(aliases, SHELL_ALIAS_MAX, argv[1], equal) ? 0 : 1;
    }
    if (argc < 3) { kprintf("Uso: alias nombre comando\n"); return 1; }
    char value[SHELL_MAX_CMD] = "";
    for (int i = 2; i < argc; i++) {
        if (i > 2) append_text(value, sizeof(value), " ");
        append_text(value, sizeof(value), argv[i]);
    }
    return pair_set(aliases, SHELL_ALIAS_MAX, argv[1], value) ? 0 : 1;
}

static int cmd_unalias(int argc, char **argv) {
    if (argc != 2) { kprintf("Uso: unalias nombre\n"); return 1; }
    pair_remove(aliases, SHELL_ALIAS_MAX, argv[1]);
    return 0;
}

static int cmd_set(int argc, char **argv) {
    if (argc == 1) {
        for (int i = 0; i < SHELL_VAR_MAX; i++)
            if (variables[i].name[0])
                kprintf("%s=%s\n", variables[i].name, variables[i].value);
        return 0;
    }
    char *equal = argv[1];
    while (*equal && *equal != '=') equal++;
    if (*equal == '=') {
        *equal++ = '\0';
        return pair_set(variables, SHELL_VAR_MAX, argv[1], equal) ? 0 : 1;
    }
    if (argc < 3) { kprintf("Uso: set NOMBRE=valor\n"); return 1; }
    return pair_set(variables, SHELL_VAR_MAX, argv[1], argv[2]) ? 0 : 1;
}

static int cmd_echo(int argc, char **argv) {
    for (int i = 1; i < argc; i++) {
        if (i > 1) vga_putchar(' ');
        vga_puts(argv[i]);
    }
    vga_putchar('\n');
    return 0;
}

static int cmd_ver(int argc UNUSED, char **argv UNUSED) {
    kprintf("BlesKernOS " BLESKERNOS_VERSION " - Shell 1.2 - API %u\n", bk_sys_api_version());
    return 0;
}


static bool shell_parse_perf_interval(const char *text, uint32_t *value_out) {
    uint32_t value = 0U;
    bool has_digit = false;
    if (!text || !value_out) return false;
    while (*text >= '0' && *text <= '9') {
        has_digit = true;
        value = value * 10U + (uint32_t)(*text - '0');
        text++;
    }
    if (!has_digit || *text) return false;
    *value_out = value;
    return true;
}

static int cmd_perfmon(int argc, char **argv) {
    uint32_t seconds;
    if (argc == 1 || (argc == 2 && bk_runtime_strcmp(argv[1], "status") == 0)) {
        kprintf("perfmon: %s, modo %s; use 'perfmon now' para capturar\n",
                perfmon_enabled() ? "activo" : "inactivo",
                perfmon_watch() ? "watch" : "manual");
        return 0;
    }
    if (argc == 2 && bk_runtime_strcmp(argv[1], "watch") == 0) {
        perfmon_set_enabled(true);
        perfmon_set_watch(true);
        kprintf("perfmon: FPS por proceso y tiempos 3D cada %u s por COM1\n", perfmon_interval_seconds());
        return 0;
    }
    if (argc == 2 && bk_runtime_strcmp(argv[1], "on") == 0) {
        perfmon_set_watch(false);
        perfmon_set_enabled(true);
        kprintf("perfmon: activado y contadores reiniciados\n");
        return 0;
    }
    if (argc == 2 && bk_runtime_strcmp(argv[1], "off") == 0) {
        perfmon_set_enabled(false);
        kprintf("perfmon: desactivado\n");
        return 0;
    }
    if (argc == 2 && bk_runtime_strcmp(argv[1], "reset") == 0) {
        perfmon_reset();
        kprintf("perfmon: contadores reiniciados\n");
        return 0;
    }
    if (argc == 2 && bk_runtime_strcmp(argv[1], "now") == 0) {
        if (!perfmon_enabled()) {
            kprintf("perfmon: esta inactivo; use 'perfmon on' primero\n");
            return 1;
        }
        perfmon_force_report();
        kprintf("perfmon: snapshot solicitado; saldra por COM1 desde el GUI\n");
        return 0;
    }
    if (argc == 3 && bk_runtime_strcmp(argv[1], "interval") == 0 &&
        shell_parse_perf_interval(argv[2], &seconds)) {
        perfmon_set_interval_seconds(seconds);
        kprintf("perfmon: intervalo guardado en %u s; los reportes "
                "automaticos %s\n",
                perfmon_interval_seconds(), perfmon_watch() ? "activos" : "desactivados");
        return 0;
    }
    kprintf("Uso: perfmon [status|on|watch|off|now|reset|interval <10..600>]\n");
    return 2;
}

static int cmd_benchmark(int argc, char **argv) {
    if (argc != 1) {
        kprintf("Uso: benchmark\n");
        return 2;
    }
    (void)argv;
    return perfmon_run_benchmark();
}

static int cmd_savecom1(int argc, char **argv) {
    const char *path = argc > 1 ? argv[1] : "/COM1LOG.TXT";
    uint32_t size;
    uint32_t dropped;

    if (argc > 2) {
        kprintf("Uso: savecom1 [archivo.txt]\n");
        return 2;
    }
    size = vga_com1_log_size();
    dropped = vga_com1_log_dropped();
    if (!vga_com1_log_save(path)) {
        kprintf("savecom1: no se pudo escribir %s\n", path);
        return 1;
    }
    kprintf("savecom1: %u bytes guardados en %s\n", size, path);
    if (dropped)
        kprintf("savecom1: AVISO: el buffer se lleno; %u bytes finales se perdieron\n",
                dropped);
    return 0;
}

static void winelog_sample(const char *label) {
    perfmon_snapshot_t perf;
    pager_diag_t pager;
    swap_stats_t swap;
    kprintf("[WDIAG] %s tick=%u hz=%u\n", label, pit_get_ticks(), pit_get_frequency_hz());
    if (perfmon_enabled() && perfmon_capture_snapshot(&perf, false)) {
        kprintf("[WDIAG:CPU] elapsed_ms=%u busy_ticks=%u ticks=%u switches=%u tsc_mhz=%u "
                "irq_total=%u irq14=%u irq15=%u frames=%u present_max_us=%u\n",
                perf.elapsed_ms, perf.scheduler_busy_ticks, perf.scheduler_ticks,
                perf.scheduler_switches, perf.tsc_mhz, perf.irq_total,
                perf.irq[14], perf.irq[15], perf.gui_frames, perf.present_max_us);
        kprintf("[WDIAG:SERVER] cpu_ticks=%u block_calls=%u block_us=%u ipc_waits=%u ipc_us=%u block_lock_us_system=%u\n",
                perf.wineserver_cpu_ticks, perf.wineserver_io_calls, perf.wineserver_io_us,
                perf.wineserver_ipc_calls, perf.wineserver_ipc_us, perf.block_lock_us);
        for (uint32_t type = 1; type < PERFMON_IO_TYPE_COUNT; type++) {
            const perfmon_io_snapshot_t *io = &perf.io[type];
            if (!io->read_calls && !io->write_calls) continue;
            kprintf("[WDIAG:IO] type=%u reads=%u read_sectors=%u read_avg_us=%u read_max_us=%u "
                    "read_err=%u writes=%u write_sectors=%u write_avg_us=%u write_max_us=%u write_err=%u\n",
                    type, io->read_calls, io->read_sectors, io->read_average_us, io->read_max_us,
                    io->read_failures, io->write_calls, io->write_sectors, io->write_average_us,
                    io->write_max_us, io->write_failures);
        }
    } else kprintf("[WDIAG:CPU] unavailable\n");
    if (pager_diag_try_snapshot(&pager))
        kprintf("[WDIAG:PAGER] faults=%u evictions=%u failures=%u file_hits=%u file_misses=%u released=%u\n",
                pager.faults, pager.evictions, pager.failures, pager.file_hits, pager.file_misses, pager.file_released);
    else kprintf("[WDIAG:PAGER] busy\n");
    if (swap_try_stats(&swap))
        kprintf("[WDIAG:SWAP] enabled=%u used=%u reads=%u writes=%u errors=%u\n",
                swap.enabled, swap.used, swap.reads, swap.writes, swap.io_errors);
    else kprintf("[WDIAG:SWAP] busy\n");
    kprintf("[WDIAG:END] %s\n", label);
}

static int cmd_winelog(int argc, char **argv) {
    uint32_t size = 0U, overwritten = 0U;
    bool active = false;
    if ((argc == 2 || (argc == 3 && !bk_runtime_strcmp(argv[2], "quiet"))) &&
        !bk_runtime_strcmp(argv[1], "start")) {
        bool quiet = argc == 3;
        if (!vga_trace_start(quiet)) { kprintf("winelog: exportacion en curso\n"); return 1; }
        kprintf("winelog: captura circular iniciada (64 KiB)%s\n",
                quiet ? "; COM1 silenciado hasta exportar" : "");
        return 0;
    }
    if (argc == 2 && !bk_runtime_strcmp(argv[1], "status")) {
        vga_trace_status(&size, &overwritten, &active);
        kprintf("winelog: activo=%u bytes=%u sobrescritos=%u\n", active, size, overwritten);
        return 0;
    }
    if (argc == 3 && !bk_runtime_strcmp(argv[1], "sample")) {
        winelog_sample(argv[2]);
        return 0;
    }
    if (argc == 3 && !bk_runtime_strcmp(argv[1], "save")) {
        if (!vga_trace_save(argv[2], &size, &overwritten)) {
            kprintf("winelog: exportacion fallida; use un archivo nuevo, captura conservada\n");
            return 1;
        }
        kprintf("winelog: %u bytes guardados en %s; %u bytes anteriores sobrescritos\n",
                size, argv[2], overwritten);
        return 0;
    }
    kprintf("Uso: winelog start [quiet] | winelog status | winelog sample etiqueta | winelog save archivo-nuevo.txt\n");
    return 2;
}

static int cmd_exit(int argc UNUSED, char **argv UNUSED) {
    exit_requested = true;
    return 0;
}

static bool shell_parse_ipv4(const char *text, uint8_t address[4]) {
    uint32_t value = 0;
    uint8_t part = 0;
    bool has_digit = false;
    if (!text || !address) return false;
    for (;;) {
        char c = *text++;
        if (c >= '0' && c <= '9') {
            value = value * 10U + (uint32_t)(c - '0');
            if (value > 255U) return false;
            has_digit = true;
        } else if (c == '.' || c == '\0') {
            if (!has_digit || part >= 4U) return false;
            address[part++] = (uint8_t)value;
            value = 0;
            has_digit = false;
            if (!c) return part == 4U;
        } else return false;
    }
}

static void shell_print_ipv4(const uint8_t address[4]) {
    kprintf("%u.%u.%u.%u", address[0], address[1], address[2], address[3]);
}

static bool shell_parse_port(const char *text, uint16_t *port) {
    uint32_t value = 0;
    if (!text || !*text || !port) return false;
    while (*text) {
        if (*text < '0' || *text > '9') return false;
        value = value * 10U + (uint32_t)(*text++ - '0');
        if (value > 65535U) return false;
    }
    if (!value) return false;
    *port = (uint16_t)value;
    return true;
}

static bool shell_resolve_target(const char *text, uint8_t address[4]) {
    return shell_parse_ipv4(text, address) ||
           network_resolve(text, address, 5000U);
}

static int cmd_ipconfig(int argc UNUSED, char **argv UNUSED) {
    net_info_t info;
    network_get_info(&info);
    kprintf("NIC registrada: %s  enlace: %s  MTU=%u\n",
            info.device[0] ? info.device : "ninguno",
            info.link_up ? "activo" : "inactivo", info.mtu);
    kprintf("Modulos: NETSTACK=%s TLS=%s  IPv4=%s\n",
            info.stack_ready ? "cargado" : "ausente",
            info.tls_ready ? "cargado" : "ausente",
            info.configured ? "configurada" : "@HAFA97F45");
    kprintf("MAC %x:%x:%x:%x:%x:%x  RX=%u TX=%u drop=%u\n",
            info.mac[0], info.mac[1], info.mac[2], info.mac[3], info.mac[4], info.mac[5],
            info.rx_packets, info.tx_packets, info.rx_dropped);
    kprintf("IPv4 "); shell_print_ipv4(info.address);
    kprintf("  mascara "); shell_print_ipv4(info.netmask);
    kprintf("\ngateway "); shell_print_ipv4(info.gateway);
    kprintf("  DNS "); shell_print_ipv4(info.dns); kprintf("\n");
    return info.device[0] ? 0 : 1;
}

static int cmd_ping(int argc, char **argv) {
    uint8_t address[4] = {0, 0, 0, 0};
    uint32_t elapsed;
    if (argc != 2) {
        kprintf("Uso: ping <ipv4|nombre>\n");
        return 1;
    }
    if (!shell_resolve_target(argv[1], address)) {
        kprintf("ping: DNS no pudo resolver '%s'\n", argv[1]);
        return 1;
    }
    if (!network_ping(address, 3000U, &elapsed)) {
        kprintf("Sin respuesta de %s\n", argv[1]);
        return 1;
    }
    kprintf("@HA8B294EC", argv[1]); shell_print_ipv4(address);
    kprintf("): tiempo=%u ms\n", elapsed);
    return 0;
}

static int cmd_dns(int argc, char **argv) {
    uint8_t address[4];
    if (argc != 2) { kprintf("Uso: dns <nombre>\n"); return 1; }
    if (!network_resolve(argv[1], address, 5000U)) {
        kprintf("DNS: no se pudo resolver %s\n", argv[1]);
        return 1;
    }
    kprintf("%s = ", argv[1]); shell_print_ipv4(address); kprintf("\n");
    return 0;
}

static uint32_t http_body_offset(const uint8_t *response, uint32_t length) {
    for (uint32_t i = 0; i + 3U < length; i++)
        if (response[i] == '\r' && response[i + 1U] == '\n' &&
            response[i + 2U] == '\r' && response[i + 3U] == '\n')
            return i + 4U;
    return 0;
}

static int32_t shell_fetch(const char *url, void *buffer, uint32_t capacity,
                           uint32_t timeout_ms) {
    if (bk_runtime_strncmp(url, "https://", 8U) == 0)
        return network_https_get(url, buffer, capacity, timeout_ms);
    return network_http_get(url, buffer, capacity, timeout_ms);
}

static void shell_print_http_headers(const uint8_t *response,
                                     uint32_t length) {
    uint32_t end = http_body_offset(response, length);
    if (!end || end > length) end = length;
    for (uint32_t i = 0; i < end; i++) vga_putchar((char)response[i]);
    if (!end || response[end - 1U] != '\n') vga_putchar('\n');
}

static int cmd_tcp(int argc, char **argv) {
    uint8_t address[4];
    uint16_t port;
    int socket;
    if (argc != 3 || !shell_parse_port(argv[2], &port) ||
        !shell_resolve_target(argv[1], address)) {
        kprintf("Uso: tcp <ipv4|nombre> <puerto>\n");
        return 1;
    }
    socket = network_socket_open(NET_SOCKET_TCP);
    if (socket < 0) { kprintf("TCP: no hay socket disponible\n"); return 1; }
    if (!network_socket_connect(socket, address, port, 7000U)) {
        kprintf("TCP: conexion fallida a %s:%u\n", argv[1], port);
        network_socket_close(socket);
        return 1;
    }
    kprintf("@HD51565F1", argv[1]); shell_print_ipv4(address);
    kprintf(") puerto %u mediante la NIC registrada\n", port);
    network_socket_close(socket);
    return 0;
}

static int cmd_httphead(int argc, char **argv) {
    uint8_t *response;
    int32_t received;
    if (argc != 2) { kprintf("Uso: httphead <http[s]://url>\n"); return 1; }
    response = (uint8_t *)bk_sys_alloc(16384U);
    if (!response) return 1;
    received = shell_fetch(argv[1], response, 16384U, 15000U);
    if (received <= 0) {
        kprintf("httphead: fallo (TLS=%d)\n", network_tls_last_error());
        bk_sys_free(response);
        return 1;
    }
    shell_print_http_headers(response, (uint32_t)received);
    kprintf("[OK] recibidos %d bytes\n", received);
    bk_sys_free(response);
    return 0;
}

static int cmd_nettest(int argc, char **argv) {
    const char *host = argc > 1 ? argv[1] : "example.com";
    net_info_t before, after;
    uint8_t address[4] = {0, 0, 0, 0};
    uint8_t *response;
    uint32_t elapsed = 0;
    int socket;
    int32_t http_bytes, https_bytes;
    bool ok = true, resolved = false;
    char http_url[192] = "http://";
    char https_url[192] = "https://";
    if (argc > 2) { kprintf("Uso: nettest [nombre]\n"); return 1; }
    network_get_info(&before);
    kprintf("=== Diagnostico de red ===\n");
    kprintf("@H1957E064", before.device[0] ? before.device : "AUSENTE");
    if (before.device[0] && before.link_up) kprintf(" [OK]\n");
    else { kprintf(" [FALLO: no registrada o sin enlace]\n"); ok = false; }
    kprintf("    Esta NIC, no solo el PCI, expone RX=%u TX=%u drop=%u\n",
            before.rx_packets, before.tx_packets, before.rx_dropped);
    kprintf("[2] NETSTACK: %s  TLS: %s\n",
            before.stack_ready ? "OK" : "FALLO",
            before.tls_ready ? "OK" : "FALLO");
    if (!before.stack_ready) ok = false;
    if (!before.configured) {
        kprintf("[3] DHCP: solicitando...\n");
        if (!network_dhcp(10000U)) { kprintf("    [FALLO]\n"); ok = false; }
    }
    network_get_info(&after);
    kprintf("[3] IPv4: "); shell_print_ipv4(after.address);
    kprintf(" gateway="); shell_print_ipv4(after.gateway);
    kprintf(" DNS="); shell_print_ipv4(after.dns);
    kprintf(after.configured ? " [OK]\n" : " [FALLO]\n");
    if (!after.configured) ok = false;
    if (after.configured && network_ping(after.gateway, 3000U, &elapsed))
        kprintf("[4] ICMP gateway: %u ms [OK]\n", elapsed);
    else { kprintf("[4] ICMP gateway: [FALLO]\n"); ok = false; }
    if (network_resolve(host, address, 5000U)) {
        resolved = true;
        kprintf("[5] DNS %s = ", host); shell_print_ipv4(address);
        kprintf(" [OK]\n");
    } else { kprintf("[5] DNS %s: [FALLO]\n", host); ok = false; }
    socket = network_socket_open(NET_SOCKET_TCP);
    if (resolved && socket >= 0 &&
        network_socket_connect(socket, address, 80U, 7000U))
        kprintf("[6] TCP %s:80: [OK]\n", host);
    else { kprintf("[6] TCP %s:80: [FALLO]\n", host); ok = false; }
    if (socket >= 0) network_socket_close(socket);
    response = (uint8_t *)bk_sys_alloc(16384U);
    if (!append_text(http_url, sizeof(http_url), host) ||
        !append_text(http_url, sizeof(http_url), "/") ||
        !append_text(https_url, sizeof(https_url), host) ||
        !append_text(https_url, sizeof(https_url), "/")) {
        if (response) bk_sys_free(response);
        return 1;
    }
    http_bytes = response ? shell_fetch(http_url, response, 16384U, 10000U) : -1;
    kprintf("[7] HTTP: %d bytes %s\n", http_bytes,
            http_bytes > 0 ? "[OK]" : "[FALLO]");
    if (http_bytes <= 0) ok = false;
    https_bytes = response ? shell_fetch(https_url, response, 16384U, 15000U) : -1;
    kprintf("[8] HTTPS/TLS: %d bytes, codigo TLS=%d %s\n",
            https_bytes, network_tls_last_error(),
            https_bytes > 0 ? "[OK]" : "[FALLO]");
    if (https_bytes <= 0) ok = false;
    if (response) bk_sys_free(response);
    network_get_info(&after);
    kprintf("[9] Trafico real por %s: RX +%u, TX +%u %s\n",
            after.device[0] ? after.device : "@H065039C5",
            after.rx_packets - before.rx_packets,
            after.tx_packets - before.tx_packets,
            after.rx_packets > before.rx_packets && after.tx_packets > before.tx_packets
                ? "[OK]" : "[FALLO]");
    if (after.rx_packets <= before.rx_packets ||
        after.tx_packets <= before.tx_packets) ok = false;
    kprintf("=== Resultado: %s ===\n", ok ? "@HE380A975" : "@HE72BF574");
    return ok ? 0 : 1;
}

static int cmd_http_get(int argc, char **argv) {
    uint8_t *response;
    int32_t received;
    uint32_t offset;
    bool save = argc > 0 && bk_runtime_strcmp(argv[0], "wget") == 0;
    if (argc < 2 || argc > 3 || (save && argc != 3) || (!save && argc != 2)) {
        kprintf(save ? "Uso: wget <http://url> [archivo]\n"
                     : "Uso: curl <http://url>\n");
        return 1;
    }
    response = (uint8_t *)bk_sys_alloc(65536U);
    if (!response) { kprintf("HTTP: memoria insuficiente\n"); return 1; }
    received = shell_fetch(argv[1], response, 65536U, 15000U);
    if (received <= 0) {
        kprintf("HTTP/TLS: fallo la descarga de %s (TLS=%d)\n",
                argv[1], network_tls_last_error());
        bk_sys_free(response);
        return 1;
    }
    offset = http_body_offset(response, (uint32_t)received);
    if (save) {
        if (!bk_file_write_all(argv[2], response + offset,
                               (uint32_t)received - offset)) {
            kprintf("wget: no se pudo escribir %s\n", argv[2]);
            bk_sys_free(response);
            return 1;
        }
        kprintf("Guardados %u bytes en %s\n",
                (uint32_t)received - offset, argv[2]);
    } else {
        for (uint32_t i = offset; i < (uint32_t)received; i++)
            vga_putchar((char)response[i]);
        if (!received || response[received - 1] != '\n') vga_putchar('\n');
    }
    bk_sys_free(response);
    return 0;
}

static int cmd_net(int argc, char **argv) {
    if (argc < 2 || bk_runtime_strcmp(argv[1], "info") == 0)
        return cmd_ipconfig(0, NULL);
    if (bk_runtime_strcmp(argv[1], "diag") == 0) {
        if (!netdev_diagnostic()) { kprintf("Diagnostico del controlador no disponible.\n"); return 1; }
        return cmd_ipconfig(0, NULL);
    }
    if (bk_runtime_strcmp(argv[1], "dhcp") == 0) {
        kprintf("Solicitando configuracion DHCP...\n");
        if (!network_dhcp(10000U)) {
            kprintf("DHCP fallo o no hay driver/pila de red.\n");
            return 1;
        }
        return cmd_ipconfig(0, NULL);
    }
    if (bk_runtime_strcmp(argv[1], "test") == 0)
        return cmd_nettest(argc - 1, argv + 1);
    if (bk_runtime_strcmp(argv[1], "static") == 0) {
        uint8_t ip[4], mask[4], gateway[4], dns[4];
        if (argc < 6 || !shell_parse_ipv4(argv[2], ip) ||
            !shell_parse_ipv4(argv[3], mask) ||
            !shell_parse_ipv4(argv[4], gateway) ||
            !shell_parse_ipv4(argv[5], dns)) {
            kprintf("Uso: net static <ip> <mascara> <gateway> <dns>\n");
            return 1;
        }
        return network_configure(ip, mask, gateway, dns) ? 0 : 1;
    }
    kprintf("Uso: net [info|diag|dhcp|test [nombre]|static <ip> <mascara> <gateway> <dns>]\n");
    return 1;
}

bool shell_take_exit_request(void) {
    bool requested = exit_requested;
    exit_requested = false;
    return requested;
}

/* Recovery commands must not be loaded from /SYSTEM/COMMANDS: the whole
 * reason for entering recovery can be a missing/incorrect root volume. */
static int cmd_recovery_help(int argc UNUSED, char **argv UNUSED) {
    kprintf("Recovery builtins (available without files):\n");
    kprintf("  help  bootlog [lines]  root  disks  pci  meminfo  usbdiag\n");
    kprintf("  echo  pwd  cd  clear  ver  history  exit\n");
    kprintf("External commands require /SYSTEM/COMMANDS/*.BEX.\n");
    return 0;
}

static uint32_t recovery_parse_count(const char *arg, uint32_t fallback,
                                     uint32_t limit) {
    uint32_t value = 0U;
    if (!arg || !*arg) return fallback;
    for (const char *p = arg; *p; ++p) {
        if (*p < '0' || *p > '9') return fallback;
        value = value * 10U + (uint32_t)(*p - '0');
        if (value > limit) return limit;
    }
    return value > 0U ? value : fallback;
}

static int cmd_recovery_bootlog(int argc, char **argv) {
    uint32_t snapshot = vga_com1_log_size();
    uint32_t n = recovery_parse_count(argc > 1 ? argv[1] : NULL, 16U, 50U);
    uint32_t start = snapshot;
    uint32_t found = 0U;
    if (start && vga_com1_log_char_at(start - 1U) == '\n') --start;
    while (start && found < n) {
        --start;
        if (vga_com1_log_char_at(start) == '\n') {
            if (++found == n) ++start;
        }
    }
    kprintf("[BOOTLOG] %u lines, %u bytes captured, %u dropped\n",
            n, snapshot, vga_com1_log_dropped());
    for (uint32_t i = start; i < snapshot; ++i) {
        char c = vga_com1_log_char_at(i);
        if (c == '\n' || c == '\r' || c == '\t' ||
            ((uint8_t)c >= 32U && (uint8_t)c <= 126U)) {
            /* In framebuffer recovery print directly, avoiding recursive
             * capture of the replay into the COM1 history. */
            if (recovery_console_graphics_active())
                recovery_console_putchar(c, 7U);
            else
                vga_putchar(c);
        }
    }
    vga_putchar('\n');
    return 0;
}

static int cmd_recovery_mem(int argc, char **argv) {
    if (argc == 2 && !kstrcmp(argv[1], "-k")) {
        mm_subsystem_usage_t usage[MM_SUBSYSTEM_COUNT];
        static const char *const names[] = {
            "other", "gui", "vfs", "vm", "process", "audio", "network", "driver"
        };
        mm_get_subsystem_usage(usage);
        kprintf("Payload del heap en bytes, por etiqueta del asignador:\n");
        for (uint32_t i = 0; i < MM_SUBSYSTEM_COUNT; ++i)
            kprintf("  %s bytes=%u bloques=%u\n", names[i], usage[i].bytes, usage[i].blocks);
        return 0;
    }
    if (argc == 2 && !kstrcmp(argv[1], "-c")) {
        uint32_t entries, bytes, released, peak, handles, private_fds;
        vfs_cache_perf(&entries, &bytes, &released, &peak, &handles, &private_fds);
        kprintf("VFS: entradas=%u bytes=%u expulsiones=%u handles=%u pico=%u privados=%u\n",
                entries, bytes, released, handles, peak, private_fds);
        pager_file_cache_perf(&entries, &bytes, &released);
        kprintf("Paginador: fuentes=%u bytes=%u paginas liberadas=%u\n", entries, bytes, released);
        kprintf("Los contadores de cache son vistas independientes.\n");
        return 0;
    }
    if (argc == 3 && !kstrcmp(argv[1], "-p")) {
        uint32_t pid = 0;
        const char *arg = argv[2];
        for (; *arg >= '0' && *arg <= '9'; ++arg) {
            uint32_t digit = (uint32_t)(*arg - '0');
            if (pid > (0xFFFFFFFFU - digit) / 10U) break;
            pid = pid * 10U + digit;
        }
        if (pid && !*arg) {
            uint32_t mapped, resident, writable, cow, tables;
            if (!paging_memory_pages(pid, &mapped, &resident, &writable, &cow, &tables)) {
                kprintf("PID %u: memoria insuficiente para la consulta.\n", pid);
                return 1;
            }
            uint32_t owned_heap = mm_get_process_usage(pid);
            bool found = tables != 0;
            for (uint32_t index = 0; !found && index < TASK_MAX; ++index) {
                const task_t *task = task_get(index);
                if (!task) break;
                found = task->process_id == pid;
            }
            if (!found) {
                kprintf("PID %u: proceso no encontrado.\n", pid);
                return 1;
            }
            pager_stats_t stats;
            pager_stats(pid, &stats);
            kprintf("PID %u: heap propio=%u B. Vistas (paginas de 4 KiB):\n",
                    pid, owned_heap);
            kprintf("  mapeadas=%u residentes=%u escribibles=%u COW=%u tablas=%u\n",
                    mapped, resident, writable, cow, tables);
            kprintf("  pager virtual=%u anonimas=%u archivo privado=%u archivo limpio=%u prestadas=%u swap=%u\n",
                    stats.virtual_pages, stats.anonymous_pages, stats.file_private_pages,
                    stats.file_clean_pages, stats.borrowed_pages, stats.swapped_pages);
            kprintf("Las vistas residentes pueden compartir marcos con otros PID.\n");
            return 0;
        }
    }
    if (argc != 1) {
        kprintf("Uso: meminfo [-p PID | -k | -c]\n");
        return 1;
    }
    uint32_t heap_pages, vm_pages;
    heap_info_t h;
    system_memory_info_t m;
    mm_get_info(&h);
    mm_get_system_info(&m);
    kprintf("[MEM] RAM total=%u KiB used=%u KiB free=%u KiB\n",
            (uint32_t)(m.total_bytes / 1024U),
            (uint32_t)(m.used_bytes / 1024U),
            (uint32_t)(m.free_bytes / 1024U));
    kprintf("[MEM] Heap used=%u KiB free=%u KiB\n",
            (uint32_t)(h.used_bytes / 1024U),
            (uint32_t)(h.free_bytes / 1024U));
    kprintf("[MEM] Capacidad fuera de los asignadores: %u KiB\n",
            (uint32_t)(m.reserved_bytes / 1024U));
    mm_resident_pages(&heap_pages, &vm_pages);
    kprintf("[MEM] Paginas fisicas asignadas: heap=%u pool_vm=%u\n", heap_pages, vm_pages);
    return 0;
}

static int cmd_recovery_pci(int argc UNUSED, char **argv UNUSED) {
    uint32_t count = pci_device_count();
    kprintf("[PCI] devices=%u\n", count);
    for (uint32_t i = 0; i < count && i < 48U; ++i) {
        const pci_device_t *d = pci_device_at(i);
        if (!d) continue;
        kprintf("  %u:%u.%u %x:%x class=%x/%x prog=%x irq=%u\n",
            (uint32_t)d->bus, (uint32_t)d->slot,
            (uint32_t)d->function, (uint32_t)d->vendor_id,
            (uint32_t)d->device_id, (uint32_t)d->class_code,
            (uint32_t)d->subclass, (uint32_t)d->prog_if,
            (uint32_t)d->interrupt_line);
    }
    return 0;
}

static int cmd_recovery_disks(int argc UNUSED, char **argv UNUSED) {
    uint32_t count = block_count();
    kprintf("[DISKS] block devices=%u\n", count);
    for (uint32_t i = 0; i < count && i < BLOCK_MAX_DEVICES; ++i) {
        block_device_t *d = block_at(i);
        if (!d) continue;
        kprintf("  %s type=%s sectors=%u size=%u readonly=%u\n",
                d->name, block_type_name(d->type), d->sector_count,
                (uint32_t)d->sector_size, (uint32_t)d->read_only);
    }
    return 0;
}

static int cmd_recovery_root(int argc UNUSED, char **argv UNUSED) {
    vfs_dir_entry_t e;
    const char *name = vfs_get_mount_name();
    kprintf("[ROOT] volume=%s cdrom_root=%u cwd=%s\n",
            name && *name ? name : "(none)",
            (uint32_t)vfs_cdrom_is_root(), bk_file_getcwd());
    kprintf("[ROOT] /SYSTEM: %s\n",
            vfs_stat("/SYSTEM", &e) ? "OK" : "NOT FOUND");
    kprintf("[ROOT] VISION.BEX: %s\n",
            (vfs_stat("/SYSTEM/SERVICES/VISION.BEX", &e) &&
             e.type == VFS_NODE_FILE) ? "OK" : "NOT FOUND");
    kprintf("[ROOT] HELP.BEX: %s\n",
            (vfs_stat("/SYSTEM/COMMANDS/HELP.BEX", &e) &&
             e.type == VFS_NODE_FILE) ? "OK" : "NOT FOUND");
    kprintf("[ROOT] If commands are missing, inspect 'disks' and 'pci'.\n");
    return 0;
}

static int cmd_recovery_usbdiag(int argc UNUSED, char **argv UNUSED) {
    usb_storage_diagnostics();
    return 0;
}

/* Available in the actual linked shell, including recovery without disk tools.
 * These tests submit through the public interfaces, not private Intel handles. */
#include "gfxdiag_bench.inc"
static int cmd_gfxdiag(int argc,char **argv) {
    if(argc>1 && bk_runtime_strcmp(argv[1],"bench")==0)return gfxdiag_bench();
    if(argc>1 && bk_runtime_strcmp(argv[1],"test")==0) {
        uint32_t fence=0;
        bool ok=gfx3d_selftest(&fence);
        if(ok && fence)ok=gfx3d_wait_fence(fence);
        kprintf("[GFXDIAG] offscreen triangle/depth/blend %s fence=%u\n",ok?"PASS":"FAIL/unavailable",fence);
        return ok?0:1;
    }
    if(argc>1 && bk_runtime_strcmp(argv[1],"reset")==0) {
        gfx3d_reset();kprintf("[GFXDIAG] 3D reset; next use probes again\n");return 0;
    }
    if(argc>1 && bk_runtime_strcmp(argv[1],"surface")==0) {
        const gfx_info_t *info=gfx_get_info();
        uint32_t handle=0,fence=0;
        if(!info || info->width<192 || info->height<160)return 1;
        uint32_t *pixels=kmalloc(96U*64U*4U);
        if(!pixels)return 1;
        for(uint32_t y=0;y<64;y++)for(uint32_t x=0;x<96;x++)
            pixels[y*96U+x]=((x/8U+y/8U)&1U)?0xFFFFFFFFU:0xFF0060C0U;
        bool ok=gfx_surface_create(96,64,&handle) &&
            gfx_surface_upload(handle,pixels,96,NULL) &&
            gfx_surface_blit(handle,0,0,64,64,96,64,&fence);
        if(ok && fence)ok=gfx_wait_fence(fence);
        if(ok)ok=gfx_copy_rect(64,64,68,68,80,48) && gfx_flush();
        if(handle && !gfx_surface_destroy(handle))ok=false;
        kfree(pixels);
        kprintf("[GFXDIAG] surface + overlap submit/wait %s; inspect checkerboard at 64,64\n",
                ok?"PASS":"FAIL/unavailable");
        return ok?0:1;
    }
    if(argc>1 && bk_runtime_strcmp(argv[1],"info")!=0) {
        kprintf("Uso: gfxdiag [info|test|surface|reset|bench]\n");return 1;
    }
    const gfx_info_t *info=gfx_get_info();
    uint32_t caps=gfx_driver_capabilities();
    kprintf("[GFXDIAG] driver=%s caps=%x fill-hw=%u copy-hw=%u surface-hw=%u CPU-upload=%u VRAM-present=%u\n",
            gfx_driver_name(),caps,!!(caps&GFX_CAP_FILL_HW),!!(caps&GFX_CAP_BITBLT_COPY_HW),
            !!(caps&GFX_CAP_SURFACE_BLIT_HW),!!(caps&GFX_CAP_PRESENT_CPU_COPY),
            !!(caps&GFX_CAP_PRESENT_VRAM_BLIT));
    kprintf("[GFXDIAG] hardware-cursor=%u (optional Intel build; physical validation required)\n",
            !!(caps&GFX_CAP_HW_CURSOR));
    if(info)kprintf("[GFXDIAG] %ux%ux%u pitch=%u framebuffer=%x\n",
                    info->width,info->height,info->bpp,info->pitch,info->framebuffer);
    gfx3d_info_t three={0};
    if(gfx3d_get_info(&three))
        kprintf("[GFXDIAG] 3D=%s transport=%s caps=%x textures=%u depth=%u alpha-test=%u\n",
                three.driver_name,three.transport_name,three.capabilities,
                !!(three.capabilities&GFX3D_CAP_TEXTURES),
                !!(three.capabilities&GFX3D_CAP_DEPTH_BUFFER),
                !!(three.capabilities&GFX3D_CAP_ALPHA_TEST));
    else kprintf("[GFXDIAG] 3D unavailable; software fallback\n");
    return 0;
}

static const shell_cmd_t builtins[] = {
    {"help", "Builtin recovery help", cmd_recovery_help},
    {"bootlog", "Read COM1 log directly from memory", cmd_recovery_bootlog},
    {"mem", "RAM and heap usage", cmd_recovery_mem},
    {"meminfo", "Memoria global, por PID, subsistema o cache", cmd_recovery_mem},
    {"pci", "Detected PCI devices", cmd_recovery_pci},
    {"disks", "Registered block devices", cmd_recovery_disks},
    {"usbdiag", "Read USB HC and physical port status (no disk needed)", cmd_recovery_usbdiag},
    {"gfxdiag", "Graphics capabilities and hardware admission tests", cmd_gfxdiag},
    {"root", "Mounted root and required system files", cmd_recovery_root},
    {"cd", "@H8EBC4DC7", cmd_cd},
    {"pwd", "@H4294EF07", cmd_pwd},
    {"exit", "@H5AA123D8", cmd_exit},
    {"clear", "@H2E1891D8", cmd_clear},
    {"history", "@HA7C2CA78", cmd_history},
    {"alias", "@HD9155830", cmd_alias},
    {"unalias", "@HBD387DAB", cmd_unalias},
    {"set", "@HAE9CD123", cmd_set},
    {"echo", "@H4F69F172", cmd_echo},
    {"ver", "@HB5268117", cmd_ver},
    {"savecom1", "Guarda el log de arranque/COM1 en un archivo TXT", cmd_savecom1},
    {"winelog", "Captura y exporta diagnosticos recientes en RAM", cmd_winelog},
    {"perfmon", "Controla el perfilador de rendimiento por COM1", cmd_perfmon},
    {"benchmark", "Prueba CPU, RAM, video, disco y scheduler", cmd_benchmark},
    {"bench", "Alias de benchmark", cmd_benchmark},
    {"ifconfig", "@HC2EAD0ED", cmd_ipconfig},
    {"ipconfig", "@HC2EAD0ED", cmd_ipconfig},
    {"ping", "@H0E301E9F", cmd_ping},
    {"dns", "@H9E8B08E6", cmd_dns},
    {"tcp", "@H69AA9098", cmd_tcp},
    {"httphead", "@HD9794107", cmd_httphead},
    {"nettest", "@H96534E9C", cmd_nettest},
    {"curl", "@HA1435780", cmd_http_get},
    {"wget", "@HA378DE6A", cmd_http_get},
    {"net", "@H45500667", cmd_net},
    {NULL, NULL, NULL}
};

static bool append_argument(char *output, uint32_t capacity,
                            const char *argument) {
    bool quote = false;
    const char *p = argument ? argument : "";
    uint32_t used;
    for (; *p; p++)
        if (*p == ' ' || *p == '\t' || *p == '\n' || *p == '"') quote = true;
    used = (uint32_t)bk_runtime_strlen(output);
    if (used + 2U > capacity) return false;
    output[used++] = ' ';
    output[used] = '\0';
    if (!quote) return append_text(output, capacity, argument ? argument : "");
    if (used + 2U > capacity) return false;
    output[used++] = '"';
    output[used] = '\0';
    for (p = argument ? argument : ""; *p; p++) {
        char part[3] = {0, 0, 0};
        if (*p == '"' || *p == '\\') part[0] = '\\', part[1] = *p;
        else part[0] = *p;
        if (!append_text(output, capacity, part)) return false;
    }
    used = (uint32_t)bk_runtime_strlen(output);
    if (used + 2U > capacity) return false;
    output[used++] = '"';
    output[used] = '\0';
    return true;
}

static bool launch_external(const char *name, int argc, char **argv) {
    char path[VFS_MAX_PATH] = "/SYSTEM/COMMANDS/";
    char argument[SHELL_MAX_CMD] = "";
    vfs_dir_entry_t command;
    int status;
    append_text(path, sizeof(path), name);
    append_text(path, sizeof(path), ".BEX");
    /* No entrar al cargador con una ruta inexistente: sus diagnósticos son
     * útiles por COM1, pero no pertenecen a la salida normal de la terminal. */
    if (!bk_file_stat(path, &command) || command.type != VFS_NODE_FILE)
        return false;
    append_text(argument, sizeof(argument), name);
    if (!append_argument(argument, sizeof(argument), "--cwd") ||
        !append_argument(argument, sizeof(argument), bk_file_getcwd()))
        return false;
    for (int i = 1; i < argc; i++)
        if (!append_argument(argument, sizeof(argument), argv[i])) return false;

    /* Los comandos comparten el cwd del shell. Esperar al hijo evita carreras
     * entre ls/tree y un cd escrito mientras el proceso anterior arrancaba. */
    status = bk_app_run_sync(path, argument);
    if (status < 0)
        kprintf("%s: no se pudo ejecutar el comando\n", name);
    return true;
}

static void execute(char *line) {
    char original[SHELL_MAX_CMD];
    char expanded[SHELL_MAX_CMD];
    char aliased[SHELL_MAX_CMD];
    char *argv[SHELL_MAX_ARGS + 1];
    int argc;

    copy_text(original, sizeof(original), line);
    history_add(original);
    expand_variables(original, expanded, sizeof(expanded));
    copy_text(aliased, sizeof(aliased), expanded);
    argc = parse_args(aliased, argv, SHELL_MAX_ARGS);
    if (!argc) return;

    int alias = pair_find(aliases, SHELL_ALIAS_MAX, argv[0]);
    if (alias >= 0) {
        char merged[SHELL_MAX_CMD];
        copy_text(merged, sizeof(merged), aliases[alias].value);
        for (int i = 1; i < argc; i++) {
            if(!append_argument(merged,sizeof(merged),argv[i])) {
                kprintf("alias: linea demasiado larga\n");return;
            }
        }
        copy_text(aliased, sizeof(aliased), merged);
        argc = parse_args(aliased, argv, SHELL_MAX_ARGS);
        if (!argc) return;
    }

    if(argc==2 && !bk_runtime_strcmp(argv[1],"--help")) {
        for(int i=0;builtins[i].name;i++)if(!bk_runtime_strcmp(argv[0],builtins[i].name)) {
            char *help_args[]={"help",argv[0],NULL};
            if(launch_external("help",2,help_args))return;
            break;
        }
    }
    /* Enhanced external implementations take precedence when installed;
       recovery builtins still work if the system disk is unavailable. */
    if ((!bk_runtime_strcmp(argv[0],"help") || !bk_runtime_strcmp(argv[0],"mem") ||
         !bk_runtime_strcmp(argv[0],"ping") || !bk_runtime_strcmp(argv[0],"curl") ||
         !bk_runtime_strcmp(argv[0],"wget") || !bk_runtime_strcmp(argv[0],"ipconfig")) &&
        launch_external(argv[0],argc,argv)) return;
    for (int i = 0; builtins[i].name; i++) {
        if (bk_runtime_strcmp(argv[0], builtins[i].name) == 0) {
            builtins[i].func(argc, argv);
            return;
        }
    }
    if (!launch_external(argv[0], argc, argv))
        kprintf("%s: comando no encontrado en /SYSTEM/COMMANDS\n", argv[0]);
}

void shell_execute_line(const char *line) {
    char command[SHELL_MAX_CMD];
    if (!line) return;
    copy_text(command, sizeof(command), line);
    execute(command);
}

void shell_run(void) {
    char line[SHELL_MAX_CMD];
    bool recovering = recovery_console_graphics_active();
    vga_clear();
    if (recovering) {
        kprintf("BlesKernOS Recovery 0.9 (kernel builtins, no disk needed)\n");
        kprintf("Type: help | root | disks | pci | mem | usbdiag | bootlog 20\n");
        /* Never touch the filesystem automatically: the device itself may
         * be hung. root can be invoked explicitly after inspecting logs. */
        cmd_recovery_disks(0, NULL);
        cmd_recovery_bootlog(0, NULL);
    } else {
        kprintf("BlesKernOS Terminal 1.1 - escriba 'help' para obtener ayuda\n");
    }
    while (!exit_requested) {
        kprintf("bles@bleskernos:%s> ", bk_file_getcwd());
        readline(line, sizeof(line));
        execute(line);
    }
    exit_requested = false;
}
