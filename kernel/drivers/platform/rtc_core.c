#include "../../include/rtc.h"
#include "../../include/klock.h"
#include "../../include/pic.h"

static const rtc_driver_ops_t *g_rtc_driver;
static bool (*g_rtc_setter)(const rtc_datetime_t *);
static kspinlock_t g_cmos_lock = KSPINLOCK_INITIALIZER;

bool rtc_register_driver(const rtc_driver_ops_t *ops) {
    if (!ops || !ops->get_time || !ops->get_date || !ops->get_datetime)
        return false;
    g_rtc_driver = ops;
    g_rtc_setter = NULL;
    return true;
}

void rtc_register_setter(bool (*setter)(const rtc_datetime_t *datetime)) {
    g_rtc_setter = setter;
}

bool rtc_get_time(rtc_time_t *time) {
    uint32_t flags = kspin_lock_irqsave(&g_cmos_lock);
    bool ok = g_rtc_driver && g_rtc_driver->get_time(time);
    kspin_unlock_irqrestore(&g_cmos_lock, flags);
    return ok;
}
bool rtc_get_date(rtc_date_t *date) {
    uint32_t flags = kspin_lock_irqsave(&g_cmos_lock);
    bool ok = g_rtc_driver && g_rtc_driver->get_date(date);
    kspin_unlock_irqrestore(&g_cmos_lock, flags);
    return ok;
}
bool rtc_get_datetime(rtc_datetime_t *datetime) {
    uint32_t flags = kspin_lock_irqsave(&g_cmos_lock);
    bool ok = g_rtc_driver && g_rtc_driver->get_datetime(datetime);
    kspin_unlock_irqrestore(&g_cmos_lock, flags);
    return ok;
}

bool rtc_can_set_datetime(void) {
    return g_rtc_setter != NULL;
}

bool rtc_set_datetime(const rtc_datetime_t *datetime) {
    uint32_t flags = kspin_lock_irqsave(&g_cmos_lock);
    bool ok = g_rtc_setter && g_rtc_setter(datetime);
    kspin_unlock_irqrestore(&g_cmos_lock, flags);
    return ok;
}

uint8_t rtc_cmos_read_register(uint8_t reg) {
    uint32_t flags = kspin_lock_irqsave(&g_cmos_lock);
    outb(0x70, reg);
    io_wait();
    uint8_t value = inb(0x71);
    kspin_unlock_irqrestore(&g_cmos_lock, flags);
    return value;
}
