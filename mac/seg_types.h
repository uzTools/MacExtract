/*
 * seg_types.h — the segment host's types, shared by macextract_mac.c and
 * the image that sets a set up (tools/overlay/ovl_segsetup.c). Both must
 * see the same layout, so nothing in it depends on a -D: an image is
 * built without one.
 *
 * SPDX-License-Identifier: 0BSD
 */
#ifndef UNC_SEG_TYPES_H
#define UNC_SEG_TYPES_H

typedef struct {
    short    refNum;
    uint32_t size;
    uint32_t pos;
} FileIO;

/* The engine's allocator's state (macextract_mac.c, mal_alloc): the
 * destination dialog's count makes one of its own. */
typedef struct {
    long budget;    /* remaining bytes the engine may hold */
    long initial;   /* starting budget (taken at the first allocation) */
    long lowmark;   /* lowest budget ever seen => peak = initial - lowmark */
    char taken;     /* 0 until the budget has been computed */
} MacAlloc;

#define kErrorALRT  130      /* the error alert; the set code uses it too */
#define kSegMaxKnown 64      /* parts we can remember where to find */
#define kSegVols 24          /* volumes the part dialog keeps track of */

typedef struct {
    short vRefNum;
    long  dirID;
    Str63 name;
    short drive;        /* its disk's drive when remembered; 0 for none */
} SegLoc;

typedef struct SegHost {
    UncSegmentDesc desc;
    SegLoc  loc[kSegMaxKnown + 1];   /* loc[p].name[0] == 0 => unknown */
    /* Payload bytes of each part actually opened, so that "how much is
     * left" is a sum over what has been SEEN rather than a running
     * total. Indexed by part, so a part opened twice counts once. */
    uint32_t psize[kSegMaxKnown + 1];
    FileIO  fio;                     /* the one open part */
    short   refNum;                  /* 0 = nothing open */
    DialogPtr hide;                  /* progress dialog to hide while asking */
    int     asked;                   /* nonzero once the user was involved */
    int     cancelled;               /* user chose Cancel in the alert */
    /* Name-placed schemes only: the stem the family shares, and the
     * highest member number seen — which is how a set missing a part in
     * the middle is told from one that simply ends there. */
    unsigned char stem[64];
    short   stemlen;
    int     highest;
    /* Where a part that arrived inside an envelope is decoded to, and
     * whether any was. */
    short   tmpVol;
    long    tmpDir;
    short   holdRef;     /* a file held open on the destination (SegSetup) */
    int     peeled;
    unsigned char skipped[kSegMaxKnown + 1];   /* Cancel: go on without it */
    Str63   opened;      /* the file opened: the set's name where it has none */
    unsigned char askLast;   /* the part asked for may not exist (a split) */
    /* A part numbered past kSegMaxKnown was seen (SegRemember), which no
     * table here has a row for: 1, and 2 once seg_need has said so. In the
     * byte of padding askLast left. */
    unsigned char over;
    uint32_t plen[kSegMaxKnown + 1];  /* a part's length, kept past its disk */
    uint32_t aofs[kSegMaxKnown + 1];  /* where the read ahead holds a part */
    unsigned char held[kSegMaxKnown + 1];   /* in the read ahead's block */
    /* The set code's, for the shell: the read ahead across the set at the
     * first entry (SegFill), and a part opened again after the block was
     * given up to the decoder (SegReopen). */
    void (*fill)(struct SegHost *, int);
    int  (*reopen)(struct SegHost *, int);
    /* The part dialog's own, here rather than in globals so that they
     * cost the heap only while a set is being joined: the folder
     * Standard File showed last, and the volumes mounted when the
     * dialog opened with the drive each was in (0: offline, or none). */
    short   shownVol;
    long    shownDir;
    short   volRef[kSegVols], volDrv[kSegVols], volN;
} SegHost;

/* The read ahead's block (mac/macextract_mac.c, *The archive cache*):
 * the application's, and reached by the set code, which holds a set's
 * parts in it (cache_hold, cache_take in mac/seg_run.inc.c). `used` is
 * the held parts' total, 0 while the block is a window on one open part,
 * so SegHost.held means something only while it is not 0. */
typedef struct {
    Handle   h;
    long     cap, len, used;
    uint32_t base, ofs;     /* the window's place; the served part's */
    FileIO  *io;            /* the archive's, or the set's open part */
    SegHost *host;          /* the set whose parts are cached */
    int      part;          /* the part io is */
} SegCache;
#define gCache      (gC.h)
#define gCacheCap   (gC.cap)
#define gCacheLen   (gC.len)
#define gCacheUsed  (gC.used)
#define gCacheBase  (gC.base)
#define gCacheOfs   (gC.ofs)
#define gCacheIO    (gC.io)
#define gCacheHost  (gC.host)
#define gCachePart  (gC.part)
/* What the block leaves free: kMemReserveMax (macextract_mac.c) + 16K. */
#define kCacheKeep  (20L * 1024 + 16L * 1024)

typedef struct {
    short    outRef;         /* PEEL: fork being written, 0 in peek mode */
    uint8_t *head;           /* PEEK: where the first bytes go           */
    int32_t  cap, len;
    int      entries;
    int      err;
} EnvSink;

/* SegSetup's inputs: what ExtractOne knows about the file it opened. */
typedef struct {
    SegHost *sh;
    const UncSegmentDesc *desc;     /* the opened file's, when it said one */
    const unsigned char *name;      /* the opened file's name */
    const unsigned char *famStem;   /* NAME of NAME.001 / NAME.zip */
    short famStemLen;
    int   famSplit, famZip;
    short inVol, origVol, outVol;
    long  inDir, origDir, outDir;
    long  size;                     /* the opened file's length */
    short inDrive;                  /* its drive before the destination */
    const struct SegRunExports *x;  /* the set code's image; NULL resident */
} SegSetupArgs;

/* What the image calls back: the application's own helpers and the
 * engine's entry points. The File Manager calls it makes are its own
 * (mac/fm_inline.h). Not in the Linux sink tests, whose mocks have no
 * `pascal` and which never run the image. */
#ifndef UNC_SINK_TEST
typedef struct {
    OSErr (*MyOpenFork)(short, long, ConstStr255Param, SignedByte, int, short *);
    OSErr (*MyHDelete)(short, long, ConstStr255Param);
    UncFormat (*unc_sniff_envelope)(UncIO *);
    int  (*unc_format_is_envelope)(UncFormat);
    int  (*unc_extract_as)(UncFormat, UncIO *, UncSink *, UncAlloc *,
                           UncProgress *, const UncOptions *);
    int  (*unc_segment_describe)(UncIO *, UncSegmentDesc *);
    int  (*unc_segment_match)(const UncSegmentDesc *, const uint8_t *, int32_t);
    int32_t   (*fio_read)(void *, void *, int32_t);
    int       (*fio_seek)(void *, unc_off_t);
    unc_off_t (*fio_tell)(void *);
    unc_off_t (*fio_size)(void *);
} SegSetupFns;
/* What the run-time image (ovl_segrun.c) calls back, and what it gives
 * the application and the setup image: mac/seg_run.inc.c's functions. */
struct OvlArgs;
struct UncCtx;
typedef struct {
    OSErr (*MyOpenFork)(short, long, ConstStr255Param, SignedByte, int, short *);
    OSErr (*MyHCreate)(short, long, ConstStr255Param);
    OSErr (*MyHDelete)(short, long, ConstStr255Param);
    void (*PStrCat)(Str255, const char *);
    void (*PStrCatNum)(Str255, long);
    void (*ShowNote)(short, const unsigned char *);
    void (*WaitForFront)(void);
    pascal Boolean (*HideInvisible)(CInfoPBPtr);
    int  (*unc_segment_describe_as)(UncIO *, UncFormat, UncSegmentDesc *);
    uint32_t (*unc_segment_first_end)(const UncSegmentDesc *, UncIO *, uint32_t);
    int  (*unc_segment_match)(const UncSegmentDesc *, const uint8_t *, int32_t);
    int  (*unc_segment_name_part)(UncFormat, const uint8_t *, uint32_t,
                                  const uint8_t *, uint32_t);
    int32_t   (*fio_read)(void *, void *, int32_t);
    int       (*fio_seek)(void *, unc_off_t);
    unc_off_t (*fio_tell)(void *);
    unc_off_t (*fio_size)(void *);
    void (*StackSample)(void);            /* NULL but in UNC_AT_STACK */
    Boolean *pSegShort, *pBackground;
    /* The joiner (src/unc_segment.c), which the image carries, calls these
     * engine names; the hooks a scheme has are the sniffer's image's, reached
     * through ovl_call (mac/ovl_shim.c). */
    int       (*unc_run)(struct UncCtx *);
    int       (*unc_read_at)(UncIO *, unc_off_t, void *, int32_t);
    uint32_t  (*unc_io_size32)(UncIO *);
    int32_t   (*ovl_call)(int32_t, int32_t, void *, void *);
    void (*cache_part)(FileIO *, struct SegHost *, int); /* the read ahead */
    SegCache *cache;                      /* its block */
} SegRunFns;

typedef struct SegRunExports {
    int  (*SegTmpOpen)(SegHost *, int, Str255, short *);
    void (*SegRemember)(SegHost *, int, short, long, ConstStr255Param);
    void (*SegScanDir)(SegHost *, short, long);
    void (*SegScanFamily)(SegHost *, short, long, int, Str63);
    uint32_t (*SegPartLength)(SegHost *, int);
    int  (*SegPartOf)(SegHost *, short, long, ConstStr255Param);
    int  (*SegAskUser)(SegHost *, int);   /* NULL in the autotest */
    int  (*seg_need)(void *, const UncSegmentDesc *, int, UncIO *);
    uint32_t (*seg_part_size)(void *, const UncSegmentDesc *, int);
    void (*seg_release)(void *, UncIO *);
    void (*SegPeelClean)(SegHost *);
    long (*SegHoldVol)(SegHost *, short, int);
    void (*SegHoldDest)(SegHost *, short, long);
    short (*SegDriveOf)(short);
    int  (*unc_extract_segments)(const UncSegmentDesc *, UncVolumeSource *,
                                 void *, UncSink *, UncAlloc *, UncProgress *,
                                 const UncOptions *);
    void (*SegShowSetName)(SegHost *, DialogPtr);   /* NULL in the autotest */
} SegRunExports;
#endif

#endif
