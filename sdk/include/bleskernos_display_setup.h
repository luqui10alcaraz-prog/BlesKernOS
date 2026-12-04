#ifndef BLESKERNOS_DISPLAY_SETUP_H
#define BLESKERNOS_DISPLAY_SETUP_H

#define BK_BOOT_DISPLAY_PATH "/SYSTEM/USER/CONFIG/BOOTGFX.INI"
#define BK_BOOT_DESKTOP_PATH "/SYSTEM/USER/CONFIG/DESKFACE.INI"

typedef struct {
    uint16_t width, height;
    uint8_t bpp, reserved;
} bk_boot_display_mode_t;

uint32_t bk_boot_display_modes(bk_boot_display_mode_t *out, uint32_t capacity);

#endif
