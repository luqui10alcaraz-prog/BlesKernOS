#include "../../include/rtc.h"
#include "../../include/pic.h"
#include "../../include/driver.h"

static uint8_t cmos_read(uint8_t reg) {
    outb(0x70, reg);
    io_wait();
    return inb(0x71);
}

static void cmos_write(uint8_t reg, uint8_t value) {
    outb(0x70, reg);
    io_wait();
    outb(0x71, value);
    io_wait();
}

static bool rtc_wait_ready(void) {
    for (uint32_t i = 0; i < 4096; i++)
        if (!(cmos_read(0x0A) & 0x80)) return true;
    return false;
}

static uint8_t from_bcd(uint8_t value) {
    return (uint8_t)((value & 0x0F) + ((value >> 4) * 10));
}

static uint8_t rtc_encode(uint8_t value, uint8_t status_b) {
    return (status_b & 0x04) ? value : (uint8_t)(((value / 10) << 4) | (value % 10));
}

static bool rtc_write_datetime(const rtc_datetime_t *datetime) {
    static const uint8_t days[] = {31,28,31,30,31,30,31,31,30,31,30,31};
    static const uint8_t offsets[] = {0,3,2,5,0,3,5,1,4,6,2,4};
    if (!datetime) return false;
    uint16_t year = datetime->date.year;
    uint8_t month = datetime->date.month;
    uint8_t day = datetime->date.day;
    uint8_t hour = datetime->time.hour;
    if (year < 1970 || year > 2069 || month < 1 || month > 12 ||
        day < 1 || hour > 23 || datetime->time.minute > 59 || datetime->time.second > 59 ||
        day > days[month - 1] + (month == 2 && year % 4 == 0) ||
        !rtc_wait_ready()) return false;

    uint8_t status_b = cmos_read(0x0B);
    if (status_b & 0x80) return false;
    uint8_t pm = 0;
    if (!(status_b & 0x02)) {
        pm = hour >= 12 ? 0x80 : 0;
        hour %= 12;
        if (!hour) hour = 12;
    }
    uint16_t weekday_year = year - (month < 3);
    uint8_t weekday = (uint8_t)((weekday_year + weekday_year / 4 - weekday_year / 100 +
                      weekday_year / 400 + offsets[month - 1] + day) % 7 + 1);
    uint8_t century = cmos_read(0x32);
    bool known_century = century == rtc_encode(19, status_b) || century == rtc_encode(20, status_b);
    if (!known_century && century != 0 && century != 0xFF) return false;

    cmos_write(0x0B, status_b | 0x80);
    cmos_write(0x00, rtc_encode(datetime->time.second, status_b));
    cmos_write(0x02, rtc_encode(datetime->time.minute, status_b));
    cmos_write(0x04, rtc_encode(hour, status_b) | pm);
    cmos_write(0x06, weekday);
    cmos_write(0x07, rtc_encode(day, status_b));
    cmos_write(0x08, rtc_encode(month, status_b));
    cmos_write(0x09, rtc_encode((uint8_t)(year % 100), status_b));
    if (known_century) cmos_write(0x32, rtc_encode((uint8_t)(year / 100), status_b));
    cmos_write(0x0B, status_b);
    return true;
}

static uint16_t rtc_expand_year(uint8_t year, uint8_t century) {
    if (century != 0 && century != 0xFF)
        return (uint16_t)((uint16_t)century * 100U + year);

    /*
     * Fallback for machines that do not expose CMOS century register 0x32.
     * Good enough for modern dates and retro OS testing.
     */
    return (uint16_t)((year < 70) ? (2000U + year) : (1900U + year));
}

bool rtc_get_time(rtc_time_t *time) {
    uint8_t second, minute, hour;
    uint8_t second_check, minute_check, hour_check;
    uint8_t status_b;
    bool pm;
    uint8_t attempts = 4;

    if (!time || !rtc_wait_ready()) return false;

    do {
        if (!attempts--) return false;
        second = cmos_read(0x00);
        minute = cmos_read(0x02);
        hour = cmos_read(0x04);
        if (!rtc_wait_ready()) return false;
        second_check = cmos_read(0x00);
        minute_check = cmos_read(0x02);
        hour_check = cmos_read(0x04);
    } while (second != second_check || minute != minute_check ||
             hour != hour_check);

    status_b = cmos_read(0x0B);
    pm = (hour & 0x80) != 0;
    hour &= 0x7F;

    if (!(status_b & 0x04)) {
        second = from_bcd(second);
        minute = from_bcd(minute);
        hour = from_bcd(hour);
    }

    if (!(status_b & 0x02)) {
        if (pm && hour < 12) hour = (uint8_t)(hour + 12);
        if (!pm && hour == 12) hour = 0;
    }

    time->second = second;
    time->minute = minute;
    time->hour = hour;
    return true;
}

bool rtc_get_date(rtc_date_t *date) {
    uint8_t day, month, year, century;
    uint8_t day_check, month_check, year_check, century_check;
    uint8_t status_b;
    uint16_t full_year;
    uint8_t attempts = 4;

    if (!date || !rtc_wait_ready()) return false;

    do {
        if (!attempts--) return false;
        day = cmos_read(0x07);
        month = cmos_read(0x08);
        year = cmos_read(0x09);
        century = cmos_read(0x32);

        if (!rtc_wait_ready()) return false;

        day_check = cmos_read(0x07);
        month_check = cmos_read(0x08);
        year_check = cmos_read(0x09);
        century_check = cmos_read(0x32);
    } while (day != day_check || month != month_check ||
             year != year_check || century != century_check);

    status_b = cmos_read(0x0B);
    if (!(status_b & 0x04)) {
        day = from_bcd(day);
        month = from_bcd(month);
        year = from_bcd(year);
        if (century != 0 && century != 0xFF)
            century = from_bcd(century);
    }

    full_year = rtc_expand_year(year, century);

    if (full_year < 1 || month < 1 || month > 12 || day < 1 || day > 31)
        return false;

    date->year = full_year;
    date->month = month;
    date->day = day;
    return true;
}

bool rtc_get_datetime(rtc_datetime_t *datetime) {
    if (!datetime) return false;
    for (uint8_t attempt = 0; attempt < 3; attempt++) {
        rtc_date_t after;
        if (!rtc_get_date(&datetime->date) || !rtc_get_time(&datetime->time) ||
            !rtc_get_date(&after)) return false;
        if (after.day == datetime->date.day && after.month == datetime->date.month &&
            after.year == datetime->date.year) return true;
    }
    return false;
}

static bool rtc_driver_init(void) {
    static const rtc_driver_ops_t ops = {
        rtc_get_time,
        rtc_get_date,
        rtc_get_datetime
    };
    if (!rtc_register_driver(&ops)) return false;
    rtc_register_setter(rtc_write_datetime);
    return true;
}

const bk_driver_module_t *bleskernos_driver_query(void) {
    static const bk_driver_module_t module = {
        BK_DRIVER_ABI_VERSION,
        sizeof(bk_driver_module_t),
        1U, 0U,
        "cmos-rtc",
        "Reloj de tiempo real CMOS",
        rtc_driver_init,
        NULL
    };
    return &module;
}
