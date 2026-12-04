#ifndef BK_ELF_PACKED_H
#define BK_ELF_PACKED_H

#include "../include/inflate.h"

/* Optional gzip transport for native ET_REL modules on slow media. ELF still
 * performs all its ordinary section/symbol/relocation validation afterwards.
 * Only the fixed, single-member header emitted by our build tool is accepted;
 * bound the allocation before inflating and verify CRC/size independently of
 * the legacy inflater (whose gzip wrapper does not validate its trailer). */
#define ELF_PACKED_MAX_BYTES (8U * 1024U * 1024U)

static uint32_t elf_packed_le32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint32_t elf_packed_crc32(const uint8_t *data, uint32_t size) {
    static const uint32_t table[16] = {
        0x00000000U,0x1DB71064U,0x3B6E20C8U,0x26D930ACU,
        0x76DC4190U,0x6B6B51F4U,0x4DB26158U,0x5005713CU,
        0xEDB88320U,0xF00F9344U,0xD6D6A3E8U,0xCB61B38CU,
        0x9B64C2B0U,0x86D3D2D4U,0xA00AE278U,0xBDBDF21CU
    };
    uint32_t crc = 0xFFFFFFFFU;
    while (size--) {
        crc ^= *data++;
        crc = (crc >> 4) ^ table[crc & 15U];
        crc = (crc >> 4) ^ table[crc & 15U];
    }
    return ~crc;
}

/* On failure the caller retains its original allocation for normal cleanup.
 * On success a compressed allocation is exchanged for its decoded ELF; plain
 * modules are an allocation-free pass-through. */
static bool elf_unpack_native_file(void **file, uint32_t *size,
                                    const char **error) {
    const uint8_t *source = (const uint8_t *)*file;
    if (*size < 2U || source[0] != 0x1FU || source[1] != 0x8BU) return true;
    if (*size < 18U || source[2] != 8U || source[3] != 0U) {
        *error = "cabecera de modulo gzip invalida"; return false;
    }
    uint32_t expected = elf_packed_le32(source + *size - 4U);
    if (expected < 52U || expected > ELF_PACKED_MAX_BYTES) {
        *error = "tamano de modulo gzip fuera de limite"; return false;
    }
    uint8_t *decoded = (uint8_t *)kmalloc(expected);
    if (!decoded) { *error = "sin memoria para modulo gzip"; return false; }
    int32_t produced = inflate_raw_exact(source + 10U, *size - 18U, decoded, expected);
    if (produced != (int32_t)expected ||
        elf_packed_crc32(decoded, expected) != elf_packed_le32(source + *size - 8U) ||
        decoded[0] != 0x7FU || decoded[1] != 'E' || decoded[2] != 'L' || decoded[3] != 'F' ||
        decoded[4] != 1U || decoded[5] != 1U || decoded[6] != 1U ||
        decoded[16] != 1U || decoded[17] != 0U || decoded[18] != 3U || decoded[19] != 0U) {
        kfree(decoded);
        *error = "modulo gzip corrupto o ELF nativo incompatible"; return false;
    }
    kfree(*file);
    *file = decoded; *size = expected;
    return true;
}

#endif
