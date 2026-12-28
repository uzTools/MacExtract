/* Files.h — the one File Manager call mac/ovl_part.inc.c makes: a read at an
 * offset of the application's own resource fork, which is
 * tests/ovlbox/ovlbox.c's (ovlbox_file). A STUB for
 * tests/run_overlay_host.sh; see tests/ovlbox/toolbox/Memory.h.
 *
 * SPDX-License-Identifier: 0BSD
 */
#ifndef OVLBOX_FILES_H
#define OVLBOX_FILES_H

#include "Memory.h"

typedef struct ParamBlockRec {
    struct {
        void *ioCompletion;
        short ioRefNum;
        Ptr   ioBuffer;
        long  ioReqCount, ioActCount;
        short ioPosMode;
        long  ioPosOffset;
    } ioParam;
} ParamBlockRec;
OSErr PBReadSync(ParamBlockRec *pb);

#define OVLBOX_APP_REF 77
#define LMGetCurApRefNum() OVLBOX_APP_REF

#endif /* OVLBOX_FILES_H */
