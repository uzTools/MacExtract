/*
 * ovl_part_plan.inc.c — the release's plan where the bundle is in pieces
 * (mac/ovl_part.inc.c). Included after mac/release_plan.inc.c, whose tables
 * it reads; tools/run_tiers.py models that file and not this one.
 *
 * SPDX-License-Identifier: 0BSD
 *
 * What the plan lists is read here, so the release finds it in the directory
 * as it does in a whole bundle. On one floppy drive every return to the
 * application's disk is two swaps, so whatever an archive can want is read in
 * one go. */

/* Before the plan reads the archive's directory or lists it: the reader and
 * what the archive may turn out to name, every method and cipher. What it
 * does not name is not kept. */
static void part_ahead(UncFormat fmt)
{
    unsigned char t[OVL_PLAN_MAX + 8], *k = t;
    unsigned long row = keep_row(fmt);
    if (row == 0) return;
    *k++ = (unsigned char)((row & KEEP_IMAGE_MASK) - 1);
    if (row & KEEP_CRYPT)
        k = cipher_images(gCipherSet[(row & KEEP_CIPHERS) >>
                                     KEEP_CIPHER_SHIFT], k);
    if (row & KEEP_ZLIB) *k++ = OVL_ID_EXO - OVL_ID_CRYPT;
    if (KEEP_GROUP(row)) k = meth_images(-1, KEEP_GROUP(row), k);
    k = shared_images(t, k);
    part_all(t, (int)(k - t));
}

/* The plan, and what it keeps read. An envelope that holds an envelope keeps
 * the whole bundle where there is one; here its reader, and the layer under
 * it is planned afresh, as a joined set's is. */
static int release_plan_read(const OverlayHost *host, OverlayEntry sniff,
                             UncFormat fmt, UncIO *io, unsigned char *out)
{
    int n;
    if (PLAN_PART()) part_ahead(fmt);
    n = release_plan(host, sniff, fmt, io, out);
    if (!PLAN_PART()) return n;
    if (n == 0 && keep_row(fmt)) {
        unsigned char *k = out + 2;
        gLayerDrop = (unsigned char)((keep_row(fmt) & KEEP_IMAGE_MASK) - 1);
        gLayerAs = OVL_PEEK_JOINED;
        out[0] = OVL_PEEK_JOINED;
        out[1] = gLayerDrop;
        *k++ = gLayerDrop;
        *k++ = OVL_ID_SNIFF - OVL_ID_CRYPT;
        *k++ = OVL_ID_SEGSETUP - OVL_ID_CRYPT;
        n = (int)(shared_images(out + 2, k) - (out + 2));
    }
    part_all(out + 2, n);
    if (!gIsSet[fmt] || io != NULL) part_layouts(0);  /* not yet: part_set */
    return n;
}

/* A set's setup looks for the parts through its reader (OVL_SEG_MATCH), and
 * runs before the release: what the set keeps is read ahead of it. No set's
 * plan reads the file. */
static const OverlayHost *gPartHost = (const OverlayHost *)1;
static void part_set(UncFormat scheme)
{
    unsigned char t[OVL_PLAN_MAX];
    if (PLAN_PART() && scheme < UNC_FORMAT__COUNT && gIsSet[scheme])
        release_plan_read(gPartHost, NULL, scheme, NULL, t);
}
