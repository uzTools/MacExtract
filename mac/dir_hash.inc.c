/* dir_hash.inc.c — a folder's name as the archive has it, by which the
 * application knows the one it made (EnsureDir): in the application, and in
 * the image that finds a file again (tools/overlay/ovl_twin.c).
 *
 * SPDX-License-Identifier: 0BSD
 */
static uint32_t DirHash(const uint8_t *b, int len)
{
    uint32_t h = 5381u;
    int i;
    for (i = 0; i < len; i++) h = ((h << 5) + h) + (uint32_t)b[i];
    return ((h << 5) + h) + (uint32_t)len;
}
