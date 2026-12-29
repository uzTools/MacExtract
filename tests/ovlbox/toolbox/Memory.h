/* Memory.h — the Memory Manager calls the overlay loaders make, and no more.
 *
 * A STUB, for tests/run_overlay_host.sh only: it lets mac/ovl_load_eager.c,
 * mac/ovl_load_lazy.c and mac/ovl_shim.c compile UNMODIFIED off the
 * Macintosh, which is the whole point — a host-side copy of a loader would
 * grade itself. Implemented in tests/ovlbox/ovlbox.c.
 *
 * The shared types and the Ptr-level calls are mac/mac_mocks.h's, which the
 * sink test has used since 2026-08 for exactly this reason.
 *
 * SPDX-License-Identifier: 0BSD
 */
#ifndef OVLBOX_MEMORY_H
#define OVLBOX_MEMORY_H

#include "mac_mocks.h"

Handle NewHandle(Size n);
long MaxBlock(void);
void   DisposeHandle(Handle h);
Size   GetHandleSize(Handle h);
void   SetHandleSize(Handle h, Size n);
void   HLock(Handle h);
void   HUnlock(Handle h);
signed char HGetState(Handle h);          /* bit 7: locked */
void   HNoPurge(Handle h);
void   MoveHHi(Handle h);
OSErr  MemError(void);
/* Kept, for the test to call as the Memory Manager would. */
#ifndef pascal
#define pascal
#endif
typedef long (*GrowZoneUPP)(Size need);
#define NewGrowZoneUPP(proc) (proc)
typedef struct Zone { GrowZoneUPP gzProc; } Zone, *THz;
extern Zone ovlbox_zone;
#define ApplicationZone() (&ovlbox_zone)
#define ovlbox_growzone (ovlbox_zone.gzProc)
#define SetGrowZone(proc) (ovlbox_growzone = (proc))
long   ovlbox_freemem(void);             /* ovlbox_free, less what is held */
#define SetCurrentA5() 0L
#define SetA5(a5) ((void)(a5))
void   ReserveMem(Size n);                /* the classic ResrvMem, A040 */

#endif /* OVLBOX_MEMORY_H */
