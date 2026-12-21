/* ovl_crcsmall.c — CRC-16/XMODEM and CRC-32 four bits at a time, for the sniffer
 * and the ciphers.
 * SPDX-License-Identifier: 0BSD
 *
 * The sniffer's image (ovl_sniff) holds every probe, and the probes check
 * headers and indexes of a few hundred bytes to a few KB once per file:
 * Compact Pro's index, a DiskDoubler header, a yEnc trailer. The byte-wide
 * tables of src/unc_crc_xmodem.c and src/unc_crc_32.c are 1,536 B of that
 * image, which stays in memory for an envelope; these are 96 B of table
 * and two lookups a byte (DECISIONS.md 2026-12-21, *the three CRC tables*).
 * Same names, same results: the probes call them as they call the engine's,
 * and an image that lists this file lists neither of those two, nor calls
 * the shared images that carry them (src/unc_images.h, CRC32 and CRCXM:
 * the sniffer is kept beside an envelope's layer, and a share would keep
 * two CRC images with it for the layer's sniff). The ciphers (ovl_crypt) list
 * it for the zip cipher's CRC-32, one byte a call.
 *
 * NOT the CRC-16/ARC, which the sniffer's StuffIt tracker (ovl_sittrack.c)
 * runs over every entry header of a StuffIt inside an envelope: 624 files
 * in macburger-helper.hqx, and a four-bit loop there was +95 ticks of
 * 1,300 (+7.3 %) measured on a Mac Plus. That one is src/unc_crc_arc.c's.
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
