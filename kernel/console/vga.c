#include "../include/admin.h"
#include "../include/types.h"
#include "../include/vga.h"
#include "../include/pic.h"
#include "../include/task.h"
#include "../include/language.h"
#include "../include/vfs.h"
#include "../include/klock.h"
#include "../include/recovery_console.h"
#include "../include/paging.h"

#define VGA_ADDRESS  0x000B8000
#define VGA_WIDTH    80
#define VGA_HEIGHT   25

/* Wine may reserve the low DOS/video range in its private CR3. Console
 * diagnostics still reach COM1; never store through its overridden alias. */
static bool vga_text_mapping_owned(void) {
 return !paging_is_enabled() || (paging_page_present(VGA_ADDRESS) && !paging_page_user(VGA_ADDRESS));
}
static volatile uint16_t *vga_buf = (volatile uint16_t *)VGA_ADDRESS;
static int cur_x = 0;
static int cur_y = 0;
static uint8_t cur_color = 0;
static vga_output_char_t output_sink = NULL;
static vga_output_clear_t clear_sink = NULL;
static void *output_context = NULL;
static uint32_t output_route = 0;

/* A sink can call process-private LBS code. Never invoke it with a child's
 * CR3: the same virtual address can name another library (or its data).
 * The waiting Terminal task drains this bounded mailbox in its own context. */
#define VGA_CONSOLE_OUTPUT_CAPACITY (64U * 1024U)
static char console_output[VGA_CONSOLE_OUTPUT_CAPACITY];
static uint32_t console_output_head, console_output_tail, console_output_dropped;
static bool console_output_clear_pending;
static kspinlock_t console_output_lock = KSPINLOCK_INITIALIZER;

static void vga_console_output_defer(char c) {
    uint32_t flags=kspin_lock_irqsave(&console_output_lock);
    uint32_t next=(console_output_head+1U)%VGA_CONSOLE_OUTPUT_CAPACITY;
    if(next!=console_output_tail) {
        console_output[console_output_head]=c;
        console_output_head=next;
    } else console_output_dropped++;
    kspin_unlock_irqrestore(&console_output_lock,flags);
}

void vga_console_output_drain(void) {
    if(!output_sink || !output_route || task_current_process_id()!=output_route)return;
    /* Do not hold a spinlock while entering the frontend or its GUI APIs. */
    for(;;) {
        char batch[256];uint32_t count=0,dropped;
        uint32_t flags=kspin_lock_irqsave(&console_output_lock);
        bool clear=console_output_clear_pending;
        console_output_clear_pending=false;
        while(count<sizeof(batch) && console_output_tail!=console_output_head) {
            batch[count++]=console_output[console_output_tail];
            console_output_tail=(console_output_tail+1U)%VGA_CONSOLE_OUTPUT_CAPACITY;
        }
        dropped=console_output_dropped;console_output_dropped=0;
        kspin_unlock_irqrestore(&console_output_lock,flags);
        if(clear && clear_sink)clear_sink(output_context);
        for(uint32_t i=0;i<count;i++)output_sink(batch[i],output_context);
        if(dropped) {
            const char *warning="\n[Terminal: salida visual desbordada; salida completa en COM1]\n";
            while(*warning)output_sink(*warning++,output_context);
        }
        if(count<sizeof(batch))break;
    }
}

/* stdin de la terminal grafica. Es deliberadamente global porque actualmente
 * el escritorio admite una sola Terminal y el output sink tambien es unico.
 * El route evita que otro proceso pueda consumir las teclas de esa Terminal. */
#define VGA_CONSOLE_INPUT_CAPACITY 512U
static char console_input[VGA_CONSOLE_INPUT_CAPACITY];
static uint32_t console_input_head;
static uint32_t console_input_tail;
static kspinlock_t console_input_lock = KSPINLOCK_INITIALIZER;
static kspinlock_t console_text_lock = KSPINLOCK_INITIALIZER;

/*
 * Espejo en RAM de todo byte que el kernel intenta enviar por COM1.
 * Se llena incluso cuando el UART no existe o esta deshabilitado en BIOS,
 * permitiendo recuperar el diagnostico desde la terminal grafica.
 *
 * Es lineal, no circular: se conserva siempre el comienzo del arranque, que
 * contiene enumeracion PCI, carga ELF de .DVR y seleccion del backend grafico.
 */
#define VGA_COM1_LOG_CAPACITY (32U * 1024U)
static char com1_log[VGA_COM1_LOG_CAPACITY];
static volatile uint32_t com1_log_length;
static volatile uint32_t com1_log_dropped;
static volatile uint32_t com1_timeout_count;
static volatile uint32_t com1_tx_bytes;

/* Separate from the boot log: retain the most recent diagnostic output in
 * RAM, and touch the disk only when the operator explicitly exports it. */
#define VGA_TRACE_CAPACITY (64U * 1024U)
static char trace_log[VGA_TRACE_CAPACITY];
static uint32_t trace_head, trace_size, trace_overwritten;
static volatile bool trace_active;
static bool trace_exporting, trace_quiet_serial;
static kspinlock_t trace_lock = KSPINLOCK_INITIALIZER;

static bool trace_capture(char c) {
    bool quiet = false;
    if (!trace_active) return false;
    uint32_t flags = kspin_lock_irqsave(&trace_lock);
    if (trace_active) {
        trace_log[trace_head] = c;
        trace_head = (trace_head + 1U) % VGA_TRACE_CAPACITY;
        if (trace_size < VGA_TRACE_CAPACITY) ++trace_size;
        else if (trace_overwritten != 0xFFFFFFFFU) ++trace_overwritten;
        quiet = trace_quiet_serial;
    }
    kspin_unlock_irqrestore(&trace_lock, flags);
    return quiet;
}

bool vga_trace_start(bool quiet_serial) {
    uint32_t flags = kspin_lock_irqsave(&trace_lock);
    bool ok = !trace_exporting;
    if (ok) {
        trace_head = trace_size = trace_overwritten = 0U;
        trace_quiet_serial = quiet_serial;
        trace_active = true;
    }
    kspin_unlock_irqrestore(&trace_lock, flags);
    return ok;
}

void vga_trace_status(uint32_t *size, uint32_t *overwritten, bool *active) {
    uint32_t flags = kspin_lock_irqsave(&trace_lock);
    if (size) *size = trace_size;
    if (overwritten) *overwritten = trace_overwritten;
    if (active) *active = trace_active;
    kspin_unlock_irqrestore(&trace_lock, flags);
}

bool vga_trace_save(const char *path, uint32_t *size, uint32_t *overwritten) {
    uint32_t flags, count, lost, first, offset = 0U;
    int fd;
    bool ok = true;
    if (!path || !path[0]) return false;
    flags = kspin_lock_irqsave(&trace_lock);
    if (trace_exporting) { kspin_unlock_irqrestore(&trace_lock, flags); return false; }
    trace_exporting = true;
    trace_active = false;
    count = trace_size;
    lost = trace_overwritten;
    first = (trace_head + VGA_TRACE_CAPACITY - count) % VGA_TRACE_CAPACITY;
    kspin_unlock_irqrestore(&trace_lock, flags);
    fd = vfs_open(path, VFS_O_WRONLY | VFS_O_CREATE | VFS_O_EXCL);
    if (fd < 0) ok = false;
    while (ok && offset < count) {
        uint32_t index = (first + offset) % VGA_TRACE_CAPACITY;
        uint32_t chunk = VGA_TRACE_CAPACITY - index;
        if (chunk > count - offset) chunk = count - offset;
        int written = vfs_write(fd, trace_log + index, chunk);
        if (written <= 0 || (uint32_t)written > chunk) ok = false;
        else offset += (uint32_t)written;
    }
    if (fd >= 0 && !vfs_close(fd)) ok = false;
    flags = kspin_lock_irqsave(&trace_lock);
    trace_exporting = false;
    kspin_unlock_irqrestore(&trace_lock, flags);
    if (size) *size = count;
    if (overwritten) *overwritten = lost;
    return ok;
}

static void com1_log_capture(char c) {
    uint32_t position = com1_log_length;
    if (position < VGA_COM1_LOG_CAPACITY) {
        com1_log[position] = c;
        com1_log_length = position + 1U;
    } else {
        com1_log_dropped++;
    }
}

static inline uint8_t make_color(vga_color_t fg, vga_color_t bg) {
    return (uint8_t)((bg << 4) | fg);
}

static inline uint16_t make_entry(char c, uint8_t color) {
    return (uint16_t)((uint16_t)color << 8 | (uint8_t)c);
}

static void update_hw_cursor(void) {
    uint16_t pos = (uint16_t)(cur_y * VGA_WIDTH + cur_x);
    outb(0x3D4, 14);
    outb(0x3D5, (uint8_t)(pos >> 8));
    outb(0x3D4, 15);
    outb(0x3D5, (uint8_t)(pos & 0xFF));
}

static void serial_putchar(char c) {
    static bool initialized = false;
    static bool unavailable = false;
    uint32_t spin;

    /* Capturar antes de tocar el UART: el log funciona aun sin puerto serie. */
    com1_log_capture(c);
    if (trace_capture(c)) return;
    if (unavailable) return;
    if (!initialized) {
        outb(0x3F8 + 1, 0x00);
        outb(0x3F8 + 3, 0x80);
        outb(0x3F8 + 0, 0x03);
        outb(0x3F8 + 1, 0x00);
        outb(0x3F8 + 3, 0x03);
        outb(0x3F8 + 2, 0xC7);
        outb(0x3F8 + 4, 0x0B);
        initialized = true;
    }

    /*
     * COM1 es solamente un canal de diagnostico. Nunca debe poder detener el
     * kernel si el UART no existe, queda deshabilitado por BIOS o deja de
     * responder. En hardware real la espera anterior era infinita.
     */
    for (spin = 0; spin < 10000U; spin++) {
        if ((inb(0x3F8 + 5) & 0x20) != 0) break;
    }
    if (spin == 10000U) {
        ++com1_timeout_count;
        unavailable = true;
        return;
    }
    outb(0x3F8, (uint8_t)c);
    ++com1_tx_bytes;
}

uint32_t vga_com1_tx_bytes(void) {
    return com1_tx_bytes;
}

uint32_t vga_com1_timeout_count(void) {
    return com1_timeout_count;
}

uint32_t vga_com1_log_size(void) {
    return com1_log_length;
}

uint32_t vga_com1_log_dropped(void) {
    return com1_log_dropped;
}

char vga_com1_log_char_at(uint32_t index) {
    if (index >= com1_log_length || index >= VGA_COM1_LOG_CAPACITY) return '\0';
    return com1_log[index];
}

bool vga_com1_log_save(const char *path) {
    uint32_t snapshot_size;
    if (!path || !path[0]) return false;
    /* El buffer nunca se reubica. Tomar el largo una sola vez produce una
       instantanea coherente aunque aparezca otro mensaje durante la escritura. */
    snapshot_size = com1_log_length;
    return vfs_write_all(path, com1_log, snapshot_size);
}

static void scroll(void) {
    for (int y = 0; y < VGA_HEIGHT - 1; y++) {
        for (int x = 0; x < VGA_WIDTH; x++) {
            vga_buf[y * VGA_WIDTH + x] = vga_buf[(y + 1) * VGA_WIDTH + x];
        }
    }
    for (int x = 0; x < VGA_WIDTH; x++) {
        vga_buf[(VGA_HEIGHT - 1) * VGA_WIDTH + x] = make_entry(' ', cur_color);
    }
    cur_y = VGA_HEIGHT - 1;
}

void vga_init(void) {
    cur_color = make_color(VGA_LIGHT_GREY, VGA_BLACK);
    vga_clear();
}

void vga_clear(void) {
    if (recovery_console_graphics_active()) {
        recovery_console_clear();
        cur_x = 0;
        cur_y = 0;
        return;
    }
    if (clear_sink && output_route != 0U &&
        task_current_console_route() == output_route) {
        if(task_current_process_id()!=output_route) {
            uint32_t flags=kspin_lock_irqsave(&console_output_lock);
            console_output_tail=console_output_head;
            console_output_clear_pending=true;
            console_output_dropped=0;
            kspin_unlock_irqrestore(&console_output_lock,flags);
            return;
        }
        vga_console_output_drain();
        clear_sink(output_context);
        return;
    }
    if(!vga_text_mapping_owned())return;
    for (int i = 0; i < VGA_WIDTH * VGA_HEIGHT; i++) {
        vga_buf[i] = make_entry(' ', cur_color);
    }
    cur_x = 0;
    cur_y = 0;
    update_hw_cursor();
}

void vga_set_color(vga_color_t fg, vga_color_t bg) {
    cur_color = make_color(fg, bg);
}

void vga_set_cursor(int x, int y) {
    if (recovery_console_graphics_active()) {
        recovery_console_set_cursor(x, y);
        return;
    }
    cur_x = x;
    cur_y = y;
    update_hw_cursor();
}

void vga_get_cursor(int *x, int *y) {
    if (recovery_console_graphics_active()) {
        recovery_console_get_cursor(x, y);
        return;
    }
    if (x) *x = cur_x;
    if (y) *y = cur_y;
}

void vga_putchar(char c) {
    admin_capture_char(c);
    /* Recovery debe preceder al sink de Vision: incluso si su ventana o
     * compositor falló, el diagnóstico sigue visible sobre el framebuffer. */
    if (recovery_console_graphics_active()) {
        serial_putchar(c);
        recovery_console_putchar(c, cur_color & 0x0FU);
        return;
    }
    if (output_sink && output_route != 0U &&
        task_current_console_route() == output_route) {
        /* La salida de una terminal gráfica también es diagnóstico útil.
         * Mantener el sink visual, pero espejar el mismo byte por COM1 para
         * que -serial stdio vea errores de gcc/make sin depender del scroll. */
        serial_putchar(c);
        if(task_current_process_id()!=output_route) {
            vga_console_output_defer(c);
            return;
        }
        vga_console_output_drain();
        output_sink(c, output_context);
        return;
    }
    uint32_t text_flags=kspin_lock_irqsave(&console_text_lock);
    serial_putchar(c);
    if(!vga_text_mapping_owned()){kspin_unlock_irqrestore(&console_text_lock,text_flags);return;}
    if(cur_x<0 || cur_x>=VGA_WIDTH)cur_x=0;
    if(cur_y<0 || cur_y>=VGA_HEIGHT)cur_y=VGA_HEIGHT-1;
    if (c == '\n') {
        cur_x = 0;
        cur_y++;
    } else if (c == '\r') {
        cur_x = 0;
    } else if (c == '\t') {
        cur_x = (cur_x + 4) & ~3;
    } else if (c == '\b') {
        if (cur_x > 0) {
            cur_x--;
            vga_buf[cur_y * VGA_WIDTH + cur_x] = make_entry(' ', cur_color);
        }
    } else {
        vga_buf[cur_y * VGA_WIDTH + cur_x] = make_entry(c, cur_color);
        cur_x++;
        if (cur_x >= VGA_WIDTH) {
            cur_x = 0;
            cur_y++;
        }
    }

    if (cur_y >= VGA_HEIGHT) {
        scroll();
    }

    update_hw_cursor();
    kspin_unlock_irqrestore(&console_text_lock,text_flags);
}

void vga_console_input_reset(void) {
    uint32_t flags = kspin_lock_irqsave(&console_input_lock);
    console_input_head = 0U;
    console_input_tail = 0U;
    kspin_unlock_irqrestore(&console_input_lock, flags);
}

bool vga_console_input_push(char character) {
    uint32_t flags;
    uint32_t next;
    bool stored = false;

    if (!output_sink || output_route == 0U) return false;
    flags = kspin_lock_irqsave(&console_input_lock);
    next = (console_input_head + 1U) % VGA_CONSOLE_INPUT_CAPACITY;
    if (next != console_input_tail) {
        console_input[console_input_head] = character;
        console_input_head = next;
        stored = true;
    }
    kspin_unlock_irqrestore(&console_input_lock, flags);
    return stored;
}

int32_t vga_console_input_read(char *buffer, uint32_t length) {
    uint32_t route = task_current_console_route();
    uint32_t copied;

    if ((!buffer && length) || !route || route != output_route || !output_sink)
        return -1;
    if (!length) return 0;

    for (;;) {
        uint32_t flags = kspin_lock_irqsave(&console_input_lock);
        copied = 0U;
        while (copied < length && console_input_tail != console_input_head) {
            buffer[copied++] = console_input[console_input_tail];
            console_input_tail = (console_input_tail + 1U) %
                                 VGA_CONSOLE_INPUT_CAPACITY;
        }
        kspin_unlock_irqrestore(&console_input_lock, flags);
        if (copied) return (int32_t)copied;

        /* El hijo puede estar esperando scanf()/getchar(). Ceder permite que
         * el desktop procese GUI_EVENT_KEY y alimente esta misma cola. */
        if (task_current_console_route() != route || output_route != route ||
            !output_sink) return -1;
        task_yield();
    }
}

void vga_set_output_sink(vga_output_char_t output,
                         vga_output_clear_t clear,
                         void *context) {
    uint32_t flags=kspin_lock_irqsave(&console_output_lock);
    console_output_head=console_output_tail=console_output_dropped=0;
    console_output_clear_pending=false;
    output_sink = output;
    clear_sink = clear;
    output_context = context;
    vga_console_input_reset();
    if (output) {
        output_route = task_current_process_id();
        task_set_current_console_route(output_route);
    } else {
        output_route = 0;
        task_set_current_console_route(0);
    }
    kspin_unlock_irqrestore(&console_output_lock,flags);
}

void vga_puts(const char *s) {
    s = language_translate(s);
    while (s && *s) {
        vga_putchar(*s++);
    }
}

void vga_puthex(uint32_t n) {
    const char *hex = "0123456789ABCDEF";
    vga_puts("0x");
    for (int i = 7; i >= 0; i--) {
        vga_putchar(hex[(n >> (i * 4)) & 0xF]);
    }
}

void vga_putdec(uint32_t n) {
    char buf[11];
    int i = 10;
    buf[10] = '\0';
    if (n == 0) {
        vga_putchar('0');
        return;
    }
    while (n > 0) {
        buf[--i] = '0' + (n % 10);
        n /= 10;
    }
    vga_puts(&buf[i]);
}

void vga_putint(int32_t n) {
    if (n < 0) {
        vga_putchar('-');
        vga_putdec((uint32_t)(-n));
    } else {
        vga_putdec((uint32_t)n);
    }
}

static void vga_repeat(char character, uint32_t count) {
    while (count--) vga_putchar(character);
}

static uint32_t vga_format_u32(uint32_t value, uint32_t base,
                               bool uppercase, char *buffer) {
    const char *digits = uppercase ? "0123456789ABCDEF"
                                   : "0123456789abcdef";
    char reverse[32];
    uint32_t length = 0U;

    if (base < 2U || base > 16U || !buffer) return 0U;
    do {
        reverse[length++] = digits[value % base];
        value /= base;
    } while (value && length < sizeof(reverse));

    for (uint32_t i = 0U; i < length; i++)
        buffer[i] = reverse[length - i - 1U];
    return length;
}

static void vga_put_number(uint32_t value, bool negative, uint32_t base,
                           bool uppercase, uint32_t width, char padding,
                           bool left_align, bool prefix) {
    char digits[32];
    uint32_t length = vga_format_u32(value, base, uppercase, digits);
    uint32_t decoration = (negative ? 1U : 0U) + (prefix ? 2U : 0U);
    uint32_t spaces = width > length + decoration
        ? width - length - decoration : 0U;

    if (!left_align && padding != '0') vga_repeat(' ', spaces);
    if (negative) vga_putchar('-');
    if (prefix) {
        vga_putchar('0');
        vga_putchar(uppercase ? 'X' : 'x');
    }
    if (!left_align && padding == '0') vga_repeat('0', spaces);
    for (uint32_t i = 0U; i < length; i++) vga_putchar(digits[i]);
    if (left_align) vga_repeat(' ', spaces);
}

void kprintf(const char *fmt, ...) {
    uint32_t *args;
    uint32_t arg_idx = 0U;

    fmt = language_translate(fmt);
    if (!fmt) return;
    args = (uint32_t *)(&fmt) + 1;

    for (uint32_t i = 0U; fmt[i]; i++) {
        uint32_t spec_start;
        uint32_t cursor;
        uint32_t width = 0U;
        bool has_width = false;
        bool zero_pad = false;
        bool left_align = false;
        bool alternate = false;
        char spec;

        if (fmt[i] != '%') {
            vga_putchar(fmt[i]);
            continue;
        }

        spec_start = i;
        cursor = i + 1U;
        if (fmt[cursor] == '%') {
            vga_putchar('%');
            i = cursor;
            continue;
        }

        for (;;) {
            if (fmt[cursor] == '0') zero_pad = true;
            else if (fmt[cursor] == '-') left_align = true;
            else if (fmt[cursor] == '#') alternate = true;
            else break;
            cursor++;
        }
        while (fmt[cursor] >= '0' && fmt[cursor] <= '9') {
            has_width = true;
            if (width < 100000U)
                width = width * 10U + (uint32_t)(fmt[cursor] - '0');
            cursor++;
        }
        /* BlesKernOS remains 32-bit. Accept common length modifiers so they
         * cannot desynchronise the variadic argument list, but consume one
         * 32-bit slot just like the historical formatter. */
        while (fmt[cursor] == 'l' || fmt[cursor] == 'h' ||
               fmt[cursor] == 'z') cursor++;

        spec = fmt[cursor];
        if (!spec) {
            vga_putchar('%');
            break;
        }
        i = cursor;

        switch (spec) {
            case 's': {
                const char *text = (const char *)(uintptr_t)args[arg_idx++];
                uint32_t length = 0U;
                if (!text) text = "(null)";
                while (text[length]) length++;
                if (!left_align && width > length)
                    vga_repeat(' ', width - length);
                while (*text) vga_putchar(*text++);
                if (left_align && width > length)
                    vga_repeat(' ', width - length);
                break;
            }
            case 'd':
            case 'i': {
                int32_t signed_value = (int32_t)args[arg_idx++];
                bool negative = signed_value < 0;
                uint32_t magnitude = negative
                    ? 0U - (uint32_t)signed_value
                    : (uint32_t)signed_value;
                vga_put_number(magnitude, negative, 10U, false, width,
                               zero_pad ? '0' : ' ', left_align, false);
                break;
            }
            case 'u':
                vga_put_number(args[arg_idx++], false, 10U, false, width,
                               zero_pad ? '0' : ' ', left_align, false);
                break;
            case 'x':
            case 'X': {
                bool uppercase = spec == 'X';
                /* Preserve the old kernel convention where bare %x includes
                 * 0x. Explicit-width forms follow normal printf behaviour,
                 * which makes strings such as 0x%04X produce 0x0378. */
                bool prefix = alternate || !has_width;
                vga_put_number(args[arg_idx++], false, 16U, uppercase, width,
                               zero_pad ? '0' : ' ', left_align, prefix);
                break;
            }
            case 'p':
                if (!has_width) width = 10U;
                vga_put_number(args[arg_idx++], false, 16U, false, width,
                               zero_pad ? '0' : ' ', left_align, true);
                break;
            case 'c': {
                char character = (char)args[arg_idx++];
                if (!left_align && width > 1U) vga_repeat(' ', width - 1U);
                vga_putchar(character);
                if (left_align && width > 1U) vga_repeat(' ', width - 1U);
                break;
            }
            default:
                /* Keep malformed/unsupported conversions visible. Most
                 * importantly, never reinterpret an earlier integer as the
                 * pointer of a following %s, which caused the 0x378 #PF. */
                for (uint32_t j = spec_start; j <= cursor; j++)
                    vga_putchar(fmt[j]);
                break;
        }
    }
}
