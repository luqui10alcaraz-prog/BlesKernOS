#include "system_tools_common.h"
#include "bleskernos_lan_shares_store.h"

#define SETUP_MIN_API 20U
#define SETUP_TERMS "/SYSTEM/SETUP/TERMS.TXT"
#define SETUP_CORE "/SYSTEM/SETUP/CORE.BKL"
#define SETUP_PROGRAMS "/SYSTEM/SETUP/PROGRAMS.BKL"
#define SETUP_ASSETS "/SYSTEM/SETUP/ASSETS.BKL"
#define SETUP_WINE "/SYSTEM/SETUP/WINE.BKL"
#define SETUP_PACKAGE_CONFIG "/SYSTEM/SETUP/PACKAGES.INI"
#define SETUP_CATALOG "/SYSTEM/SETUP/CATALOG.TXT"
#define SETUP_TARGET "/SYSTEM/SETUP/TARGET.TXT"
#define SETUP_MEDIA_ID "/SYSTEM/SETUP/CDMEDIA.ID"
#define SETUP_CD_PACKAGES "/CDROM/INSTALL/PACKAGES/"
#define SETUP_SHARE_ROOT "/DOCUMENTS/COMPARTIR"
#define SETUP_LAN_CONFIG "/SYSTEM/USER/CONFIG/LAN.INI"

/* Paleta inspirada en asistentes de instalacion de mediados de los 90. */
#define SETUP_FACE       0x00C0C0C0U
#define SETUP_LIGHT      0x00FFFFFFU
#define SETUP_SHADOW     0x00808080U
#define SETUP_DARK       0x00404040U
#define SETUP_NAVY       0x00000080U
#define SETUP_NAVY_2     0x00001858U
#define SETUP_TEAL       0x00008080U
#define SETUP_WHITE      0x00FFFFFFU
#define SETUP_TEXT       0x00101010U
#define SETUP_MUTED      0x00585858U
#define SETUP_SELECT     0x00000080U
#define SETUP_GREEN      0x00007020U
#define SETUP_RED        0x00900000U
#define SETUP_GOLD       0x00E0B84CU

#define SETUP_LANGUAGE_COUNT 3
#define SETUP_ZONE_COUNT 9

typedef enum {
    SETUP_PAGE_WELCOME = 0,
    SETUP_PAGE_LICENSE,
    SETUP_PAGE_IDENTITY,
    SETUP_PAGE_DATETIME,
    SETUP_PAGE_COMPONENTS,
    SETUP_PAGE_NETWORK,
    SETUP_PAGE_SUMMARY,
    SETUP_PAGE_INSTALLING,
    SETUP_PAGE_DONE,
    SETUP_PAGE_ERROR,
    SETUP_PAGE_COUNT
} setup_page_t;

typedef struct {
    const char *code;
    const char *name;
} setup_language_t;

typedef struct {
    int32_t minutes;
    int config_index;
    const char *label;
    const char *place;
} setup_zone_t;

static const setup_language_t g_languages[SETUP_LANGUAGE_COUNT] = {
    {"ES", "Espanol"}, {"EN", "English"}, {"IT", "Italiano"}
};

static const setup_zone_t g_zones[SETUP_ZONE_COUNT] = {
    {-480, 1, "UTC-08:00", "Pacifico"},
    {-360, 2, "UTC-06:00", "Centroamerica"},
    {-300, 3, "UTC-05:00", "Este de America"},
    {-180, 4, "UTC-03:00", "Argentina / Brasil"},
    {   0, 5, "UTC+00:00", "Greenwich"},
    {  60, 6, "UTC+01:00", "Europa central"},
    { 180, 7, "UTC+03:00", "Europa oriental"},
    { 540, 8, "UTC+09:00", "Japon"},
    { 600, 9, "UTC+10:00", "Australia oriental"}
};

static const char *g_step_names[] = {
    "Bienvenida", "Licencia", "Identidad", "Fecha y hora",
    "Componentes", "Red local", "Resumen", "Instalando", "Finalizado"
};

enum { PACKAGE_CORE, PACKAGE_PROGRAMS, PACKAGE_ASSETS, PACKAGE_WINE, PACKAGE_COUNT };
enum { PROFILE_MINIMAL, PROFILE_TYPICAL, PROFILE_COMPLETE, PROFILE_CUSTOM, PROFILE_COUNT };
static const char *g_profile_names[] = {"Minima", "Tipica", "Completa", "Personalizada"};
static const char *g_package_names[] = {"CORE", "PROGRAMS", "ASSETS", "WINE"};
static const char *g_package_labels[] = {
    "Sistema y escritorio", "Aplicaciones y herramientas",
    "Sonidos y documentos", "Compatibilidad con Windows (Wine)"
};
static const char *g_package_paths[] = {SETUP_CORE, SETUP_PROGRAMS, SETUP_ASSETS, SETUP_WINE};
static const char *g_network_labels[] = {"Direccion IPv4", "Mascara", "Puerta de enlace",
                                        "DNS primario", "DNS secundario"};

typedef struct {
    bk_gui_desktop_t *desktop;
    bk_gui_window_t *window;
    bk_gui_widget_t *back_button;
    bk_gui_widget_t *next_button;
    bk_gui_widget_t *cancel_button;
    bk_gui_widget_t *user_box;
    bk_gui_widget_t *computer_box;
    bk_gui_widget_t *date_box;
    bk_gui_widget_t *time_box;
    bk_gui_widget_t *rtc_choice;
    bk_gui_widget_t *keyboard_choice;
    bk_gui_widget_t *group_box, *share_name_box;
    bk_gui_widget_t *share_choice, *write_choice, *tcpip_button;
    bk_gui_widget_t *network_on;
    bk_gui_widget_t *network_dhcp;
    bk_gui_widget_t *lan_visible;
    bk_gui_widget_t *lan_start;
    bk_gui_widget_t *network_boxes[5];
    uint32_t back_id;
    uint32_t next_id;
    uint32_t cancel_id;
    setup_page_t page;
    bool accepted_terms;
    bool catalog_available;
    uint8_t packages;
    uint8_t available_packages;
    uint32_t package_sizes[PACKAGE_COUNT];
    int profile;
    bk_gui_widget_t *profile_choices[PROFILE_COUNT];
    bk_gui_widget_t *package_choices[PACKAGE_COUNT];
    bool startup_sound;
    bool clock_24h;
    bool rtc_available;
    bool set_rtc;
    bk_datetime_t clock_value;
    bool keyboard_es;
    bool configure_network;
    bool use_dhcp;
    bool advertise_lan;
    bool start_lan;
    bk_net_info_t network;
    char workgroup[32], share_name[32];
    bool share_documents, share_write, show_tcpip;
    uint32_t memory_mib;
    char network_fields[5][16];
    bool worker_started;
    bool cancel_warning;
    volatile bool worker_done;
    volatile bool worker_failed;
    volatile uint32_t package_step;
    volatile uint32_t package_completed;
    uint32_t package_total;
    volatile uint32_t file_index;
    volatile uint32_t file_total;
    volatile uint32_t file_bytes_done;
    volatile uint32_t file_bytes_total;
    volatile uint32_t progress_phase;
    volatile uint32_t final_step;
    volatile uint32_t final_completed;
    volatile uint32_t final_total;
    volatile bool finalizing;
    uint32_t last_progress_generation;
    uint32_t last_clock_ms;
    uint32_t last_activity_ms;
    uint32_t transfer_started_ms;
    uint32_t package_input_bytes;
    uint64_t selected_input_bytes;
    uint64_t completed_input_bytes;
    uint32_t current_input_bytes;
    int language_index;
    int zone_index;
    char username[64];
    char target[80];
    char computer_name[48];
    char current_package[48];
    char current_file[128];
    char final_action[128];
    char status[160];
    char error[192];
    char *terms;
} setup_state_t;

typedef struct {
    bk_gui_rect_t content;
    bk_gui_rect_t header;
    bk_gui_rect_t sidebar;
    bk_gui_rect_t page;
    bk_gui_rect_t footer;
    bk_gui_rect_t terms_box;
    bk_gui_rect_t terms_check;
    bk_gui_rect_t language_list;
    bk_gui_rect_t zone_list;
    bk_gui_rect_t clock;
    bk_gui_rect_t sound_check;
    bk_gui_rect_t format_check;
} setup_layout_t;

static setup_state_t *g_setup;
static uint32_t setup_body_font = BK_FONT_MAX_FACES;
static uint32_t setup_heading_font = BK_FONT_MAX_FACES;

static void setup_find_fonts(void) {
    uint32_t count = bk_font_count();
    for (uint32_t i = 0; i < count; i++) {
        bk_font_info_t info;
        if (!bk_font_info(i, &info)) continue;
        if (st_equal_ci(info.name, "Arimo")) setup_body_font = info.id;
        if (st_equal_ci(info.name, "Helvetica Bold Bitmap")) setup_heading_font = info.id;
    }
}

static void setup_text(bk_gui_surface_t *surface, int x, int y, const char *text,
                       uint32_t fg, uint32_t bg, bool fill) {
    bk_gui_rect_t clip = {0, 0, 4096, 4096};
    if (fill || !bk_font_draw_text(surface, setup_body_font, 13, x, y, text,
                                    st_length(text), fg, clip))
        bk_gui_surface_draw_text(surface, x, y, text, fg, bg, fill);
}

static void setup_text_px(bk_gui_surface_t *surface, int x, int y, const char *text,
                          uint32_t length, uint32_t fg, uint16_t size, bool bold,
                          bool italic, bool monospace, bk_gui_rect_t clip) {
    if (!bk_font_draw_text(surface, bold ? setup_heading_font : setup_body_font,
                           bold ? 18 : size, x, y, text, length, fg, clip))
        bk_gui_surface_draw_text_px(surface, x, y, text, length, fg, size, bold,
                                    italic, monospace, clip);
}


static bool setup_package_selected(const setup_state_t *state, int package) {
    return (state->packages & (1U << package)) != 0;
}

static bool setup_catalog_literal(const char **cursor, const char *end, const char *literal) {
    const char *p = *cursor;
    for (; *literal; literal++, p++)
        if (p == end || *p != *literal) return false;
    *cursor = p;
    return true;
}

static bool setup_catalog_number(const char **cursor, const char *end, uint32_t *result) {
    const char *p = *cursor;
    uint32_t value = 0;
    if (p == end || *p < '0' || *p > '9') return false;
    while (p < end && *p >= '0' && *p <= '9') {
        uint32_t digit = (uint32_t)(*p - '0');
        if (value > (0xffffffffU - digit) / 10U) return false;
        value = value * 10U + digit;
        p++;
    }
    *cursor = p;
    *result = value;
    return true;
}

static void setup_load_catalog(setup_state_t *state) {
    static const char header[] = "BKL3-COMPONENTS-1\n";
    void *buffer = NULL;
    uint32_t size = 0;
    if (!bk_file_read_all(SETUP_CATALOG, &buffer, &size) || !buffer) return;
    const char *p = (const char *)buffer;
    const char *end = p + size;
    uint8_t available = 0;
    if (!setup_catalog_literal(&p, end, header)) goto done;
    for (int i = 0; i < PACKAGE_COUNT; i++) {
        uint32_t files;
        if (!setup_catalog_literal(&p, end, g_package_names[i]) ||
            p == end || *p++ != ' ' || !setup_catalog_number(&p, end, &files) ||
            p == end || *p++ != ' ' || !setup_catalog_number(&p, end, &state->package_sizes[i]) ||
            p == end || *p++ != '\n') goto done;
        if (files) available |= (uint8_t)(1U << i);
    }
    if (p == end && (available & 1U)) {
        state->catalog_available = true;
        state->available_packages = available;
    }
done:
    bk_sys_free(buffer);
}

static void setup_select_profile(setup_state_t *state, int profile) {
    state->profile = profile;
    if (profile != PROFILE_CUSTOM) {
        uint8_t mask = profile == PROFILE_MINIMAL ? 1U : profile == PROFILE_TYPICAL ? 7U : 15U;
        state->packages = (uint8_t)(mask & state->available_packages);
    }
}

static void setup_selected_space(const setup_state_t *state, char text[48]) {
    uint32_t kib = 0;
    for (int i = 0; i < PACKAGE_COUNT; i++)
        if (setup_package_selected(state, i))
            kib += state->package_sizes[i] / 1024U + (state->package_sizes[i] % 1024U != 0);
    if (!state->catalog_available) {
        st_copy(text, 48, "Tamano sin catalogo");
        return;
    }
    st_u32(text, 48, kib);
    st_append(text, 48, " KiB de archivos");
}

static bool setup_bad_config_char(char c) {
    return c == '\r' || c == '\n' || c == '=';
}

static bool setup_clean_field(char *text) {
    uint32_t length = st_length(text);
    if (!length) return false;
    for (uint32_t i = 0; i < length; i++)
        if (setup_bad_config_char(text[i])) return false;
    return true;
}

static bool setup_is_leap(uint16_t year) {
    return (year % 4U == 0U && year % 100U != 0U) || year % 400U == 0U;
}

static uint8_t setup_days_in_month(uint16_t year, uint8_t month) {
    static const uint8_t days[] = {31,28,31,30,31,30,31,31,30,31,30,31};
    if (month < 1U || month > 12U) return 30U;
    if (month == 2U && setup_is_leap(year)) return 29U;
    return days[month - 1U];
}

static void setup_adjust_datetime(bk_datetime_t *dt, int32_t offset_minutes) {
    int total;
    int day_delta = 0;
    if (!dt) return;
    total = (int)dt->time.hour * 60 + (int)dt->time.minute + offset_minutes;
    while (total < 0) { total += 1440; day_delta--; }
    while (total >= 1440) { total -= 1440; day_delta++; }
    dt->time.hour = (uint8_t)(total / 60);
    dt->time.minute = (uint8_t)(total % 60);
    while (day_delta > 0) {
        uint8_t dim = setup_days_in_month(dt->date.year, dt->date.month);
        if (dt->date.day < dim) dt->date.day++;
        else {
            dt->date.day = 1U;
            if (dt->date.month < 12U) dt->date.month++;
            else { dt->date.month = 1U; dt->date.year++; }
        }
        day_delta--;
    }
    while (day_delta < 0) {
        if (dt->date.day > 1U) dt->date.day--;
        else {
            if (dt->date.month > 1U) dt->date.month--;
            else { dt->date.month = 12U; dt->date.year--; }
            dt->date.day = setup_days_in_month(dt->date.year, dt->date.month);
        }
        day_delta++;
    }
}

static void setup_two_digits(char out[3], uint32_t value) {
    out[0] = (char)('0' + ((value / 10U) % 10U));
    out[1] = (char)('0' + (value % 10U));
    out[2] = '\0';
}

static bool setup_read_clock_fields(setup_state_t *state, bk_datetime_t *dt) {
    char date[12], time[10];
    if (!bk_gui_widget_get_text(state->date_box, date, sizeof(date)) ||
        !bk_gui_widget_get_text(state->time_box, time, sizeof(time))) return false;
    const char *p = date;
    const char *end = date + st_length(date);
    uint32_t year, month, day, hour, minute, second;
    if (!setup_catalog_number(&p, end, &year) || p != date + 4 || p == end || *p++ != '-' ||
        !setup_catalog_number(&p, end, &month) || p != date + 7 || p == end || *p++ != '-' ||
        !setup_catalog_number(&p, end, &day) || p != end || p != date + 10) return false;
    p = time;
    end = time + st_length(time);
    if (!setup_catalog_number(&p, end, &hour) || p != time + 2 || p == end || *p++ != ':' ||
        !setup_catalog_number(&p, end, &minute) || p != time + 5 || p == end || *p++ != ':' ||
        !setup_catalog_number(&p, end, &second) || p != end || p != time + 8) return false;
    if (year < 1970 || year > 2069 || month < 1 || month > 12 ||
        day < 1 || day > setup_days_in_month((uint16_t)year, (uint8_t)month) ||
        hour > 23 || minute > 59 || second > 59) return false;
    *dt = (bk_datetime_t){{(uint16_t)year,(uint8_t)month,(uint8_t)day},
                          {(uint8_t)hour,(uint8_t)minute,(uint8_t)second}};
    return true;
}

static void setup_show_clock_fields(setup_state_t *state, const bk_datetime_t *dt) {
    char date[12], time[10], digits[3];
    st_u32(date, sizeof(date), dt->date.year);
    st_append(date, sizeof(date), "-");
    setup_two_digits(digits, dt->date.month);
    st_append(date, sizeof(date), digits);
    st_append(date, sizeof(date), "-");
    setup_two_digits(digits, dt->date.day);
    st_append(date, sizeof(date), digits);
    setup_two_digits(time, dt->time.hour);
    st_append(time, sizeof(time), ":");
    setup_two_digits(digits, dt->time.minute);
    st_append(time, sizeof(time), digits);
    st_append(time, sizeof(time), ":");
    setup_two_digits(digits, dt->time.second);
    st_append(time, sizeof(time), digits);
    bk_gui_widget_set_text(state->date_box, date);
    bk_gui_widget_set_text(state->time_box, time);
}

static void setup_signed(char *out, uint32_t capacity, int32_t value) {
    char number[16];
    if (!out || capacity < 2U) return;
    out[0] = '\0';
    if (value < 0) {
        st_append(out, capacity, "-");
        st_u32(number, sizeof(number), (uint32_t)(-value));
    } else {
        st_u32(number, sizeof(number), (uint32_t)value);
    }
    st_append(out, capacity, number);
}

static void setup_set_status(setup_state_t *state, const char *status) {
    st_copy(state->status, sizeof(state->status), status);
    if (state->window) bk_gui_window_invalidate(state->window);
}

static void setup_set_error(setup_state_t *state, const char *error) {
    st_copy(state->error, sizeof(state->error), error);
    bk_sys_log("[SETUP:APP] error: ");
    bk_sys_log(state->error);
    bk_sys_log("\n");
    state->worker_failed = true;
    state->worker_done = true;
    if (state->window) bk_gui_window_invalidate(state->window);
}

static const char *setup_basename(const char *path) {
    const char *name = path;
    if (!path) return "";
    for (const char *scan = path; *scan; scan++)
        if (*scan == '/') name = scan + 1;
    return name;
}

static const char *setup_progress_phase_text(uint32_t phase) {
    switch ((bkl_setup_phase_t)phase) {
        case BKL_SETUP_PHASE_OPENING: return "Abriendo el paquete BKL3...";
        case BKL_SETUP_PHASE_READING_HEADER: return "Leyendo la lista de archivos...";
        case BKL_SETUP_PHASE_DECODING: return "Descomprimiendo el archivo actual...";
        case BKL_SETUP_PHASE_VERIFYING: return "Verificando CRC32...";
        case BKL_SETUP_PHASE_COMMITTING: return "Escribiendo el archivo en FAT32...";
        case BKL_SETUP_PHASE_FILE_DONE: return "Archivo instalado correctamente.";
        case BKL_SETUP_PHASE_PACKAGE_DONE: return "Paquete completado.";
        case BKL_SETUP_PHASE_ERROR: return "La extraccion encontro un error.";
        default: return "Preparando la instalacion...";
    }
}

static void setup_refresh_bkl_progress(setup_state_t *state) {
    bkl_setup_progress_t progress;
    if (!state || state->finalizing || !bk_setup_get_progress(&progress)) return;
    if (progress.generation == state->last_progress_generation) return;
    state->last_progress_generation = progress.generation;
    state->file_index = progress.file_index;
    state->file_total = progress.file_total;
    state->file_bytes_done = progress.file_bytes_done;
    state->file_bytes_total = progress.file_bytes_total;
    state->progress_phase = progress.phase;
    state->current_input_bytes = progress.stream_bytes_read < state->package_input_bytes
        ? progress.stream_bytes_read : state->package_input_bytes;
    st_copy(state->current_file, sizeof(state->current_file),
            setup_basename(progress.path));
}

static void setup_log_final(uint32_t step, uint32_t total,
                            const char *verb, const char *action,
                            uint32_t elapsed_ms, bool result_known,
                            bool ok) {
    char line[256];
    char number[16];
    line[0] = '\0';
    st_append(line, sizeof(line), "[SETUP:APP] final ");
    st_u32(number, sizeof(number), step);
    st_append(line, sizeof(line), number);
    st_append(line, sizeof(line), "/");
    st_u32(number, sizeof(number), total);
    st_append(line, sizeof(line), number);
    st_append(line, sizeof(line), " ");
    st_append(line, sizeof(line), verb);
    st_append(line, sizeof(line), ": ");
    st_append(line, sizeof(line), action ? action : "(sin nombre)");
    if (result_known) {
        st_append(line, sizeof(line), " result=");
        st_append(line, sizeof(line), ok ? "OK" : "FAIL");
        st_append(line, sizeof(line), " elapsed=");
        st_u32(number, sizeof(number), elapsed_ms);
        st_append(line, sizeof(line), number);
        st_append(line, sizeof(line), "ms");
    }
    st_append(line, sizeof(line), "\n");
    bk_sys_log(line);
}

static void setup_final_begin(setup_state_t *state, uint32_t step,
                              uint32_t total, const char *action) {
    state->finalizing = true;
    state->final_step = step;
    state->final_completed = step ? step - 1U : 0U;
    state->final_total = total;
    state->file_index = 0U;
    state->file_total = 0U;
    state->file_bytes_done = 0U;
    state->file_bytes_total = 0U;
    st_copy(state->final_action, sizeof(state->final_action), action);
    setup_set_status(state, action);
    setup_log_final(step, total, "begin", action, 0U, false, false);
}

static bool setup_final_write(setup_state_t *state, uint32_t step,
                              uint32_t total, const char *action,
                              const char *path, const char *data) {
    uint32_t started;
    bool ok;
    setup_final_begin(state, step, total, action);
    started = bk_sys_uptime_ms();
    ok = bk_file_write_all(path, data, st_length(data));
    setup_log_final(step, total, "done", action,
                    bk_sys_uptime_ms() - started, true, ok);
    state->final_completed = step;
    if (state->window) bk_gui_window_invalidate(state->window);
    return ok;
}

static void setup_final_remove(setup_state_t *state, uint32_t step,
                               uint32_t total, const char *action,
                               const char *path) {
    uint32_t started;
    bool ok;
    setup_final_begin(state, step, total, action);
    started = bk_sys_uptime_ms();
    ok = bk_file_remove(path);
    setup_log_final(step, total, "done", action,
                    bk_sys_uptime_ms() - started, true, ok);
    state->final_completed = step;
    if (state->window) bk_gui_window_invalidate(state->window);
}

static void setup_load_terms(setup_state_t *state) {
    void *raw = NULL;
    uint32_t size = 0U;
    if (bk_file_read_all(SETUP_TERMS, &raw, &size) && raw) {
        state->terms = (char *)bk_sys_alloc(size + 1U);
        if (state->terms) {
            for (uint32_t i = 0; i < size; i++) state->terms[i] = ((char *)raw)[i];
            state->terms[size] = '\0';
        }
        bk_sys_free(raw);
    }
    if (!state->terms) {
        const char *fallback =
            "BlesKernOS se distribuye bajo la licencia MIT. Puede usar, "
            "copiar, modificar y distribuir el sistema conservando los avisos "
            "de licencia. El software se entrega tal cual y sin garantia.";
        state->terms = (char *)bk_sys_alloc(st_length(fallback) + 1U);
        if (state->terms) st_copy(state->terms, st_length(fallback) + 1U, fallback);
    }
}

static bool setup_write_configuration(setup_state_t *state,
                                      uint32_t *step, uint32_t total) {
    char profile[256];
    char timezone[192];
    char features[128];
    char datetime[80];
    char language[40];
    char sound[320];
    bool sound_enabled = state->startup_sound && setup_package_selected(state, PACKAGE_ASSETS);
    char offset[24];
    char zone_index[12];
    const setup_zone_t *zone = &g_zones[state->zone_index];
    const setup_language_t *lang = &g_languages[state->language_index];

    profile[0] = '\0';
    st_append(profile, sizeof(profile), "[USER]\r\nName=");
    st_append(profile, sizeof(profile), state->username);
    st_append(profile, sizeof(profile), "\r\nComputerName=");
    st_append(profile, sizeof(profile), state->computer_name);
    st_append(profile, sizeof(profile), "\r\n");

    setup_signed(offset, sizeof(offset), zone->minutes);
    timezone[0] = '\0';
    st_append(timezone, sizeof(timezone), "[TIMEZONE]\r\nOffsetMinutes=");
    st_append(timezone, sizeof(timezone), offset);
    st_append(timezone, sizeof(timezone), "\r\nDisplay=");
    st_append(timezone, sizeof(timezone), zone->label);
    st_append(timezone, sizeof(timezone), "\r\nRegion=");
    st_append(timezone, sizeof(timezone), zone->place);
    st_append(timezone, sizeof(timezone), "\r\n");

    features[0] = '\0';
    st_append(features, sizeof(features), "[FEATURES]\r\nWine=");
    st_append(features, sizeof(features), setup_package_selected(state, PACKAGE_WINE) ? "1" : "0");
    st_append(features, sizeof(features), "\r\nStartupSound=");
    st_append(features, sizeof(features), sound_enabled ? "1" : "0");
    st_append(features, sizeof(features), "\r\n");

    st_u32(zone_index, sizeof(zone_index), (uint32_t)zone->config_index);
    datetime[0] = '\0';
    st_append(datetime, sizeof(datetime), "format=");
    st_append(datetime, sizeof(datetime), state->clock_24h ? "24" : "12");
    st_append(datetime, sizeof(datetime), "\r\ntimezone=");
    st_append(datetime, sizeof(datetime), zone_index);
    st_append(datetime, sizeof(datetime), "\r\n");

    language[0] = '\0';
    st_append(language, sizeof(language), "language=");
    st_append(language, sizeof(language), lang->code);
    st_append(language, sizeof(language), "\r\n");

    st_copy(sound, sizeof(sound), sound_enabled
        ? "[SOUND]\r\nStartupEnabled=1\r\nStartupSound=/SYSTEM/SOUNDS/START.WAV\r\n"
        : "[SOUND]\r\nStartupEnabled=0\r\nStartupSound=/SYSTEM/SOUNDS/START.WAV\r\n");
    st_append(sound, sizeof(sound),
        "SystemEventsEnabled=1\r\n"
        "MasterVolume=100\r\n"
        "WindowOpen=1\r\n"
        "WindowClose=1\r\n"
        "WindowMinimize=1\r\n"
        "WindowRestore=1\r\n"
        "WindowResize=1\r\n"
        "Button=1\r\n"
        "Scroll=1\r\n");

    if (!setup_final_write(state, ++(*step), total, "Guardando PROFILE.INI...",
                           "/SYSTEM/USER/PROFILE.INI", profile)) return false;
    if (!setup_final_write(state, ++(*step), total, "Guardando TIMEZONE.INI...",
                           "/SYSTEM/USER/CONFIG/TIMEZONE.INI", timezone)) return false;
    if (!setup_final_write(state, ++(*step), total, "Guardando DATETIME.INI...",
                           "/SYSTEM/USER/CONFIG/DATETIME.INI", datetime)) return false;
    if (!setup_final_write(state, ++(*step), total, "Guardando LANGUAGE.INI...",
                           "/SYSTEM/USER/CONFIG/LANGUAGE.INI", language)) return false;
    if (!setup_final_write(state, ++(*step), total, "Guardando SOUND.INI...",
                           "/SYSTEM/USER/CONFIG/SOUND.INI", sound)) return false;
    if (!setup_final_write(state, ++(*step), total, "Guardando LICENSE.INI...",
                           "/SYSTEM/USER/LICENSE.INI",
                           "[LICENSE]\r\nAccepted=1\r\nType=MIT\r\n")) return false;
    if (!setup_final_write(state, ++(*step), total, "Guardando FEATURES.INI...",
                           "/SYSTEM/USER/CONFIG/FEATURES.INI", features)) return false;
    if (!setup_final_write(state, ++(*step), total, "Guardando distribucion del teclado...",
                           "/SYSTEM/USER/CONFIG/KEYBD.INI",
                           state->keyboard_es ? "layout=ES\r\n" : "layout=US\r\n")) return false;
    return true;
}

static bool setup_enable_lan_service(const char *path, const char *name, bool enabled) {
    bk_startup_info_t entry = {0};
    for (uint32_t i = 0; i < bk_startup_count(); i++) {
        if (bk_startup_get(i, &entry) && st_equal_ci(entry.path, path)) {
            entry.enabled = enabled;
            return bk_startup_save(&entry);
        }
    }
    st_zero(&entry, sizeof(entry));
    st_copy(entry.path, sizeof(entry.path), path);
    st_copy(entry.name, sizeof(entry.name), name);
    entry.enabled = enabled;
    entry.service = 1U;
    entry.phase = BK_PHASE_DESKTOP;
    entry.order = 20U;
    entry.timeout_ms = 15000U;
    return bk_startup_save(&entry);
}

static bool setup_save_share(const setup_state_t *state) {
    bk_lan_shares_t *shares = bk_sys_alloc(sizeof(*shares));
    if (!shares) return false;
    bool loaded = bk_lan_shares_load(shares);
    bk_file_entry_t existing;
    bool ok = false;
    if (!loaded && bk_file_stat(BK_LAN_SHARES_CONFIG, &existing)) goto done;

    uint32_t index = 0;
    for (; index < shares->count; index++) {
        bk_lan_share_t *entry = &shares->entries[index];
        if (!bk_lan_share_name_equal(entry->name, state->share_name)) continue;
        if (!st_equal_ci(entry->root, SETUP_SHARE_ROOT)) goto done;
        break;
    }
    if (index == BK_LAN_SHARES_MAX) goto done;
    (void)bk_file_mkdir("/DOCUMENTS");
    (void)bk_file_mkdir(SETUP_SHARE_ROOT);
    int anchor = bk_file_anchor_open(SETUP_SHARE_ROOT);
    if (anchor < 0 || !bk_file_close(anchor)) goto done;

    bk_lan_share_t *entry = &shares->entries[index];
    st_zero(entry, sizeof(*entry));
    st_copy(entry->name, sizeof(entry->name), state->share_name);
    st_copy(entry->root, sizeof(entry->root), SETUP_SHARE_ROOT);
    entry->flags = BK_LAN_SHARE_GUEST | (state->share_write ? BK_LAN_SHARE_WRITE : 0U);
    if (index == shares->count) shares->count++;
    shares->enabled = true;
    ok = bk_lan_shares_save(shares) &&
         setup_enable_lan_service("/SYSTEM/SERVICES/LANFILES.BEX", "LAN Files", true);
done:
    bk_sys_free(shares);
    return ok;
}

static bool setup_write_network(setup_state_t *state) {
    char lan[160];
    if (!bk_network_profile_install(state->configure_network, state->use_dhcp,
            state->network_fields[0], state->network_fields[1], state->network_fields[2],
            state->network_fields[3], state->network_fields[4])) return false;

    st_copy(lan, sizeof(lan), "name=");
    st_append(lan, sizeof(lan), state->computer_name);
    st_append(lan, sizeof(lan), "\r\ngroup=");
    st_append(lan, sizeof(lan), state->workgroup);
    st_append(lan, sizeof(lan), "\r\nvisible=");
    st_append(lan, sizeof(lan), state->configure_network && state->advertise_lan ? "1\r\n" : "0\r\n");
    if (!bk_file_write_all(SETUP_LAN_CONFIG ".NEW", lan, st_length(lan)) ||
        !bk_file_rename(SETUP_LAN_CONFIG ".NEW", SETUP_LAN_CONFIG)) return false;

    bool sharing = state->configure_network && state->share_documents;
    return setup_enable_lan_service("/SYSTEM/SERVICES/LAND.BEX", "LAN Discovery",
                                   state->configure_network && (state->start_lan || sharing)) &&
           (!sharing || setup_save_share(state));
}

static bool setup_packages_on_cd(void) {
    static const char prefix[] = "[PACKAGES]\r\nMedia=CDROM\r\n";
    char data[sizeof(prefix) - 1U];
    int fd = bk_file_open(SETUP_PACKAGE_CONFIG, BK_FILE_READ_ONLY);
    if (fd < 0) return false;
    int got = bk_file_read(fd, data, sizeof(data));
    (void)bk_file_close(fd);
    if (got != (int)sizeof(data)) return false;
    for (uint32_t i = 0; i < sizeof(data); i++)
        if (data[i] != prefix[i]) return false;
    return true;
}

static bool setup_read_media_id(const char *path, char id[65]) {
    int fd = bk_file_open(path, BK_FILE_READ_ONLY);
    if (fd < 0) return false;
    int got = bk_file_read(fd, id, 65U);
    (void)bk_file_close(fd);
    if (got != 64) return false;
    for (uint32_t i = 0; i < 64U; i++) {
        char c = id[i];
        if ((c < '0' || c > '9') && (c < 'a' || c > 'f')) return false;
    }
    id[64] = '\0';
    return true;
}

static bool setup_cd_matches(void) {
    char expected[65], actual[65];
    return setup_read_media_id(SETUP_MEDIA_ID, expected) &&
           setup_read_media_id(SETUP_CD_PACKAGES "CDMEDIA.ID", actual) &&
           st_equal_ci(expected, actual);
}

static const char *setup_package_path(const char *local, bool on_cd, char cd_path[96]) {
    if (!on_cd) return local;
    st_copy(cd_path, 96, SETUP_CD_PACKAGES);
    st_append(cd_path, 96, setup_basename(local));
    return cd_path;
}

static bool setup_extract(setup_state_t *state, const char *name,
                          const char *path, uint32_t size, uint32_t step) {
    state->finalizing = false;
    state->package_step = step;
    state->package_completed = step - 1U;
    state->file_index = 0U;
    state->file_total = 0U;
    state->file_bytes_done = 0U;
    state->file_bytes_total = 0U;
    state->progress_phase = BKL_SETUP_PHASE_OPENING;
    state->package_input_bytes = size;
    state->current_input_bytes = 0;
    state->last_progress_generation = 0U;
    state->current_file[0] = '\0';
    st_copy(state->current_package, sizeof(state->current_package),
            setup_basename(path));
    setup_set_status(state, name);
    bool ok = bk_setup_extract_package(path);
    if (ok) {
        state->current_input_bytes = 0;
        state->package_input_bytes = 0;
        state->completed_input_bytes += size;
        state->package_completed = step;
    }
    return ok;
}

static void setup_worker(void *argument) {
    setup_state_t *state = (setup_state_t *)argument;
    uint32_t final_step = 0U;
    const uint32_t final_total = 23U;
    const char *normal_start =
        "[START]\r\nBoot=Normal\r\nFirstRunComplete=1\r\n";
    uint32_t started;
    if (!state) return;

    bool on_cd = setup_packages_on_cd();
    if (on_cd && !setup_cd_matches()) {
        setup_set_error(state, "Inserte el CD de instalacion original y pulse Reintentar.");
        return;
    }

    uint32_t sizes[PACKAGE_COUNT] = {0};
    for (int i = 0; i < PACKAGE_COUNT; i++) {
        if (!setup_package_selected(state, i)) continue;
        char cd_path[96];
        bk_file_entry_t entry;
        if (!bk_file_stat(setup_package_path(g_package_paths[i], on_cd, cd_path), &entry) ||
            !entry.size || entry.type != BK_FILE_NODE_FILE) {
            setup_set_error(state, "Falta un paquete del medio de instalacion.");
            return;
        }
        sizes[i] = entry.size;
        state->selected_input_bytes += sizes[i];
    }
    state->transfer_started_ms = bk_sys_uptime_ms();
    uint32_t package_step = 0;
    for (int i = 0; i < PACKAGE_COUNT; i++) {
        if (!setup_package_selected(state, i)) continue;
        char cd_path[96];
        const char *path = setup_package_path(g_package_paths[i], on_cd, cd_path);
        if ((on_cd && !setup_cd_matches()) ||
            !setup_extract(state, g_package_labels[i], path, sizes[i], ++package_step)) {
            char error[128];
            st_copy(error, sizeof(error), g_package_names[i]);
            st_append(error, sizeof(error), ".BKL no se pudo extraer o verificar.");
            setup_set_error(state, error);
            return;
        }
    }

    bk_sys_log("[SETUP:APP] packages complete; starting visible finalization\n");
    state->package_completed = state->package_total;
    state->finalizing = true;
    state->final_total = final_total;
    if (!setup_write_configuration(state, &final_step, final_total)) {
        setup_set_error(state, "No se pudieron guardar las preferencias.");
        return;
    }

    setup_final_begin(state, ++final_step, final_total, "Guardando configuracion de red y LAN...");
    started = bk_sys_uptime_ms();
    bool network_saved = setup_write_network(state);
    setup_log_final(final_step, final_total, "done", "Guardando configuracion de red y LAN...",
                    bk_sys_uptime_ms() - started, true, network_saved);
    if (!network_saved) {
        setup_set_error(state, "No se pudo guardar la configuracion de red o del servicio LAN.");
        return;
    }
    state->final_completed = final_step;

    setup_final_begin(state, ++final_step, final_total,
                      "Aplicando el idioma seleccionado...");
    started = bk_sys_uptime_ms();
    (void)bk_lang_set(g_languages[state->language_index].code);
    setup_log_final(final_step, final_total, "done",
                    "Aplicando el idioma seleccionado...",
                    bk_sys_uptime_ms() - started, true, true);
    state->final_completed = final_step;

    setup_final_begin(state, ++final_step, final_total, "Ajustando fecha y hora...");
    started = bk_sys_uptime_ms();
    if (state->set_rtc && !bk_time_set_datetime(&state->clock_value)) {
        setup_set_error(state, "El controlador no pudo ajustar el reloj. Revise la fecha y hora.");
        return;
    }
    setup_log_final(final_step, final_total, "done", "Ajustando fecha y hora...",
                    bk_sys_uptime_ms() - started, state->set_rtc, true);
    state->final_completed = final_step;

    /* Keep the pending wizard and its source files intact until the installed
     * configuration has been committed to the regular boot path. */
    setup_final_begin(state, ++final_step, final_total, "Activando el arranque normal...");
    started = bk_sys_uptime_ms();
    const char *start_temp = "/SYSTEM/USER/START.NEW";
    bool started_written = bk_file_write_all(start_temp, normal_start, st_length(normal_start));
    bool activated = started_written && bk_file_sync() &&
                     bk_file_rename(start_temp, "/SYSTEM/USER/START.INI") && bk_file_sync();
    setup_log_final(final_step, final_total, "done", "Activando el arranque normal...",
                    bk_sys_uptime_ms() - started, true, activated);
    if (!activated) {
        setup_set_error(state, "No se pudo activar el arranque normal.");
        return;
    }
    state->final_completed = final_step;
    setup_final_remove(state, ++final_step, final_total,
                       "Eliminando CORE.BKL...", SETUP_CORE);
    setup_final_remove(state, ++final_step, final_total,
                       "Eliminando PROGRAMS.BKL...", SETUP_PROGRAMS);
    setup_final_remove(state, ++final_step, final_total,
                       "Eliminando ASSETS.BKL...", SETUP_ASSETS);
    setup_final_remove(state, ++final_step, final_total,
                       "Eliminando WINE.BKL...", SETUP_WINE);
    setup_final_remove(state, ++final_step, final_total,
                       "Eliminando PACKAGES.INI...", "/SYSTEM/SETUP/PACKAGES.INI");
    setup_final_remove(state, ++final_step, final_total,
                       "Eliminando MANIFEST.TXT...", "/SYSTEM/SETUP/MANIFEST.TXT");
    setup_final_remove(state, ++final_step, final_total,
                       "Eliminando TERMS.TXT...", "/SYSTEM/SETUP/TERMS.TXT");
    setup_final_remove(state, ++final_step, final_total,
                       "Eliminando CDMEDIA.ID...", SETUP_MEDIA_ID);
    setup_final_remove(state, ++final_step, final_total,
                       "Eliminando CATALOG.TXT...", SETUP_CATALOG);
    setup_final_remove(state, ++final_step, final_total,
                       "Eliminando TARGET.TXT...", SETUP_TARGET);
    setup_final_remove(state, ++final_step, final_total,
                       "Cerrando la carpeta temporal SETUP...", "/SYSTEM/SETUP");

    state->final_step = final_total;
    state->final_completed = final_total;
    setup_set_status(state, "Instalacion terminada correctamente.");
    state->worker_done = true;
    bk_sys_log("[SETUP:APP] installation complete; worker done\n");
}

static int setup_visible_step(const setup_state_t *state) {
    if (state->page <= SETUP_PAGE_SUMMARY) return (int)state->page;
    if (state->page == SETUP_PAGE_INSTALLING || state->page == SETUP_PAGE_ERROR)
        return SETUP_PAGE_INSTALLING;
    return SETUP_PAGE_DONE;
}

static const char *setup_page_title(setup_page_t page) {
    switch (page) {
        case SETUP_PAGE_WELCOME: return "Bienvenido a BlesKernOS";
        case SETUP_PAGE_LICENSE: return "Licencia del sistema";
        case SETUP_PAGE_IDENTITY: return "Identidad del equipo";
        case SETUP_PAGE_DATETIME: return "Fecha, hora y region";
        case SETUP_PAGE_COMPONENTS: return "Componentes opcionales";
        case SETUP_PAGE_NETWORK: return "Grupo de trabajo y archivos compartidos";
        case SETUP_PAGE_SUMMARY: return "Listo para instalar";
        case SETUP_PAGE_INSTALLING: return "Instalando BlesKernOS";
        case SETUP_PAGE_DONE: return "Instalacion completada";
        default: return "La instalacion encontro un problema";
    }
}

static const char *setup_page_subtitle(setup_page_t page) {
    switch (page) {
        case SETUP_PAGE_WELCOME: return "Este asistente preparara su nuevo sistema.";
        case SETUP_PAGE_LICENSE: return "Lea los terminos para continuar.";
        case SETUP_PAGE_IDENTITY: return "Elija como se identificaran usted y esta computadora.";
        case SETUP_PAGE_DATETIME: return "Seleccione la zona y compruebe el reloj local.";
        case SETUP_PAGE_COMPONENTS: return "Personalice las funciones que desea instalar.";
        case SETUP_PAGE_NETWORK: return "Configure la identidad del equipo en su red local.";
        case SETUP_PAGE_SUMMARY: return "Revise las opciones antes de copiar los paquetes BKL3.";
        case SETUP_PAGE_INSTALLING: return "No apague ni reinicie el equipo durante este proceso.";
        case SETUP_PAGE_DONE: return "El escritorio estara disponible despues del reinicio.";
        default: return "Los paquetes se conservaron para poder reintentar.";
    }
}

static void setup_layout(setup_state_t *state, setup_layout_t *layout) {
    bk_gui_rect_t c = {0,0,0,0};
    (void)bk_gui_window_content_rect(state->window, &c);
    layout->content = c;
    layout->header = (bk_gui_rect_t){c.x, c.y, c.w, 52};
    layout->sidebar = (bk_gui_rect_t){c.x, c.y + 52, 134, c.h - 96};
    layout->page = (bk_gui_rect_t){c.x + 134, c.y + 52, c.w - 134, c.h - 96};
    layout->footer = (bk_gui_rect_t){c.x, c.y + c.h - 44, c.w, 44};
    layout->terms_box = (bk_gui_rect_t){layout->page.x + 22, layout->page.y + 52,
                                        layout->page.w - 44, 191};
    layout->terms_check = (bk_gui_rect_t){layout->page.x + 24, layout->page.y + 249,
                                          18, 18};
    layout->language_list = (bk_gui_rect_t){layout->page.x + 190,
                                            layout->page.y + 171, 230, 68};
    int right = layout->page.x + layout->page.w - 220;
    layout->zone_list = (bk_gui_rect_t){layout->page.x + 14,
                                        layout->page.y + 62, right - layout->page.x - 22, 201};
    layout->clock = (bk_gui_rect_t){right,
                                    layout->page.y + 62, 206, 122};
    layout->sound_check = (bk_gui_rect_t){layout->page.x + 30,
                                          layout->page.y + 257, 18, 18};
    layout->format_check = (bk_gui_rect_t){right,
                                           layout->page.y + 254, 18, 18};

    /* Los widgets usan coordenadas relativas al cliente de la ventana. */
    bk_gui_widget_set_bounds(state->window, state->back_button,
        (bk_gui_rect_t){c.w - 336, c.h - 39, 96, 27});
    bk_gui_widget_set_bounds(state->window, state->next_button,
        (bk_gui_rect_t){c.w - 232, c.h - 39, 104, 27});
    bk_gui_widget_set_bounds(state->window, state->cancel_button,
        (bk_gui_rect_t){c.w - 120, c.h - 39, 96, 27});
    bk_gui_widget_set_bounds(state->window, state->user_box,
        (bk_gui_rect_t){344, 143, c.w - 374, 24});
    bk_gui_widget_set_bounds(state->window, state->computer_box,
        (bk_gui_rect_t){344, 184, c.w - 374, 24});
    bk_gui_widget_set_bounds(state->window, state->date_box,
        (bk_gui_rect_t){right - c.x + 5, 253, 117, 22});
    bk_gui_widget_set_bounds(state->window, state->time_box,
        (bk_gui_rect_t){right - c.x + 125, 253, 76, 22});
    bk_gui_widget_set_bounds(state->window, state->rtc_choice,
        (bk_gui_rect_t){right - c.x + 4, 277, 197, 24});
    bk_gui_widget_set_bounds(state->window, state->keyboard_choice,
        (bk_gui_rect_t){151, 314, 212, 18});
    bk_gui_widget_set_bounds(state->window, state->network_on,
        (bk_gui_rect_t){154, 125, 241, 23});
    bk_gui_widget_set_bounds(state->window, state->network_dhcp,
        (bk_gui_rect_t){154, 149, 241, 23});
    for (int i = 0; i < 5; i++)
        bk_gui_widget_set_bounds(state->window, state->network_boxes[i],
            (bk_gui_rect_t){299, 176 + i * 20, 125, 20});
    bk_gui_widget_set_bounds(state->window, state->group_box,
        (bk_gui_rect_t){282, 177, 170, 24});
    bk_gui_widget_set_bounds(state->window, state->lan_visible,
        (bk_gui_rect_t){154, 207, 255, 21});
    bk_gui_widget_set_bounds(state->window, state->lan_start,
        (bk_gui_rect_t){154, 231, 282, 21});
    bk_gui_widget_set_bounds(state->window, state->share_choice,
        (bk_gui_rect_t){154, 258, 280, 21});
    bk_gui_widget_set_bounds(state->window, state->share_name_box,
        (bk_gui_rect_t){282, 284, 170, 21});
    bk_gui_widget_set_bounds(state->window, state->write_choice,
        (bk_gui_rect_t){154, 308, 282, 21});
    bk_gui_widget_set_bounds(state->window, state->tcpip_button,
        (bk_gui_rect_t){c.w - 138, 117, 116, 24});
    for (int i = 0; i < PROFILE_COUNT; i++)
        bk_gui_widget_set_bounds(state->window, state->profile_choices[i],
            (bk_gui_rect_t){154 + (i % 2) * 189, 121 + (i / 2) * 25, 180, 24});
    for (int i = 0; i < PACKAGE_COUNT; i++)
        bk_gui_widget_set_bounds(state->window, state->package_choices[i],
            (bk_gui_rect_t){155, 198 + i * 20, c.w - 194, 20});
}

static void setup_widgets(setup_state_t *state) {
    bool identity = state->page == SETUP_PAGE_IDENTITY;
    bool components = state->page == SETUP_PAGE_COMPONENTS;
    bool regional = state->page == SETUP_PAGE_DATETIME;
    bool network = state->page == SETUP_PAGE_NETWORK;
    bool adapter = state->network.device[0] && state->network.stack_ready;
    bool navigating = state->page <= SETUP_PAGE_SUMMARY || state->page == SETUP_PAGE_ERROR;
    bool done = state->page == SETUP_PAGE_DONE;

    bk_gui_widget_set_visible(state->window, state->user_box, identity);
    bk_gui_widget_set_visible(state->window, state->computer_box, identity);
    bk_gui_widget_set_visible(state->window, state->rtc_choice, regional && state->rtc_available);
    bk_gui_widget_set_visible(state->window, state->date_box, regional && state->set_rtc);
    bk_gui_widget_set_visible(state->window, state->time_box, regional && state->set_rtc);
    bk_gui_choice_set_checked(state->rtc_choice, state->set_rtc);
    bk_gui_widget_set_visible(state->window, state->keyboard_choice, regional);
    bk_gui_choice_set_checked(state->keyboard_choice, state->keyboard_es);
    bool lan = network && !state->show_tcpip;
    bool tcpip = network && state->show_tcpip;
    bool sharing = lan && state->configure_network && state->share_documents;
    bk_gui_widget_set_visible(state->window, state->tcpip_button, network && adapter);
    bk_gui_widget_set_text(state->tcpip_button, state->show_tcpip ? "Red local" : "TCP/IP...");
    bk_gui_widget_set_visible(state->window, state->network_on, network && adapter && !state->show_tcpip);
    bk_gui_choice_set_checked(state->network_on, state->configure_network);
    for (int i = 0; i < 5; i++)
        bk_gui_widget_set_visible(state->window, state->network_boxes[i],
            tcpip && state->configure_network && !state->use_dhcp);
    bk_gui_widget_set_visible(state->window, state->network_dhcp, tcpip && state->configure_network);
    bk_gui_choice_set_checked(state->network_dhcp, state->use_dhcp);
    bk_gui_widget_set_visible(state->window, state->group_box, lan);
    bk_gui_widget_set_visible(state->window, state->lan_visible, lan && state->configure_network);
    bk_gui_choice_set_checked(state->lan_visible, state->advertise_lan);
    bk_gui_widget_set_visible(state->window, state->lan_start, lan && state->configure_network);
    bk_gui_choice_set_checked(state->lan_start, state->start_lan || state->share_documents);
    bk_gui_widget_set_enabled(state->lan_start, !state->share_documents);
    bk_gui_widget_set_visible(state->window, state->share_choice, lan && state->configure_network);
    bk_gui_choice_set_checked(state->share_choice, state->share_documents);
    bk_gui_widget_set_visible(state->window, state->share_name_box, sharing);
    bk_gui_widget_set_visible(state->window, state->write_choice, sharing);
    bk_gui_choice_set_checked(state->write_choice, state->share_write);
    for (int i = 0; i < PROFILE_COUNT; i++) {
        bk_gui_widget_set_visible(state->window, state->profile_choices[i],
                                  components && state->catalog_available);
        bk_gui_choice_set_checked(state->profile_choices[i], state->profile == i);
    }
    for (int i = 0; i < PACKAGE_COUNT; i++) {
        bk_gui_widget_set_visible(state->window, state->package_choices[i], components);
        bk_gui_widget_set_enabled(state->package_choices[i],
            i != PACKAGE_CORE && (state->available_packages & (1U << i)) != 0 &&
            (state->catalog_available ? state->profile == PROFILE_CUSTOM : i == PACKAGE_WINE));
        bk_gui_choice_set_checked(state->package_choices[i], setup_package_selected(state, i));
    }
    bk_gui_widget_set_visible(state->window, state->back_button,
                              navigating && state->page != SETUP_PAGE_WELCOME);
    bk_gui_widget_set_visible(state->window, state->next_button,
                              navigating || done);
    bk_gui_widget_set_visible(state->window, state->cancel_button,
                              state->page < SETUP_PAGE_INSTALLING);
    bk_gui_widget_set_text(state->cancel_button, state->cancel_warning ? "Apagar" : "Cancelar");
    bk_gui_widget_set_enabled(state->next_button,
                              state->page != SETUP_PAGE_LICENSE || state->accepted_terms);
    bk_gui_widget_set_text(state->back_button,
        state->page == SETUP_PAGE_ERROR ? "Volver" : "< Atras");
    bk_gui_widget_set_text(state->next_button,
        done ? "Reiniciar" :
        (state->page == SETUP_PAGE_ERROR ? "Reintentar" :
        (state->page == SETUP_PAGE_SUMMARY ? "Instalar" : "Siguiente >")));
}

static void setup_draw_checkbox(bk_gui_surface_t *surface, bk_gui_rect_t rect,
                                bool checked, const char *label) {
    bk_gui_surface_fill_rect(surface, rect, SETUP_WHITE);
    bk_gui_surface_draw_rect(surface, rect, SETUP_DARK);
    bk_gui_surface_fill_rect(surface,
        (bk_gui_rect_t){rect.x + 1, rect.y + 1, rect.w - 2, 1}, SETUP_SHADOW);
    bk_gui_surface_fill_rect(surface,
        (bk_gui_rect_t){rect.x + 1, rect.y + 1, 1, rect.h - 2}, SETUP_SHADOW);
    if (checked) {
        bk_gui_surface_draw_line(surface, rect.x + 3, rect.y + 9,
                                 rect.x + 7, rect.y + 14, SETUP_NAVY);
        bk_gui_surface_draw_line(surface, rect.x + 7, rect.y + 14,
                                 rect.x + 15, rect.y + 3, SETUP_NAVY);
    }
    setup_text(surface, rect.x + 27, rect.y + 5,
                             label, SETUP_TEXT, 0, false);
}

static void setup_draw_list(bk_gui_surface_t *surface, bk_gui_rect_t rect,
                            int count, int selected, bool zones) {
    st_draw_panel(surface, rect, SETUP_WHITE);
    for (int i = 0; i < count; i++) {
        bk_gui_rect_t row = {rect.x + 3, rect.y + 3 + i * 22, rect.w - 6, 21};
        bool active = i == selected;
        if (active) bk_gui_surface_fill_rect(surface, row, SETUP_SELECT);
        if (zones) {
            setup_text(surface, row.x + 5, row.y + 6,
                g_zones[i].label, active ? SETUP_WHITE : SETUP_TEXT, 0, false);
            setup_text(surface, row.x + 86, row.y + 6,
                g_zones[i].place, active ? SETUP_WHITE : SETUP_MUTED, 0, false);
        } else {
            setup_text(surface, row.x + 8, row.y + 6,
                g_languages[i].name, active ? SETUP_WHITE : SETUP_TEXT, 0, false);
        }
    }
}

static void setup_draw_terms(bk_gui_surface_t *surface, bk_gui_rect_t panel, const char *text) {
    bk_gui_rect_t clip = {panel.x + 8, panel.y + 7, panel.w - 16, panel.h - 14};
    const uint16_t font_size = 13;
    for (int y = clip.y; *text && y + 15 <= clip.y + clip.h; y += 15) {
        const char *end = text;
        const char *break_at = NULL;
        while (*end && *end != '\r' && *end != '\n') {
            if (*end == ' ') break_at = end;
            uint32_t n = (uint32_t)(end - text + 1);
            uint16_t width = bk_font_text_width(setup_body_font, font_size, text, n);
            if ((width ? width : bk_gui_text_width_px(text, n, font_size, false, false))
                    > (uint32_t)clip.w) {
                if (break_at && break_at > text) end = break_at;
                break;
            }
            end++;
        }
        if (end == text && *end && *end != '\r' && *end != '\n') end++;
        setup_text_px(surface, clip.x, y, text, (uint32_t)(end - text),
                                    SETUP_TEXT, font_size, false, false, false, clip);
        text = end;
        while (*text == ' ' || *text == '\r' || *text == '\n') text++;
    }
}

static int setup_clock_axis(unsigned tick) {
    static const uint8_t quarter[] = {0,10,21,31,41,50,59,67,74,81,87,91,95,98,99,100};
    tick %= 60;
    unsigned position = tick % 30;
    int value = quarter[position <= 15 ? position : 30 - position];
    return tick < 30 ? value : -value;
}

static void setup_clock_hand(bk_gui_surface_t *surface, int x, int y,
                             unsigned tick, unsigned length, uint32_t color) {
    bk_gui_surface_draw_line(surface, x, y,
        x + setup_clock_axis(tick) * (int)length / 100,
        y - setup_clock_axis(tick + 15) * (int)length / 100, color);
}

static void setup_draw_clock(bk_gui_surface_t *surface, bk_gui_rect_t rect,
                             const bk_datetime_t *dt, bool format_24h) {
    char hh[3], mm[3], ss[3], text[32];
    uint32_t hour = dt->time.hour;
    const char *suffix = "";
    if (!format_24h) {
        suffix = hour >= 12U ? " PM" : " AM";
        hour %= 12U;
        if (!hour) hour = 12U;
    }
    setup_two_digits(hh, hour);
    setup_two_digits(mm, dt->time.minute);
    setup_two_digits(ss, dt->time.second);
    text[0]='\0'; st_append(text,sizeof(text),hh); st_append(text,sizeof(text),":");
    st_append(text,sizeof(text),mm); st_append(text,sizeof(text),":");
    st_append(text,sizeof(text),ss); st_append(text,sizeof(text),suffix);
    st_draw_panel(surface, rect, SETUP_WHITE);
    int x = rect.x + rect.w / 2;
    int y = rect.y + 49;
    for (unsigned i = 0; i < 60; i++) {
        int dx = setup_clock_axis(i), dy = setup_clock_axis(i + 15);
        int inside = i % 5 == 0 ? 33 : 39;
        bk_gui_surface_draw_line(surface, x + dx * inside / 100, y - dy * inside / 100,
                                 x + dx * 41 / 100, y - dy * 41 / 100, SETUP_NAVY);
    }
    setup_clock_hand(surface, x, y, (dt->time.hour % 12) * 5 + dt->time.minute / 12, 25, SETUP_DARK);
    setup_clock_hand(surface, x, y, dt->time.minute, 34, SETUP_NAVY);
    setup_clock_hand(surface, x, y, dt->time.second, 37, SETUP_RED);
    bk_gui_surface_fill_rect(surface,(bk_gui_rect_t){x-2,y-2,5,5},SETUP_DARK);
    setup_text_px(surface, rect.x + 64, rect.y + 96,
        text, st_length(text), SETUP_NAVY, 14, true, false, false, rect);
}

static void setup_draw_raised_square(bk_gui_surface_t *surface,
                                     bk_gui_rect_t rect, uint32_t face,
                                     bool active, bool completed) {
    /* Two-pixel Win9x-style bevel: white top/left, dark bottom/right. */
    bk_gui_surface_fill_rect(surface, rect, face);
    bk_gui_surface_fill_rect(surface,
        (bk_gui_rect_t){rect.x, rect.y, rect.w, 1}, SETUP_LIGHT);
    bk_gui_surface_fill_rect(surface,
        (bk_gui_rect_t){rect.x, rect.y, 1, rect.h}, SETUP_LIGHT);
    bk_gui_surface_fill_rect(surface,
        (bk_gui_rect_t){rect.x + 1, rect.y + 1, rect.w - 2, 1},
        active ? 0x00FFF0A0U : 0x00E0E0E0U);
    bk_gui_surface_fill_rect(surface,
        (bk_gui_rect_t){rect.x + 1, rect.y + 1, 1, rect.h - 2},
        active ? 0x00FFF0A0U : 0x00E0E0E0U);
    bk_gui_surface_fill_rect(surface,
        (bk_gui_rect_t){rect.x, rect.y + rect.h - 1, rect.w, 1}, SETUP_DARK);
    bk_gui_surface_fill_rect(surface,
        (bk_gui_rect_t){rect.x + rect.w - 1, rect.y, 1, rect.h}, SETUP_DARK);
    bk_gui_surface_fill_rect(surface,
        (bk_gui_rect_t){rect.x + 1, rect.y + rect.h - 2, rect.w - 2, 1},
        SETUP_SHADOW);
    bk_gui_surface_fill_rect(surface,
        (bk_gui_rect_t){rect.x + rect.w - 2, rect.y + 1, 1, rect.h - 2},
        SETUP_SHADOW);

    if (completed) {
        bk_gui_surface_draw_line(surface, rect.x + 4, rect.y + 8,
                                 rect.x + 7, rect.y + 12, SETUP_WHITE);
        bk_gui_surface_draw_line(surface, rect.x + 7, rect.y + 12,
                                 rect.x + 13, rect.y + 4, SETUP_WHITE);
        bk_gui_surface_draw_line(surface, rect.x + 4, rect.y + 9,
                                 rect.x + 7, rect.y + 13, SETUP_DARK);
    } else if (active) {
        bk_gui_surface_fill_rect(surface,
            (bk_gui_rect_t){rect.x + 6, rect.y + 6, 4, 4}, SETUP_NAVY_2);
        bk_gui_surface_fill_rect(surface,
            (bk_gui_rect_t){rect.x + 7, rect.y + 7, 2, 2}, SETUP_LIGHT);
    }
}

static void setup_draw_sidebar(bk_gui_surface_t *surface,
                               const setup_layout_t *layout,
                               const setup_state_t *state) {
    int current = setup_visible_step(state);
    bk_gui_surface_fill_rect(surface, layout->sidebar, SETUP_NAVY_2);
    bk_gui_surface_fill_rect(surface,
        (bk_gui_rect_t){layout->sidebar.x + layout->sidebar.w - 2,
                        layout->sidebar.y, 2, layout->sidebar.h}, SETUP_DARK);
    setup_text(surface, layout->sidebar.x + 15,
        layout->sidebar.y + 18, "PASOS", SETUP_GOLD, 0, false);
    for (int i=0;i<(int)(sizeof(g_step_names)/sizeof(g_step_names[0]));i++) {
        bk_gui_rect_t row = {layout->sidebar.x + 8,
                             layout->sidebar.y + 37 + i*24,
                             layout->sidebar.w - 16, 22};
        if (i == current) {
            bk_gui_surface_fill_rect(surface, row, SETUP_TEAL);
            bk_gui_surface_draw_rect(surface, row, SETUP_LIGHT);
        }
        setup_draw_raised_square(surface,
            (bk_gui_rect_t){row.x+5,row.y+3,16,16},
            i < current ? SETUP_GREEN :
            (i == current ? SETUP_GOLD : SETUP_SHADOW),
            i == current, i < current);
        setup_text(surface, row.x + 28, row.y + 6,
            g_step_names[i], i == current ? SETUP_WHITE : 0x00D8D8D8U, 0, false);
    }
}

static void setup_draw_summary_line(bk_gui_surface_t *surface, int x, int y,
                                    const char *label, const char *value) {
    setup_text(surface, x, y, label, SETUP_MUTED, 0, false);
    setup_text(surface, x + 150, y, value, SETUP_TEXT, 0, false);
}

static void setup_draw_segmented_bar(bk_gui_surface_t *surface,
                                     bk_gui_rect_t rect,
                                     uint32_t percent) {
    bk_gui_surface_draw_progress(surface, rect, percent,
                                 BK_GUI_PROGRESS_INSTALLER, 0U);
}

static uint32_t setup_file_percent(const setup_state_t *state) {
    if (!state) return 0U;
    if (state->finalizing) {
        if (!state->final_total) return 0U;
        return (uint32_t)(((uint64_t)state->final_completed * 100U) /
                          state->final_total);
    }
    if (!state->file_bytes_total) {
        return state->progress_phase == BKL_SETUP_PHASE_FILE_DONE ? 100U : 0U;
    }
    return (uint32_t)(((uint64_t)state->file_bytes_done * 100U) /
                      state->file_bytes_total);
}

static uint32_t setup_package_fraction_milli(const setup_state_t *state) {
    uint32_t completed_files;
    uint32_t current_milli = 0U;
    if (!state || !state->file_total) return 0U;
    completed_files = state->file_index ? state->file_index - 1U : 0U;
    if (state->progress_phase == BKL_SETUP_PHASE_FILE_DONE ||
        state->progress_phase == BKL_SETUP_PHASE_PACKAGE_DONE) {
        completed_files = state->file_index;
    } else if (state->file_bytes_total) {
        current_milli = (uint32_t)(((uint64_t)state->file_bytes_done * 1000U) /
                                   state->file_bytes_total);
    }
    if (completed_files > state->file_total) completed_files = state->file_total;
    return (uint32_t)((((uint64_t)completed_files * 1000U) + current_milli) /
                      state->file_total);
}

static uint32_t setup_total_percent(const setup_state_t *state) {
    uint32_t package_milli;
    uint64_t total_milli;
    if (!state || !state->package_total) return 0U;
    if (state->finalizing) return 100U;
    package_milli = setup_package_fraction_milli(state);
    total_milli = (uint64_t)state->package_completed * 1000U + package_milli;
    return (uint32_t)((total_milli * 100U) /
                      ((uint64_t)state->package_total * 1000U));
}

static void setup_transfer_text(const setup_state_t *state, char detail[96]) {
    char number[16];
    uint32_t elapsed = (bk_sys_uptime_ms() - state->transfer_started_ms) / 1000U;
    uint32_t done = (uint32_t)((state->completed_input_bytes + state->current_input_bytes) >> 10);
    uint32_t total = (uint32_t)(state->selected_input_bytes >> 10);
    uint32_t speed = elapsed ? done / elapsed : 0U;
    st_u32(detail, 96, done);
    st_append(detail, 96, " KiB leidos");
    if (!state->finalizing && elapsed >= 5 && speed && total >= done) {
        st_u32(number, sizeof(number), speed);
        st_append(detail, 96, "   ");
        st_append(detail, 96, number);
        st_append(detail, 96, " KiB/s   ~");
        st_u32(number, sizeof(number), (total - done) / speed);
        st_append(detail, 96, number);
        st_append(detail, 96, " s");
    }
}

static void setup_draw_activity(bk_gui_surface_t *surface, int x, int y,
                                uint32_t frame) {
    for (uint32_t i = 0U; i < 8U; i++) {
        uint32_t color = i == (frame % 8U) ? SETUP_GOLD : SETUP_SHADOW;
        bk_gui_rect_t block = {x + (int)i * 13, y, 9, 7};
        bk_gui_surface_fill_rect(surface, block, color);
        bk_gui_surface_fill_rect(surface,
            (bk_gui_rect_t){block.x, block.y, block.w, 1}, SETUP_LIGHT);
        bk_gui_surface_fill_rect(surface,
            (bk_gui_rect_t){block.x, block.y, 1, block.h}, SETUP_LIGHT);
        bk_gui_surface_fill_rect(surface,
            (bk_gui_rect_t){block.x, block.y + block.h - 1, block.w, 1}, SETUP_DARK);
        bk_gui_surface_fill_rect(surface,
            (bk_gui_rect_t){block.x + block.w - 1, block.y, 1, block.h}, SETUP_DARK);
    }
}

static void setup_paint(bk_gui_window_t *window UNUSED,
                        bk_gui_surface_t *surface, void *context) {
    setup_state_t *state = (setup_state_t *)context;
    setup_layout_t l;
    bk_datetime_t dt;
    if (!state || !surface) return;
    setup_layout(state, &l);
    setup_widgets(state);

    bk_gui_surface_fill_rect(surface, l.content, SETUP_FACE);
    bk_gui_surface_fill_rect(surface, l.header, SETUP_NAVY);
    bk_gui_surface_fill_rect(surface,
        (bk_gui_rect_t){l.header.x,l.header.y+l.header.h-2,l.header.w,2}, SETUP_GOLD);
    setup_text_px(surface, l.header.x+20, l.header.y+11,
        "BlesKernOS 0.10", 15, SETUP_WHITE, 20, true, false, false, l.header);
    setup_text(surface, l.header.x+22, l.header.y+35,
        "Asistente de instalacion y primer inicio", 0x00D8D8E8U, 0, false);
    setup_draw_sidebar(surface, &l, state);
    bk_gui_surface_fill_rect(surface, l.page, SETUP_FACE);
    bk_gui_surface_fill_rect(surface, l.footer, SETUP_FACE);
    bk_gui_surface_fill_rect(surface,
        (bk_gui_rect_t){l.footer.x,l.footer.y,l.footer.w,1}, SETUP_SHADOW);
    bk_gui_surface_fill_rect(surface,
        (bk_gui_rect_t){l.footer.x,l.footer.y+1,l.footer.w,1}, SETUP_LIGHT);

    setup_text_px(surface, l.page.x+20, l.page.y+15,
        setup_page_title(state->page), st_length(setup_page_title(state->page)),
        SETUP_NAVY, 17, true, false, false, l.page);
    setup_text(surface, l.page.x+21, l.page.y+38,
        setup_page_subtitle(state->page), SETUP_MUTED, 0, false);

    if (state->page == SETUP_PAGE_WELCOME) {
        char memory[48], amount[12];
        st_u32(amount, sizeof(amount), state->memory_mib);
        st_copy(memory, sizeof(memory), "Memoria detectada ");
        st_append(memory, sizeof(memory), amount);
        st_append(memory, sizeof(memory), " MiB");
        st_draw_panel(surface, (bk_gui_rect_t){l.page.x+24,l.page.y+69,l.page.w-48,192}, SETUP_WHITE);
        bk_gui_surface_fill_rect(surface,
            (bk_gui_rect_t){l.page.x+44,l.page.y+91,86,86}, SETUP_NAVY);
        setup_text_px(surface, l.page.x+58,l.page.y+114,
            "BK",2,SETUP_GOLD,32,true,false,false,
            (bk_gui_rect_t){l.page.x+44,l.page.y+91,86,86});
        setup_text_px(surface, l.page.x+150,l.page.y+98,
            "Bienvenido",10,SETUP_NAVY,26,true,false,false,l.page);
        (void)st_draw_wrapped(surface,
            (bk_gui_rect_t){l.page.x+150,l.page.y+133,l.page.w-217,108},
            l.page.x+150,l.page.y+135,
            "Prepare su equipo, elija los componentes y confirme la instalacion.", SETUP_TEXT, 17);
        setup_text(surface, l.page.x+44,l.page.y+204,
            "Pantalla requerida 640 x 480", SETUP_MUTED, 0, false);
        setup_text(surface, l.page.x+44,l.page.y+220,
            memory, SETUP_MUTED, 0, false);
        setup_text(surface, l.page.x+44,l.page.y+237,
            state->target, SETUP_NAVY, 0, false);
    } else if (state->page == SETUP_PAGE_LICENSE) {
        st_draw_panel(surface, l.terms_box, SETUP_WHITE);
        if (state->terms) setup_draw_terms(surface, l.terms_box, state->terms);
        setup_draw_checkbox(surface, l.terms_check, state->accepted_terms,
                            "Acepto los terminos y la licencia MIT");
    } else if (state->page == SETUP_PAGE_IDENTITY) {
        st_draw_panel(surface,(bk_gui_rect_t){l.page.x+24,l.page.y+67,l.page.w-48,181},SETUP_FACE);
        setup_text(surface,l.page.x+44,l.page.y+88,
                                 "Nombre de usuario:",SETUP_TEXT,0,false);
        setup_text(surface,l.page.x+44,l.page.y+129,
                                 "Nombre del equipo:",SETUP_TEXT,0,false);
        setup_text(surface,l.page.x+44,l.page.y+195,
                                 "Idioma principal:",SETUP_TEXT,0,false);
        setup_draw_list(surface,l.language_list,SETUP_LANGUAGE_COUNT,
                        state->language_index,false);
        setup_text(surface,l.page.x+44,l.page.y+253,
            "El nombre del equipo se usa en la red.",SETUP_MUTED,0,false);
        if (state->error[0]) setup_text(surface,l.page.x+44,
            l.page.y+269,state->error,SETUP_RED,0,false);
    } else if (state->page == SETUP_PAGE_DATETIME) {
        setup_draw_list(surface,l.zone_list,SETUP_ZONE_COUNT,state->zone_index,true);
        if (state->set_rtc) {
            dt = state->clock_value;
            (void)setup_read_clock_fields(state, &dt);
            setup_text(surface,l.clock.x+5,l.page.y+187,"AAAA-MM-DD",SETUP_MUTED,0,false);
            setup_text(surface,l.clock.x+125,l.page.y+187,"HH:MM:SS",SETUP_MUTED,0,false);
        } else {
            if (!bk_time_datetime(&dt)) dt = (bk_datetime_t){{2026,1,1},{0,0,0}};
            setup_adjust_datetime(&dt,g_zones[state->zone_index].minutes);
        }
        setup_draw_clock(surface,l.clock,&dt,state->clock_24h);
        setup_draw_checkbox(surface,l.format_check,state->clock_24h,
                            "Usar reloj de 24 horas");
        if (state->error[0]) setup_text(surface,l.page.x+18,l.page.y+218,
            "Revise fecha y hora.",SETUP_RED,0,false);
    } else if (state->page == SETUP_PAGE_COMPONENTS) {
        char space[48];
        setup_selected_space(state, space);
        if (state->catalog_available)
            st_draw_panel(surface,(bk_gui_rect_t){l.page.x+14,l.page.y+61,l.page.w-28,67},SETUP_FACE);
        st_draw_panel(surface,(bk_gui_rect_t){l.page.x+14,l.page.y+140,l.page.w-28,88},SETUP_FACE);
        setup_text(surface,l.page.x+24,l.page.y+134,"Paquetes",SETUP_NAVY,0,false);
        setup_text(surface,l.page.x+24,l.page.y+236,space,SETUP_NAVY,0,false);
        if (setup_package_selected(state, PACKAGE_ASSETS))
            setup_draw_checkbox(surface,l.sound_check,state->startup_sound,
                                "Reproducir sonido al iniciar BlesKernOS");
    } else if (state->page == SETUP_PAGE_NETWORK) {
        if (state->show_tcpip) {
            setup_draw_summary_line(surface,l.page.x+21,l.page.y+65,"Adaptador:",
                state->network.device[0] ? state->network.device : "Sin adaptador compatible");
            if (state->configure_network && !state->use_dhcp)
                for (int i = 0; i < 5; i++)
                    setup_text(surface,l.page.x+23,l.page.y+128+i*20,g_network_labels[i],SETUP_TEXT,0,false);
        } else {
            if (!state->network.device[0])
                setup_text(surface,l.page.x+21,l.page.y+78,"Sin adaptador compatible",SETUP_MUTED,0,false);
            setup_draw_summary_line(surface,l.page.x+21,l.page.y+103,"Equipo:",state->computer_name);
            setup_text(surface,l.page.x+21,l.page.y+130,"Grupo de trabajo",SETUP_TEXT,0,false);
            if (state->configure_network && state->share_documents) {
                setup_text(surface,l.page.x+21,l.page.y+236,"Nombre del recurso",SETUP_TEXT,0,false);
                setup_text(surface,l.page.x+220,l.page.y+258,SETUP_SHARE_ROOT,SETUP_MUTED,0,false);
            }
        }
        if (state->error[0])
            setup_text(surface,l.page.x+21,l.page.y+112,state->error,SETUP_RED,0,false);
    } else if (state->page == SETUP_PAGE_SUMMARY) {
        st_draw_panel(surface,(bk_gui_rect_t){l.page.x+24,l.page.y+65,l.page.w-48,206},SETUP_WHITE);
        setup_draw_summary_line(surface,l.page.x+46,l.page.y+85,"Destino:",state->target);
        setup_draw_summary_line(surface,l.page.x+46,l.page.y+105,"Equipo:",state->computer_name);
        setup_draw_summary_line(surface,l.page.x+46,l.page.y+125,"Idioma:",g_languages[state->language_index].name);
        setup_draw_summary_line(surface,l.page.x+46,l.page.y+145,"Zona horaria:",g_zones[state->zone_index].label);
        setup_draw_summary_line(surface,l.page.x+46,l.page.y+165,"Grupo de trabajo:",
            !state->configure_network ? "Red desactivada" : state->workgroup);
        setup_draw_summary_line(surface,l.page.x+46,l.page.y+185,"Compartir:",
            !state->configure_network || !state->share_documents ? "Omitir" :
            state->share_write ? "Lectura y escritura" : "Solo lectura");
        char space[48];
        setup_selected_space(state, space);
        setup_draw_summary_line(surface,l.page.x+46,l.page.y+211,"Perfil:",g_profile_names[state->profile]);
        setup_draw_summary_line(surface,l.page.x+46,l.page.y+231,"Wine:",
                                setup_package_selected(state, PACKAGE_WINE)?"Instalar":"Omitir");
        setup_draw_summary_line(surface,l.page.x+46,l.page.y+251,"Espacio:",space);
    } else if (state->page == SETUP_PAGE_INSTALLING) {
        uint32_t total_percent = setup_total_percent(state);
        uint32_t item_percent = setup_file_percent(state);
        uint32_t activity = bk_sys_uptime_ms() / 250U;
        char detail[192];
        char number[16];
        char percent_text[24];

        st_draw_panel(surface,
            (bk_gui_rect_t){l.page.x+16,l.page.y+57,l.page.w-32,214},
            SETUP_WHITE);
        setup_text(surface,l.page.x+45,l.page.y+73,
            "Finalizando la instalacion. No apague el equipo.",SETUP_TEXT,0,false);

        setup_text(surface,l.page.x+45,l.page.y+98,
            "Progreso total",SETUP_NAVY,0,false);
        setup_draw_segmented_bar(surface,
            (bk_gui_rect_t){l.page.x+45,l.page.y+115,l.page.w-90,22},
            total_percent);
        percent_text[0]='\0';
        st_u32(number,sizeof(number),total_percent);
        st_append(percent_text,sizeof(percent_text),number);
        st_append(percent_text,sizeof(percent_text),"%");
        setup_text(surface,l.page.x+l.page.w-82,l.page.y+98,
            percent_text,SETUP_MUTED,0,false);

        detail[0]='\0';
        if (state->finalizing) {
            st_append(detail,sizeof(detail),"Paquetes BKL3 completados. Finalizando el sistema.");
        } else {
            st_append(detail,sizeof(detail),"Paquete ");
            st_u32(number,sizeof(number),state->package_step);
            st_append(detail,sizeof(detail),number);
            st_append(detail,sizeof(detail)," de ");
            st_u32(number,sizeof(number),state->package_total);
            st_append(detail,sizeof(detail),number);
            if (state->current_package[0]) {
                st_append(detail,sizeof(detail),": ");
                st_append(detail,sizeof(detail),state->current_package);
            }
        }
        setup_text(surface,l.page.x+45,l.page.y+142,
            detail,SETUP_MUTED,0,false);

        setup_text(surface,l.page.x+45,l.page.y+167,
            state->finalizing ? "Tareas de finalizacion" : "Archivo actual",
            SETUP_NAVY,0,false);
        setup_draw_segmented_bar(surface,
            (bk_gui_rect_t){l.page.x+45,l.page.y+183,l.page.w-90,22},
            item_percent);

        detail[0]='\0';
        if (state->finalizing) {
            st_append(detail,sizeof(detail),"Tarea ");
            st_u32(number,sizeof(number),state->final_step);
            st_append(detail,sizeof(detail),number);
            st_append(detail,sizeof(detail)," de ");
            st_u32(number,sizeof(number),state->final_total);
            st_append(detail,sizeof(detail),number);
            st_append(detail,sizeof(detail),": ");
            st_append(detail,sizeof(detail),state->final_action);
        } else if (state->file_total) {
            st_append(detail,sizeof(detail),"Archivo ");
            st_u32(number,sizeof(number),state->file_index);
            st_append(detail,sizeof(detail),number);
            st_append(detail,sizeof(detail)," de ");
            st_u32(number,sizeof(number),state->file_total);
            st_append(detail,sizeof(detail),number);
            st_append(detail,sizeof(detail),": ");
            st_append(detail,sizeof(detail),state->current_file[0] ?
                      state->current_file : "leyendo nombre...");
        } else {
            st_append(detail,sizeof(detail),"Leyendo el contenido del paquete...");
        }
        setup_text(surface,l.page.x+45,l.page.y+210,
            detail,SETUP_TEXT,0,false);

        char transfer[96];
        setup_transfer_text(state, transfer);
        setup_text(surface,l.page.x+45,l.page.y+227,transfer,SETUP_MUTED,0,false);
        setup_text(surface,l.page.x+45,l.page.y+246,
            state->finalizing ? state->status :
            setup_progress_phase_text(state->progress_phase),
            SETUP_MUTED,0,false);
        setup_draw_activity(surface,l.page.x+l.page.w-148,l.page.y+246,activity);
    } else if (state->page == SETUP_PAGE_DONE) {
        st_draw_panel(surface,(bk_gui_rect_t){l.page.x+34,l.page.y+73,l.page.w-68,180},SETUP_WHITE);
        bk_gui_surface_fill_rect(surface,(bk_gui_rect_t){l.page.x+56,l.page.y+118,54,54},SETUP_GREEN);
        bk_gui_surface_draw_line(surface,l.page.x+68,l.page.y+145,l.page.x+79,l.page.y+157,SETUP_WHITE);
        bk_gui_surface_draw_line(surface,l.page.x+79,l.page.y+157,l.page.x+99,l.page.y+128,SETUP_WHITE);
        setup_text_px(surface,l.page.x+130,l.page.y+121,
            "BlesKernOS esta listo",22,SETUP_NAVY,22,true,false,false,l.page);
        setup_text(surface,l.page.x+132,l.page.y+165,
            "Componentes y opciones guardados.",SETUP_TEXT,0,false);
        setup_text(surface,l.page.x+132,l.page.y+194,
            "Retire el CD y pulse Reiniciar.",SETUP_TEXT,0,false);
    } else {
        st_draw_panel(surface,(bk_gui_rect_t){l.page.x+34,l.page.y+73,l.page.w-68,180},SETUP_WHITE);
        setup_text_px(surface,l.page.x+55,l.page.y+116,
            "No se pudo completar",20,SETUP_RED,20,true,false,false,l.page);
        (void)st_draw_wrapped(surface,(bk_gui_rect_t){l.page.x+55,l.page.y+160,
            l.page.w-110,95},l.page.x+55,l.page.y+160,state->error,SETUP_TEXT,16);
        setup_text(surface,l.page.x+55,l.page.y+230,
            "Puede reintentar la instalacion.",
            SETUP_MUTED,0,false);
    }

    if (state->cancel_warning)
        setup_text(surface,l.footer.x+18,l.footer.y+20,
            state->error[0] ? state->error : "Pulse Apagar para cancelar.",SETUP_RED,0,false);
}

static bool setup_capture_identity(setup_state_t *state) {
    if (!bk_gui_widget_get_text(state->user_box,state->username,sizeof(state->username)) ||
        !setup_clean_field(state->username)) {
        st_copy(state->error,sizeof(state->error),"Escriba un nombre de usuario valido.");
        return false;
    }
    if (!bk_gui_widget_get_text(state->computer_box,state->computer_name,
                                sizeof(state->computer_name)) ||
        !setup_clean_field(state->computer_name)) goto invalid_hostname;
    uint32_t length = st_length(state->computer_name);
    if (length > 31 || state->computer_name[0] == '-' ||
        state->computer_name[length - 1] == '-') goto invalid_hostname;
    for (const char *p = state->computer_name; *p; p++) {
        char c = *p;
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
              (c >= '0' && c <= '9') || c == '-')) goto invalid_hostname;
    }
    state->error[0]='\0';
    return true;
invalid_hostname:
    st_copy(state->error,sizeof(state->error),"Equipo: 1-31 letras, cifras o guiones.");
    return false;
}

static bool setup_ipv4(const char *text, uint32_t *address) {
    const char *end = text + st_length(text);
    uint32_t result = 0;
    for (int i = 0; i < 4; i++) {
        const char *begin = text;
        uint32_t octet;
        if (!setup_catalog_number(&text, end, &octet) || text - begin > 3 || octet > 255)
            return false;
        if (i < 3 && (text == end || *text++ != '.')) return false;
        result = (result << 8) | octet;
    }
    *address = result;
    return text == end;
}

static bool setup_capture_network(setup_state_t *state) {
    if (!bk_gui_widget_get_text(state->group_box, state->workgroup, sizeof(state->workgroup)) ||
        !setup_clean_field(state->workgroup) ||
        !bk_lan_string_valid(state->workgroup, st_length(state->workgroup), true)) {
        state->show_tcpip = false;
        st_copy(state->error, sizeof(state->error), "Revise el nombre del grupo de trabajo.");
        return false;
    }
    if (state->configure_network && state->share_documents) {
        bk_lan_share_t share = {.root = SETUP_SHARE_ROOT};
        if (!bk_gui_widget_get_text(state->share_name_box, share.name, sizeof(share.name)) ||
            !setup_clean_field(share.name) || !bk_lan_share_valid(&share)) {
            state->show_tcpip = false;
            st_copy(state->error, sizeof(state->error), "Revise el nombre del recurso compartido.");
            return false;
        }
        st_copy(state->share_name, sizeof(state->share_name), share.name);
    }
    if (!state->configure_network || state->use_dhcp) return true;
    state->show_tcpip = true;
    st_copy(state->error, sizeof(state->error), "Revise los datos de TCP/IP.");
    uint32_t address[5];
    for (int i = 0; i < 5; i++) {
        if (!bk_gui_widget_get_text(state->network_boxes[i], state->network_fields[i],
                                    sizeof(state->network_fields[i]))) return false;
        if (!state->network_fields[i][0] && i >= 2)
            st_copy(state->network_fields[i],sizeof(state->network_fields[i]),"0.0.0.0");
        if (!setup_ipv4(state->network_fields[i], &address[i])) return false;
    }
    uint32_t inverse_mask = ~address[1];
    uint8_t first = (uint8_t)(address[0] >> 24);
    return first != 0 && first != 127 && first < 224 && address[1] &&
           (inverse_mask & (inverse_mask + 1U)) == 0;
}

static void setup_begin_install(setup_state_t *state) {
    state->page=SETUP_PAGE_INSTALLING;
    state->package_step=0U;
    state->package_completed=0U;
    state->package_total=0U;
    for (int i = 0; i < PACKAGE_COUNT; i++)
        if (setup_package_selected(state, i)) state->package_total++;
    state->file_index=0U;
    state->file_total=0U;
    state->file_bytes_done=0U;
    state->file_bytes_total=0U;
    state->progress_phase=BKL_SETUP_PHASE_IDLE;
    state->final_step=0U;
    state->final_completed=0U;
    state->final_total=0U;
    state->finalizing=false;
    state->package_input_bytes=0U;
    state->selected_input_bytes=0U;
    state->completed_input_bytes=0U;
    state->current_input_bytes=0U;
    state->transfer_started_ms=bk_sys_uptime_ms();
    state->last_progress_generation=0U;
    state->last_activity_ms=bk_sys_uptime_ms();
    state->current_package[0]='\0';
    state->current_file[0]='\0';
    state->final_action[0]='\0';
    state->worker_done=false;
    state->worker_failed=false;
    setup_set_status(state,"Preparando los paquetes BKL3...");
    setup_widgets(state);
    if (bk_proc_spawn_thread("setup-bkl3",setup_worker,state)<0) {
        state->page=SETUP_PAGE_ERROR;
        st_copy(state->error,sizeof(state->error),"No se pudo crear el hilo de instalacion.");
    } else state->worker_started=true;
    bk_gui_window_invalidate(state->window);
}

static void setup_button(bk_gui_window_t *window UNUSED,uint32_t id) {
    setup_state_t *state=g_setup;
    if (!state) return;
    if (state->page == SETUP_PAGE_COMPONENTS) {
        for (int i = 0; i < PROFILE_COUNT; i++) {
            if (id != bk_gui_widget_id(state->profile_choices[i])) continue;
            setup_select_profile(state, i);
            setup_widgets(state);
            bk_gui_window_invalidate(state->window);
            return;
        }
        for (int i = 1; i < PACKAGE_COUNT; i++) {
            if (id != bk_gui_widget_id(state->package_choices[i])) continue;
            state->packages ^= (uint8_t)(1U << i);
            if (!state->catalog_available)
                state->profile = setup_package_selected(state, PACKAGE_WINE) ? PROFILE_COMPLETE : PROFILE_TYPICAL;
            setup_widgets(state);
            bk_gui_window_invalidate(state->window);
            return;
        }
    }
    if (state->page == SETUP_PAGE_DATETIME && id == bk_gui_widget_id(state->rtc_choice)) {
        state->set_rtc = !state->set_rtc;
        if (state->set_rtc) {
            if (!bk_time_datetime(&state->clock_value))
                state->clock_value = (bk_datetime_t){{2026,1,1},{0,0,0}};
            setup_adjust_datetime(&state->clock_value,g_zones[state->zone_index].minutes);
            setup_show_clock_fields(state, &state->clock_value);
        }
        state->error[0] = '\0';
        setup_widgets(state);
        bk_gui_window_invalidate(state->window);
        return;
    }
    if (state->page == SETUP_PAGE_DATETIME && id == bk_gui_widget_id(state->keyboard_choice)) {
        state->keyboard_es = !state->keyboard_es;
        setup_widgets(state);
        bk_gui_window_invalidate(state->window);
        return;
    }
    if (state->page == SETUP_PAGE_NETWORK) {
        if (id == bk_gui_widget_id(state->tcpip_button))
            state->show_tcpip = !state->show_tcpip;
        else if (id == bk_gui_widget_id(state->share_choice))
            state->share_documents = !state->share_documents;
        else if (id == bk_gui_widget_id(state->write_choice))
            state->share_write = !state->share_write;
        else if (id == bk_gui_widget_id(state->network_on))
            state->configure_network = !state->configure_network;
        else if (id == bk_gui_widget_id(state->network_dhcp))
            state->use_dhcp = !state->use_dhcp;
        else if (id == bk_gui_widget_id(state->lan_visible))
            state->advertise_lan = !state->advertise_lan;
        else if (id == bk_gui_widget_id(state->lan_start))
            state->start_lan = !state->start_lan;
        if (id != state->next_id && id != state->back_id && id != state->cancel_id) {
            state->error[0] = '\0';
            setup_widgets(state);
            bk_gui_window_invalidate(state->window);
            return;
        }
    }
    bool cancel_confirmed = state->cancel_warning;
    state->cancel_warning=false;
    if (id==state->cancel_id) {
        if (cancel_confirmed) {
            if (bk_file_sync()) {
                bk_sys_log("[SETUP:APP] cancelled after checkpoint\n");
                bk_sys_shutdown();
            }
            st_copy(state->error,sizeof(state->error),"No se pudo sincronizar el disco.");
            state->cancel_warning = true;
            setup_widgets(state);
            bk_gui_window_invalidate(state->window);
            return;
        }
        state->error[0] = '\0';
        state->cancel_warning=true;
        setup_widgets(state);
        bk_gui_window_invalidate(state->window);
        return;
    }
    if (id==state->back_id) {
        if (state->page==SETUP_PAGE_ERROR) state->page=SETUP_PAGE_SUMMARY;
        else if (state->page>SETUP_PAGE_WELCOME && state->page<=SETUP_PAGE_SUMMARY)
            state->page=(setup_page_t)(state->page-1);
        setup_widgets(state); bk_gui_window_invalidate(state->window); return;
    }
    if (id!=state->next_id) return;
    if (state->page==SETUP_PAGE_LICENSE && !state->accepted_terms) return;
    if (state->page==SETUP_PAGE_IDENTITY && !setup_capture_identity(state)) {
        bk_gui_window_invalidate(state->window); return;
    }
    if (state->page==SETUP_PAGE_NETWORK && !setup_capture_network(state)) {
        setup_widgets(state);
        bk_gui_window_invalidate(state->window);
        return;
    }
    if (state->page == SETUP_PAGE_DATETIME && state->set_rtc) {
        if (!setup_read_clock_fields(state, &state->clock_value)) {
            st_copy(state->error,sizeof(state->error),"Revise fecha y hora.");
            bk_gui_window_invalidate(state->window);
            return;
        }
        setup_adjust_datetime(&state->clock_value,-g_zones[state->zone_index].minutes);
        if (state->clock_value.date.year < 1970 || state->clock_value.date.year > 2069) {
            st_copy(state->error,sizeof(state->error),"Revise fecha y hora.");
            bk_gui_window_invalidate(state->window);
            return;
        }
    }
    state->error[0] = '\0';
    if (state->page<SETUP_PAGE_SUMMARY) state->page=(setup_page_t)(state->page+1);
    else if (state->page==SETUP_PAGE_SUMMARY) setup_begin_install(state);
    else if (state->page==SETUP_PAGE_DONE) bk_sys_reboot();
    else if (state->page==SETUP_PAGE_ERROR) {
        state->worker_started=false; state->worker_done=false; state->worker_failed=false;
        setup_begin_install(state);
    }
    setup_widgets(state); bk_gui_window_invalidate(state->window);
}

static int setup_list_hit(bk_gui_rect_t rect,int count,int x,int y) {
    if (!st_rect_contains(rect,x,y)) return -1;
    int row=(y-rect.y-3)/22;
    return row>=0 && row<count?row:-1;
}

static bool setup_event(bk_gui_window_t *window UNUSED,
                        const bk_gui_event_t *event,void *context) {
    setup_state_t *state=(setup_state_t *)context;
    setup_layout_t l;
    int hit;
    if (!state||!event) return false;
    setup_layout(state,&l);
    if (event->type==BK_GUI_EVENT_MOUSE_UP) {
        if (state->page==SETUP_PAGE_LICENSE &&
            st_rect_contains((bk_gui_rect_t){l.terms_check.x,l.terms_check.y,
                                             l.page.w-55,22},event->x,event->y)) {
            state->accepted_terms=!state->accepted_terms; setup_widgets(state);
            bk_gui_window_invalidate(state->window); return true;
        }
        if (state->page==SETUP_PAGE_IDENTITY &&
            (hit=setup_list_hit(l.language_list,SETUP_LANGUAGE_COUNT,event->x,event->y))>=0) {
            state->language_index=hit; bk_gui_window_invalidate(state->window); return true;
        }
        if (state->page==SETUP_PAGE_DATETIME) {
            int dx = event->x - (l.clock.x + l.clock.w / 2);
            int dy = event->y - (l.clock.y + 49);
            if (state->set_rtc && dx >= -42 && dx <= 42 && dy >= -42 && dy <= 42 &&
                dx * dx + dy * dy <= 42 * 42 && (dx != 0 || dy != 0)) {
                bk_datetime_t value;
                if (!setup_read_clock_fields(state, &value)) return true;
                unsigned minute = 0;
                int best = -10000;
                for (unsigned i = 0; i < 60; i++) {
                    int score = dx * setup_clock_axis(i) - dy * setup_clock_axis(i + 15);
                    if (score > best) { best = score; minute = i; }
                }
                value.time.minute = (uint8_t)minute;
                setup_show_clock_fields(state, &value);
                bk_gui_window_invalidate(state->window);
                return true;
            }
            hit=setup_list_hit(l.zone_list,SETUP_ZONE_COUNT,event->x,event->y);
            if (hit>=0) {state->zone_index=hit;bk_gui_window_invalidate(state->window);return true;}
            if (st_rect_contains((bk_gui_rect_t){l.format_check.x,l.format_check.y,210,22},
                                 event->x,event->y)) {
                state->clock_24h=!state->clock_24h;bk_gui_window_invalidate(state->window);return true;
            }
        }
        if (state->page==SETUP_PAGE_COMPONENTS) {
            if (setup_package_selected(state, PACKAGE_ASSETS) &&
                st_rect_contains((bk_gui_rect_t){l.sound_check.x,l.sound_check.y,l.page.w-70,24},
                                 event->x,event->y)) {
                state->startup_sound=!state->startup_sound;bk_gui_window_invalidate(state->window);return true;
            }
        }
    }
    return false;
}

void bleskernos_program_main(bk_gui_desktop_t *desktop) {
    setup_state_t *state;
    if (bk_sys_api_version()<SETUP_MIN_API) return;
    if (!desktop) desktop=bk_gui_desktop();
    if (!desktop) return;
    state=(setup_state_t *)bk_sys_alloc(sizeof(*state));
    if (!state) return;
    st_zero(state,sizeof(*state));
    state->desktop=desktop;
    state->available_packages=15U;
    setup_load_catalog(state);
    setup_select_profile(state, state->catalog_available ? PROFILE_TYPICAL : PROFILE_COMPLETE);
    state->startup_sound=true;
    state->clock_24h=true;
    state->rtc_available=bk_time_can_set_datetime();
    (void)bk_net_get_info(&state->network);
    state->configure_network=state->network.device[0] && state->network.stack_ready;
    state->use_dhcp=true;
    state->advertise_lan=true;
    state->start_lan=true;
    state->language_index=0;
    state->zone_index=3;
    state->page=SETUP_PAGE_WELCOME;
    state->last_clock_ms=bk_sys_uptime_ms();
    st_copy(state->status,sizeof(state->status),"Esperando opciones...");
    setup_load_terms(state);
    st_copy(state->target, sizeof(state->target), "Volumen de arranque");
    void *target = NULL;
    uint32_t target_size = 0;
    if (bk_file_read_all(SETUP_TARGET, &target, &target_size) && target) {
        if (target_size && target_size < sizeof(state->target)) {
            for (uint32_t i = 0; i < target_size; i++) state->target[i] = ((char *)target)[i];
            state->target[target_size] = '\0';
        }
        bk_sys_free(target);
    }

    bk_perf_snapshot_t display = {0};
    (void)bk_perf_snapshot(&display, false);
    state->memory_mib = (display.memory_total_bytes + 524288U) / 1048576U;
    int width = display.gfx_width >= 760U ? 680 : 620;
    int height = display.gfx_height >= 600U ? 544 : 454;
    int x = display.gfx_width > (uint32_t)width ? (display.gfx_width - width) / 2U : 8;
    int y = display.gfx_height > (uint32_t)height ? (display.gfx_height - height) / 4U : 4;
    state->window=bk_gui_create_window(desktop,x,y,width,height,"Instalacion de BlesKernOS");
    if (!state->window) {
        if (state->terms) bk_sys_free(state->terms);
        bk_sys_free(state); return;
    }
    g_setup=state;
    setup_find_fonts();
    state->back_button=bk_gui_create_button(desktop,state->window,
        (bk_gui_rect_t){0,0,96,27},"< Atras",setup_button);
    state->next_button=bk_gui_create_button(desktop,state->window,
        (bk_gui_rect_t){0,0,104,27},"Siguiente >",setup_button);
    state->cancel_button=bk_gui_create_button(desktop,state->window,
        (bk_gui_rect_t){0,0,96,27},"Cancelar",setup_button);
    (void)bk_gui_widget_set_icon(state->back_button,"ArrowLeft");
    (void)bk_gui_widget_set_icon(state->next_button,"ArrowRight");
    (void)bk_gui_widget_set_icon(state->cancel_button,"Close");
    state->user_box=bk_gui_create_textbox(desktop,state->window,
        (bk_gui_rect_t){0,0,260,24},"Usuario",63,setup_button);
    state->computer_box=bk_gui_create_textbox(desktop,state->window,
        (bk_gui_rect_t){0,0,240,24},"BLES-PC",31,setup_button);
    state->date_box=bk_gui_create_textbox(desktop,state->window,
        (bk_gui_rect_t){0,0,117,22},"",10,setup_button);
    state->time_box=bk_gui_create_textbox(desktop,state->window,
        (bk_gui_rect_t){0,0,76,22},"",8,setup_button);
    state->rtc_choice=bk_gui_create_choice(desktop,state->window,
        (bk_gui_rect_t){0,0,197,24},"Ajustar reloj del equipo",false,setup_button);
    state->keyboard_choice=bk_gui_create_choice(desktop,state->window,
        (bk_gui_rect_t){0,0,212,24},"Teclado espanol (ES)",false,setup_button);
    state->group_box=bk_gui_create_textbox(desktop,state->window,
        (bk_gui_rect_t){0,0,170,24},"WORKGROUP",31,setup_button);
    state->share_name_box=bk_gui_create_textbox(desktop,state->window,
        (bk_gui_rect_t){0,0,170,21},"COMPARTIR",31,setup_button);
    state->share_choice=bk_gui_create_choice(desktop,state->window,
        (bk_gui_rect_t){0,0,280,21},"Compartir con invitados",false,setup_button);
    state->write_choice=bk_gui_create_choice(desktop,state->window,
        (bk_gui_rect_t){0,0,282,21},"Permitir escritura",false,setup_button);
    state->tcpip_button=bk_gui_create_button(desktop,state->window,
        (bk_gui_rect_t){0,0,116,24},"TCP/IP...",setup_button);
    state->network_on=bk_gui_create_choice(desktop,state->window,
        (bk_gui_rect_t){0,0,241,23},"Configurar red al arrancar",false,setup_button);
    state->network_dhcp=bk_gui_create_choice(desktop,state->window,
        (bk_gui_rect_t){0,0,241,23},"Obtener direccion por DHCP",false,setup_button);
    state->lan_visible=bk_gui_create_choice(desktop,state->window,
        (bk_gui_rect_t){0,0,232,23},"Anunciar equipo en la red local",false,setup_button);
    state->lan_start=bk_gui_create_choice(desktop,state->window,
        (bk_gui_rect_t){0,0,243,23},"Iniciar descubrimiento al arrancar",false,setup_button);
    for (int i = 0; i < 5; i++)
        state->network_boxes[i]=bk_gui_create_textbox(desktop,state->window,
            (bk_gui_rect_t){0,0,125,21},i == 1 ? "255.255.255.0" : "",15,setup_button);
    for (int i = 0; i < PROFILE_COUNT; i++)
        state->profile_choices[i] = bk_gui_create_choice(desktop,state->window,
            (bk_gui_rect_t){0,0,180,24},g_profile_names[i],true,setup_button);
    for (int i = 0; i < PACKAGE_COUNT; i++)
        state->package_choices[i] = bk_gui_create_choice(desktop,state->window,
            (bk_gui_rect_t){0,0,260,24},g_package_labels[i],false,setup_button);
    state->back_id=bk_gui_widget_id(state->back_button);
    state->next_id=bk_gui_widget_id(state->next_button);
    state->cancel_id=bk_gui_widget_id(state->cancel_button);
    bk_gui_set_window_content(state->window,setup_paint,state);
    bk_gui_set_window_event_handler(state->window,setup_event,state);
    bk_gui_set_window_min_size(state->window,620,454);
    bk_gui_window_set_owner(state->window,bk_sys_getpid());
    bk_proc_bind_window(state->window);
    setup_widgets(state);

    while (bk_gui_window_is_open(state->window)) {
        uint32_t now=bk_sys_uptime_ms();
        if (state->page==SETUP_PAGE_INSTALLING) {
            if (now-state->last_activity_ms>=300U) {
                setup_refresh_bkl_progress(state);
                state->last_activity_ms=now;
                bk_gui_window_invalidate(state->window);
            }
        }
        if (state->page==SETUP_PAGE_INSTALLING && state->worker_done) {
            state->page=state->worker_failed?SETUP_PAGE_ERROR:SETUP_PAGE_DONE;
            setup_widgets(state); bk_gui_window_invalidate(state->window);
        }
        if (state->page==SETUP_PAGE_DATETIME && now-state->last_clock_ms>=1000U) {
            state->last_clock_ms=now; bk_gui_window_invalidate(state->window);
        }
        bk_sys_sleep_ms(20);
    }

    while (state->worker_started&&!state->worker_done) bk_sys_sleep_ms(20);
    if (g_setup==state) g_setup=NULL;
    bk_gui_destroy_window(desktop,state->window);
    if (state->terms) bk_sys_free(state->terms);
    bk_sys_free(state);
}
