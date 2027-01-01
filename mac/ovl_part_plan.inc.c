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
 * one go where it fits. Where it does not, only what the archive's own
 * directory names is, in the room of the sniffer and the destination dialog,
 * which are done with. */

/* A list read, `spare` KB left free (part_want): 1 if all of it is here. */
static int plan_want(const OverlayHost *host, unsigned char *t,
                     unsigned char *k, long how)
{
    return (int)PLAN_PIECES(host, OVL_PART_WANT, t, (void *)((k - t) | how));
}

/* Whether the plan asks the sniffer about an archive of this format. */
static int plan_sniffs(UncFormat fmt)
{
    return (keep_row(fmt) & KEEP_PEEK) || fmt == UNC_FORMAT_ZIP ||
           fmt == UNC_FORMAT_COMPACTPRO || fmt == UNC_FORMAT_SIT5;
}

/* Before the plan reads the archive's directory or lists it: nothing where the
 * reader is here, which then says what is missing; else the reader and what
 * the archive may turn out to name, every method and cipher, if there is room
 * for them all; what it does not name is not kept. If there is not, the
 * sniffer where the plan asks it. Returns whether the sniffer can be asked. */
static int part_ahead(const OverlayHost *host, UncFormat fmt, long drop)
{
    unsigned char t[OVL_PLAN_MAX + 8], *k = t;
    unsigned long row = keep_row(fmt);
    int sniffs = plan_sniffs(fmt);
    if (row == 0) return 0;
    *k++ = (unsigned char)((row & KEEP_IMAGE_MASK) - 1);
    if (sniffs) *k++ = OVL_ID_SNIFF - OVL_ID_CRYPT;
    if (plan_want(host, t, shared_images(t, k), OVL_WANT_HERE)) return sniffs;
    if (row & KEEP_CRYPT)
        k = cipher_images(gCipherSet[(row & KEEP_CIPHERS) >>
                                     KEEP_CIPHER_SHIFT], k);
    if (row & KEEP_ZLIB) *k++ = OVL_ID_EXO - OVL_ID_CRYPT;
    if (KEEP_GROUP(row)) k = meth_images(-1, KEEP_GROUP(row), k);
    k = shared_images(t, k);
    if (plan_want(host, t, k, OVL_WANT_ALL | OVL_WANT_KB(24) | drop))
        return sniffs;
    if (!sniffs) return 0;
    t[0] = OVL_ID_SNIFF - OVL_ID_CRYPT;
    k = shared_images(t, t + 1);
    return plan_want(host, t, k, OVL_WANT_KB(8) | drop);
}

/* An envelope's reader and what its layer is sniffed and planned afresh
 * with, as a joined set's is. */
static int part_nested(UncFormat fmt, unsigned char *out)
{
    unsigned char *k = out + 2;
    gLayerDrop = (unsigned char)((keep_row(fmt) & KEEP_IMAGE_MASK) - 1);
    gLayerAs = OVL_PEEK_JOINED;
    out[0] = OVL_PEEK_JOINED;
    out[1] = gLayerDrop;
    *k++ = gLayerDrop;
    *k++ = OVL_ID_SNIFF - OVL_ID_CRYPT;
    *k++ = OVL_ID_PLAN - OVL_ID_CRYPT;
    return (int)(shared_images(out + 2, k) - (out + 2));
}

/* What an envelope's reader takes beside its images, in KB: `.Z` 121 at 16
 * bits and LZ4 a block, bzip2 all there is (a level 9 block and its table are
 * 3.6 MB, and it is slower with less), the rest gzip's 52 or less (tools/vmac/nestpairs.py;
 * DECISIONS.md 2026-12-30, *the envelope in an envelope*). */
#define PLAN_READS(fmt) \
    ((fmt) == UNC_FORMAT_BZIP2 ? 3700 : \
     (fmt) == UNC_FORMAT_COMPRESS_Z || (fmt) == UNC_FORMAT_LZ4 ? 128 : 56)

/* The plan where the bundle is whole and nothing it lists is unpacked yet
 * (part_settle does that, in the room of what it does not list). A plan of
 * nothing keeps the bundle, its decoders packed, and has what this layer runs
 * made ready beside it. Where there is no room for that it is planned as in
 * pieces, 0 here: what this layer runs, and the bundle read again after it. */
static int plan_whole(const OverlayHost *host, UncFormat fmt,
                      unsigned char *out, int n)
{
    unsigned char t[OVL_PLAN_MAX], *k = t;
    unsigned long row = keep_row(fmt);
    unsigned i;
    if (n != 0) {
        plan_want(host, out + 2, out + 2 + n, OVL_WANT_KB(8) | OVL_WANT_DROP);
        return 1;
    }
    if (row) {
        *k++ = (unsigned char)((row & KEEP_IMAGE_MASK) - 1);
        if (row & KEEP_UUB64) *k++ = OVL_ID_UUB64 - OVL_ID_CRYPT;
    } else {
        for (i = 0; i < sizeof gJoined - (fmt != UNC_FORMAT_YENCSEG); i++)
            *k++ = gJoined[i];
    }
    /* The room is asked for again: a list that is ready to run is not held
     * to it (part_want). */
    return plan_want(host, t, shared_images(t, k),
                     row ? OVL_WANT_ALL | OVL_WANT_KB(PLAN_READS(fmt))
                         : OVL_WANT_ALL) &&
           (!row || FreeMem() >= PLAN_READS(fmt) * 1024L);
}

/* The plan, and what it keeps read. An envelope that holds an envelope keeps
 * the whole bundle where there is one; here its reader, and the layer under
 * it is planned afresh. So is one's whose layer's images would leave the
 * envelope's reader too little. `io` is NULL for a set's setup, which reads
 * ahead while images it uses are in memory: nothing is dropped then. */
static int release_plan_read(const OverlayHost *host, UncFormat fmt, UncIO *io,
                             unsigned char *out)
{
    long drop = io ? OVL_WANT_DROP : 0;
    int n, sniff = io != NULL;
    gPieces = PLAN_PIECES(host, OVL_PART_STATE, NULL, NULL) > 0;
    if (gPieces) {
        sniff = part_ahead(host, fmt, drop);
        PLAN_PIECES(host, OVL_PART_TRIM, NULL, NULL);
    }
    n = release_plan(host, sniff, fmt, io, out);
    if (!gPieces) {
        if (plan_whole(host, fmt, out, n)) return n;
        gPieces = 1;
        if (keep_row(fmt) == 0) n = release_plan(host, sniff, fmt, io, out);
    }
    if (keep_row(fmt) &&
        (n == 0 || (out[0] != 0 && out[0] != OVL_PEEK_JOINED &&
                    !plan_want(host, out + 2, out + 2 + n,
                               OVL_WANT_ALL | OVL_WANT_KB(PLAN_READS(fmt))))))
        n = part_nested(fmt, out);
    plan_want(host, out + 2, out + 2 + n, OVL_WANT_KB(8) | drop);
    if (io) PLAN_PIECES(host, OVL_PART_DONE, NULL, NULL);
    return n;
}

/* A set's setup looks for the parts through its reader (OVL_SEG_MATCH), and
 * runs before the release: what the set keeps is read ahead of it. No set's
 * plan reads the file. */
static void part_set(const OverlayHost *host, UncFormat scheme)
{
    unsigned char t[OVL_PLAN_MAX];
    if (PLAN_PIECES(host, OVL_PART_STATE, NULL, NULL) > 0 &&
        scheme < UNC_FORMAT__COUNT && gIsSet[scheme])
        release_plan_read(host, scheme, NULL, t);
}
