/* ovl_crcsmall.c — CRC-16/XMODEM and CRC-32 four bits at a time, for zip's
 * cipher.
 * SPDX-License-Identifier: 0BSD
 *
 * The zip cipher's image (ovl_cryptzip) calls unc_crc32 for its key update,
 * a byte a call (src/unc_crypt_zip.c). The byte-wide tables of
 * src/unc_crc_xmodem.c and src/unc_crc_32.c are 1,536 B; these are 96 B of
 * table and two lookups a byte (DECISIONS.md 2026-12-21, *the three CRC
 * tables*). Same names, same results. Only the CRC-32 is linked: nothing
 * else the ciphers hold calls the CRC-16, and --gc-sections drops it.
 *
 * The sniffer's image carried them too, and the byte-wide CRC-16/ARC beside
 * them, until 2026-12-22: it calls the shared images now (src/unc_images.h,
 * CRC32, CRCARC and CRCXM), as every other image does. The zip cipher does
 * not: its image links no forwards file (that file defines the cipher
 * entries too), so a call of the shared CRC-32 would be a forward written by
 * hand that tools/overlay/images.py's USES check cannot see; priced in
 * DECISIONS.md 2026-12-22, *the ciphers an archive's format names*, not
 * taken.
 * tools/check_crc_tables.py rebuilds each table from its polynomial and
 * runs these functions against the byte-wide ones.
 *
 * Entry i of a table is i shifted out four bits through the polynomial.
 */
#include "unc_internal.h"

/* CRC-16/XMODEM, poly 0x1021, MSB first. */
static const uint16_t crcs_xmodem[16] = {
    0x0000, 0x1021, 0x2042, 0x3063, 0x4084, 0x50A5, 0x60C6, 0x70E7,
    0x8108, 0x9129, 0xA14A, 0xB16B, 0xC18C, 0xD1AD, 0xE1CE, 0xF1EF,
};

/* CRC-32, poly 0xEDB88320 reflected. */
static const uint32_t crcs_crc32[16] = {
    0x00000000, 0x1DB71064, 0x3B6E20C8, 0x26D930AC,
    0x76DC4190, 0x6B6B51F4, 0x4DB26158, 0x5005713C,
    0xEDB88320, 0xF00F9344, 0xD6D6A3E8, 0xCB61B38C,
    0x9B64C2B0, 0x86D3D2D4, 0xA00AE278, 0xBDBDF21C,
};

uint16_t unc_crc16_xmodem(uint16_t crc, const uint8_t *buf, int32_t len)
{
    while (len-- > 0) {
        crc ^= (uint16_t)((unsigned)*buf++ << 8);
        crc = (uint16_t)((crc << 4) ^ crcs_xmodem[crc >> 12]);
        crc = (uint16_t)((crc << 4) ^ crcs_xmodem[crc >> 12]);
    }
    return crc;
}

uint32_t unc_crc32(uint32_t crc, const uint8_t *buf, int32_t len)
{
    while (len-- > 0) {
        crc ^= *buf++;
        crc = (crc >> 4) ^ crcs_crc32[crc & 15u];
        crc = (crc >> 4) ^ crcs_crc32[crc & 15u];
    }
    return crc;
}
