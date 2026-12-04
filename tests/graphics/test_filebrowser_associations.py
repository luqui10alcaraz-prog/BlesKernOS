#!/usr/bin/env python3
"""Exercise Explorer icon selection with bounded association data."""
import argparse
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--cc', default='gcc')
    args = parser.parse_args()
    browser = (ROOT / 'programs/filebrowser.c').read_text(encoding='utf-8')
    helpers = browser[browser.index('static const char *fb_extension('):
                      browser.index('static void fb_draw_tile_name(')]
    code = r'''
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef struct { const char *name; uint32_t type; } vfs_dir_entry_t;
typedef struct {
    bool drive_view;
    uint32_t entry_count;
    uint8_t entry_drive[1];
    const char *associations;
    uint32_t associations_size;
    const uint32_t *hdd_icon, *cd_icon, *usb_icon, *floppy_icon, *folder_icon;
    const uint32_t *shell_icon, *files_icon, *editor_icon, *calc_icon;
    const uint32_t *midamp_icon, *netscape_icon, *image_icon, *object_icon;
    const uint32_t *config_icon, *text_icon, *midi_icon, *file_icon;
} fb_state_t;
enum { FB_DRIVE_HDD, FB_DRIVE_CD, FB_DRIVE_USB, FB_DRIVE_FLOPPY, FB_DRIVE_SD };
enum { VFS_NODE_DIR = 2 };

/* Model a native comparison that returns zero when its buffer check fails. */
#define bk_runtime_strncmp(left, right, length) ((void)(left), (void)(right), (void)(length), 0)
#define bk_runtime_strcmp(left, right) ((void)(left), (void)(right), 0)
#define bk_runtime_strlen strlen
''' + helpers + r'''
int main(void) {
    static const uint32_t editor = 1, object = 2, file = 3;
    static const char rules[] =
        "Special.Exe=/ICONS/EDITOR.BMP|/SYSTEM/PROGRAMS/TEXTEDITOR.BEX\r\n"
        "EXE=/ICONS/OBJECT.BMP|/SYSTEM/PROGRAMS/WINE.BEX";
    fb_state_t state = {.associations = rules, .associations_size = sizeof(rules) - 1,
                        .editor_icon = &editor, .object_icon = &object, .file_icon = &file};
    vfs_dir_entry_t entry = {"WORDPAD.EXE", 1};
    assert(fb_icon_for_entry(&state, &entry, 0) == &object);
    entry.name = "special.exe";
    assert(fb_icon_for_entry(&state, &entry, 0) == &editor);
    entry.name = "invalid.dat";
    assert(fb_icon_for_entry(&state, &entry, 0) == &file);

    const char bounded[] = "EXE=/ICONS/OBJECT.BMP_INVALID";
    state.associations = bounded;
    state.associations_size = sizeof("EXE=/ICONS/OBJECT.BMP") - 1;
    const char *value;
    size_t length;
    assert(fb_assoc_value(&state, "demo.Exe", &value, &length));
    assert(length == sizeof("/ICONS/OBJECT.BMP") - 1);
    assert(!memcmp(value, "/ICONS/OBJECT.BMP", length));
    entry.name = "demo.Exe";
    assert(fb_icon_for_entry(&state, &entry, 0) == &object);
    state.associations_size = 2;
    assert(!fb_assoc_value(&state, "demo.Exe", &value, &length));

    puts("PASS Explorer icon aliases, fallback and association bounds");
}
'''
    with tempfile.TemporaryDirectory(prefix='bk-explorer-icons-') as directory:
        source = Path(directory) / 'test.c'
        binary = Path(directory) / 'test.exe'
        source.write_text(code, encoding='utf-8')
        subprocess.run([args.cc, '-std=c11', '-O2', '-Wall', '-Wextra', '-Werror',
                        str(source), '-o', str(binary)], check=True)
        subprocess.run([str(binary)], check=True)


if __name__ == '__main__':
    main()
