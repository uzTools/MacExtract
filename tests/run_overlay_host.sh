#!/bin/sh
# run_overlay_host.sh — the overlay loader, run and asserted off the Macintosh.
#
# The application ships its decoders as 'OVLY' images and until 2026-09-26 no
# automated suite reached one: the images exist only in a Retro68 build, so the
# 932-fixture corpus, the 9,320 robustness variants and every sanitiser build
# exercise the decoders as ordinary linked code. Whether an image is FOUND,
# RELOCATED, KEPT, RELEASED or RE-READ was answered by emulator tiers, by hand,
# at minutes per fixture — and three defects lived in that gap, each found by
# something other than a test (DECISIONS.md 2026-09-26, *the loader that could
# be run after all*).
#
# What this does about it, in four lanes:
#
#   1. the decoders' images, built from the SAME sources with the SAME flags by
#      tools/overlay/mkoverlay.sh, with the m68k-linux toolchain instead of
#      Retro68's (OVL_TOOL);
#   2. the REAL loader — mac/ovl_load_eager.c, unmodified — against those
#      images through the mock Memory and Resource
#      Managers in tests/ovlbox/, natively under ASan and big-endian under
#      qemu-m68k: read counts, keep and release, the relocation of every image
#      at the address it runs at, and the documented cache flush;
#   3. fixtures EXTRACTED through the images, byte-exact against the same
#      oracle manifests the Mac sink suite uses, under qemu-m68k — the images
#      are m68k code and this is where it is executed;
#   4. one fixture per image, the overlay build against the RESIDENT build of
#      the same engine, which is the only oracle for an image no manifest
#      covers (SuperDisk!, btoa, MIME).
#
# WHAT IT CANNOT SEE: tests/ovlbox/ovlbox.c's header is the list, and
# TESTING.md (*The overlay loader, off the Macintosh*) repeats it. The short
# form: no instruction cache, so a flush is counted and never needed; no
# Resource Manager; no fragmentation; and not Retro68's code generation — the
# same compiler family, not the same compiler. The emulator tiers stay.
#
# `--mutate` is the answer to "a test that passes may not be testing
# anything": it breaks the loader five ways and requires each break to be
# caught. Run by ci.sh like everything else here.
set -e
cd "$(dirname "$0")/.."

MODE=${1:-}
# --shipped-only grades the RETRO68 images instead of building any: the ones
# `build/mac/` holds, which are the bytes dist/ ships. They load here and their
# relocations can be checked; they cannot be CALLED from an m68k-linux binary
# (measured: SIGSEGV, two toolchains' conventions), so that lane stops at the
# loader. ci.sh runs it after variant 4, which is what builds them.
if [ "$MODE" = "--shipped-only" ]; then B=build/ovlhost-shipped; else B=build/ovlhost; fi
GEN=$B/gen
IMG=$B/img

if ! command -v m68k-linux-gnu-gcc >/dev/null 2>&1; then
    echo "overlay-host: no m68k-linux-gnu-gcc — skipping (the images are m68k)"
    exit 0
fi

fail() { echo "overlay-host: FAILED — $1" >&2; exit 1; }

rm -rf $B
mkdir -p $GEN $IMG

# The inventory is src/unc_images.h's, which also writes mac/CMakeLists.txt's
# rules, read rather than restated: a second copy of it here would grade images that are not the ones the Macintosh loads
# (tools/overlay/images.py).
python3 tools/overlay/images.py --check || fail "the image inventory"
NIMG=$(python3 tools/overlay/images.py --count) || fail "the image count"
NSHELL=$(python3 tools/overlay/images.py --shell-count) || fail "the shell's"
# tests/ovlbox/ovl_load_test.c's list of ids, from the same inventory.
python3 tools/overlay/images.py --c-ids > $GEN/ovl_test_ids.h \
    || fail "the loader test's ids"
python3 tools/overlay/mkforwards.py $GEN >/dev/null || fail "mkforwards"

if [ "$MODE" = "--shipped-only" ]; then
    [ -f build/mac/ovl_bundle.bin ] || {
        echo "overlay-host: no build/mac/ovl_bundle.bin — run ci.sh variant 4"
        echo "overlay-host: (the Retro68 build is what writes the shipped images)"
        exit 0; }
else

echo "overlay-host: $NIMG images, m68k-linux toolchain"
python3 tools/overlay/images.py > $B/inv.txt
while read -r ident srcs; do
    resolved=""
    for s in $srcs; do
        if [ -f "$s" ]; then resolved="$resolved $s"
        else resolved="$resolved $GEN/$(basename "$s")"; fi
    done
    OVL_ID=$ident OVL_INC=$GEN OVL_TOOL=m68k-linux-gnu- \
        sh tools/overlay/mkoverlay.sh $IMG/$ident.r $resolved >$B/mk.log 2>&1 \
        || { cat $B/mk.log; fail "building image $ident"; }
    id=$(python3 tools/overlay/ovlid.py "$ident")
    cp $IMG/$ident.bin $IMG/$id.bin          # the loader test wants them by id
    printf '%s %s/%s.bin\n' "$id" "$IMG" "$id" >> $B/images.txt
done < $B/inv.txt
[ "$(wc -l < $B/images.txt)" = "$NIMG" ] || fail "not $NIMG images"

# The loader reads ONE resource: the bundle, with every image in it.
pairs=""
while read -r ident srcs; do pairs="$pairs $ident:$IMG/$ident.bin"; done < $B/inv.txt
python3 tools/overlay/mkbundle.py $IMG/bundle.r --bin $IMG/bundle.bin \
    --first $IMG/first.r $pairs >/dev/null || fail "mkbundle"
printf '127 %s/first.bin\n128 %s/bundle.bin\n' "$IMG" "$IMG" > $B/manifest_eager.txt
fi

# The engine sources that are NOT resident in an overlay build — the same list
# mac/CMakeLists.txt filters out (a `!` in src/unc_images.h), read from it for
# the same reason.
RESIDENT_SRC=$(python3 - <<'PY'
import glob, os, subprocess
ex = set(subprocess.check_output(
    ["python3", "tools/overlay/images.py", "--resident"]).decode().split())
# The CRC files (unc_crc_*.c) are every image's own and the Macintosh's
# resident link has none; this lane links natively with no --gc-sections,
# so the probe files it keeps would not find them. They stay in it.
print(" ".join(p for p in sorted(glob.glob("src/*.c"))
                if os.path.basename(p) not in ex
                or os.path.basename(p).startswith("unc_crc_")))
PY
)

INC="-Iinclude -Isrc -Imac -Itools/overlay -Itests/ovlbox -Itests/ovlbox/toolbox -I$GEN -Ithird_party/zlib"
# UNC_AT_BUDGET is what defines gWantedAfterRelease/gKeepFail/gFlushHas/
# gFlushCalls — the probe fields a Macintosh only shows on its completion
# alert. Here they are assertions.
DEFS="-DUNC_AT_OVERLAY -DUNC_AT_BUDGET '-DOVL_LOWMEM_ROM85=ovlbox_rom85()' -DOVL_PLAN=ovlbox_plan -DOVL_LAYER=ovlbox_layer -DOVL_PIECES=ovlbox_pieces"
# The sink lane does NOT define UNC_AT_BUDGET: in mac/macextract_mac.c that
# switch turns on a heap probe built out of ApplicationZone, LMGetApplLimit and
# MaxBlock, which the mock Toolbox does not carry and which has nothing to do
# with overlays. The loader test is where those fields are read.
SINK_DEFS="-DUNC_AT_OVERLAY '-DOVL_LOWMEM_ROM85=ovlbox_rom85()' -DOVL_PLAN=ovlbox_plan -DOVL_LAYER=ovlbox_layer -DOVL_PIECES=ovlbox_pieces"

build_loadtest() {   # <out> <cc...>
    out=$1; shift
    eval "$* -std=gnu99 $INC $DEFS -DOVLBOX_NO_CALLS \
        tests/ovlbox/ovl_load_test.c tests/ovlbox/ovlbox.c tests/ovlbox/ovlbox_plan.c \
        mac/ovl_shim.c tests/ovlbox/ovlbox_seghooks.c mac/ovl_reloc.c mac/ovl_load_eager.c $RESIDENT_SRC -o $out" \
        2>$B/cc.log || { grep -v multi-char $B/cc.log | head -20; \
                         fail "building $out"; }
}

NATIVE="gcc -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all"
M68K="m68k-linux-gnu-gcc -O2 -static -mcpu=68000"

if [ "$MODE" = "--shipped-only" ]; then
    # The shipped images, by resource id, and the shipped bundle as resource
    # 128. `ovlid.py` resolves each name, so a renamed image fails here rather
    # than being quietly left out.
    for f in build/mac/ovl_*.bin; do
        n=$(basename "$f" .bin)
        case $n in ovl_bundle|ovl_first|*.r.rsrc) continue;; esac
        ident="OVL_ID_$(printf '%s' "${n#ovl_}" | tr 'a-z' 'A-Z')"
        id=$(python3 tools/overlay/ovlid.py "$ident") || fail "no id for $n"
        cp "$f" $IMG/$id.bin
        printf '%s %s/%s.bin\n' "$id" "$IMG" "$id" >> $B/images.txt
    done
    # The decoders' images and the shell's own, the destination dialog and
    # a set's setup (mac/macextract_mac.c, UNC_SHELL_IMAGES), which only the
    # Retro68 build makes — they are Toolbox code, so images.py counts them
    # apart.
    [ "$(wc -l < $B/images.txt)" = "$((NIMG + NSHELL))" ] \
        || fail "not $((NIMG + NSHELL)) shipped images"
    cp build/mac/ovl_bundle.bin $IMG/bundle.bin
    cp build/mac/ovl_first.bin $IMG/first.bin
    printf '127 %s/first.bin\n128 %s/bundle.bin\n' "$IMG" "$IMG" > $B/manifest_eager.txt
    echo "overlay-host: the SHIPPED images (Retro68), $(stat -c%s $IMG/bundle.bin) B of bundle"
fi

echo "overlay-host: the loader, native (ASan+UBSan)"
build_loadtest $B/loadtest_eager $NATIVE
OVLBOX_IMAGES=$B/manifest_eager.txt $B/loadtest_eager $IMG \
    || fail "the eager loader (native)"
# A 64K ROM has neither flush trap, and every image must still load with the
# flush falling through. The route is latched on the first call, so this is a
# whole run of its own rather than a switch inside one.
OVLBOX_NO_FLUSH_ROUTE=1 OVLBOX_IMAGES=$B/manifest_eager.txt $B/loadtest_eager $IMG \
    >/dev/null || fail "the eager loader with no flush trap"

# The release plan, over everything it reads, against a committed table
# (tests/ovlbox/ovlbox_golden.c): which images each format keeps for every
# subset of its method bits, under every envelope, and what the layer release
# gives back. The plan is the real one, compiled natively as it is for the
# loader test; the sniffer and the listing are stand-ins.
build_golden() {   # <out> <extra -I>
    out=$1; extra=$2
    eval "$NATIVE -std=gnu99 $extra $INC $DEFS -DOVLBOX_NO_CALLS \
        tests/ovlbox/ovlbox_golden.c tests/ovlbox/ovlbox_plan.c mac/ovl_shim.c \
        tests/ovlbox/ovlbox_seghooks.c $RESIDENT_SRC -o $out" 2>$B/cc.log \
        || { grep -v multi-char $B/cc.log | head -20; \
             fail "building the plan's golden test"; }
}
echo "overlay-host: the release plan against its table (native)"
build_golden $B/golden ""
# OVL_GOLDEN_DUMP=<file> writes the table the plan makes, to be read through
# tests/ovlbox/golden_uses.py before it is committed, and stops: a table
# dumped from the code it grades says only what the code says.
if [ -n "$OVL_GOLDEN_DUMP" ]; then
    $B/golden dump > "$OVL_GOLDEN_DUMP" || fail "dumping the plan's table"
    echo "overlay-host: the plan's table dumped to $OVL_GOLDEN_DUMP"
    exit 0
fi
$B/golden check tests/ovlbox/plan_golden.txt || fail "the plan differs from tests/ovlbox/plan_golden.txt"
# The table is dumped from the plan it grades, so it is also held to the
# relation of src/unc_images.h that a reader of the table does not share a
# line with: the shared images listed are the ones the images listed use.
python3 tests/ovlbox/golden_uses.py tests/ovlbox/plan_golden.txt --selftest \
    || fail "the plan's table disagrees with UNC_IMAGE_USES"

if ! command -v qemu-m68k >/dev/null 2>&1; then
    echo "overlay-host: no qemu-m68k — the native loader lanes passed; the "
    echo "overlay-host: images cannot be CALLED without it, skipping the rest"
    exit 0
fi

echo "overlay-host: the loader, big-endian m68k (qemu)"
build_loadtest $B/loadtest_eager_m68k $M68K
OVLBOX_IMAGES=$B/manifest_eager.txt qemu-m68k $B/loadtest_eager_m68k $IMG \
    || fail "the eager loader (m68k)"

if [ "$MODE" = "--shipped-only" ]; then
    # And no further. These images are Retro68's, and a Retro68 image called
    # from an m68k-linux host binary segfaults — measured 2026-09-26, not
    # assumed, on `synth-sit-rle90.sit` through the sink. What this lane
    # grades is that the SHIPPED bytes are found, relocated correctly at the
    # address they run at, kept and released; executing them is the emulator
    # tiers' (DECISIONS.md 2026-09-26, *the loader that could be run after
    # all*).
    echo "overlay-host: shipped images ok (loaded and relocated; not called)"
    exit 0
fi

# ---------------------------------------------------------------------------
# Extraction THROUGH the images. tests/mac_sink_test.c is the same harness the
# sink suite uses, built with -DUNC_AT_OVERLAY: the decoders are gone from the
# link and arrive as images, loaded by the real loader and called.
# ---------------------------------------------------------------------------
build_sink() {  # <out> <loader.c|""> <defs>
    out=$1; loader=$2; defs=$3
    eval "$M68K -std=gnu99 $SINK_EXTRA $INC $defs \
        tests/mac_sink_test.c $loader -o $out" 2>$B/cc.log \
        || { grep -v multi-char $B/cc.log | head -20; fail "building $out"; }
}
SINK_EXTRA=""
echo "overlay-host: extraction through the images (qemu-m68k)"
build_sink $B/sink_eager "tests/ovlbox/ovlbox.c tests/ovlbox/ovlbox_plan.c mac/ovl_shim.c tests/ovlbox/ovlbox_seghooks.c mac/ovl_reloc.c mac/ovl_load_eager.c $RESIDENT_SRC" "$SINK_DEFS"
# The control: the same engine with every decoder LINKED, which is the only
# oracle for an image no manifest covers.
build_sink $B/sink_resident "src/*.c third_party/zlib/*.c" ""

# TWO gradings, because they answer different questions.
#
# `oracle` is the sink suite's OWN fixture list, read out of
# tests/run_mac_sink.sh rather than copied: those fixtures have committed
# manifests AND the Mac shell's naming is already graded against them, so the
# overlay build can be held to byte-exactness there. (A fixture outside that
# list is not a fair oracle test: tools/check_mac_sink.py compares names the
# shell derives, and the resident build disagrees with the manifest for some of
# them too — measured on ddtf-dd377dda-testfile.png, where both builds write
# the same tree and neither matches. That is a naming question, not an overlay
# one.)
#
# `control` is one fixture per IMAGE against the resident build of the same
# engine, which is the only oracle for an image no manifest covers — SuperDisk!,
# btoa and MIME have none. It grades ONLY that the mechanism is transparent: a
# decoder that is wrong in both builds passes, and that is what the 932-fixture
# corpus is for.
ORACLE_FIXTURES=$(sed -n '/^FIXTURES="/,/"$/p;/^BOTHFORK_FIXTURES="/,/"$/p' \
                  tests/run_mac_sink.sh | sed 's/^[A-Z_]*="//; s/"$//; s/\\$//')
# One per image, smallest first because every run is emulated. Between them
# these reach every image but the ciphers' (every one of them runs the
# sniffer's); the ciphers' images are reached by the encrypted archives below
# (the corpus has none, and the sink harness takes a password from
# $MACSINK_PASSWORD).
CONTROL_FIXTURES="synth-sit-rle90.sit derived-KeyGraphics.sit
                  derived-keyAhead.cpt ddtf-dd377dda-testfile.png
                  lhasa-maclha-l1_subdir.lzh arc2pak1.pak synth-now-mixed.now
                  synth-packit-2.pit synth-exo-zip-deflate.zip
                  synth-exo-zip-deflate64.zip synth-exo-zip-bzip2.zip
                  shrink-wild-BBA.zip reduce-wild-fractlan.zip
                  synth-exo-tar.tar synth-exo-gz.gz synth-exo-Z.Z
                  synth-exo-tarbz2.tar.bz2
                  export-hc.hqx synth-uu-mac.uu derived-SD__Utilities.x
                  synth-os9-btoa.btoa synth-os9-yenc.yenc synth-os9-mime.mim
                  synth-os9-shar.shar synth-shar-packed.shar synth-os9-ship.ship
                  made-nulib2-deflate.shk made-diamond-compact.dia
                  made-parer-library.mtl made-macrar-split.rar amish.rar
                  synth-sqp-forks.pkg"

# `pieces` is the eager build with no room for the bundle: what fits at launch,
# and the rest read out of the application's file once the archive is known
# (mac/ovl_part.inc.c). `tight` is a heap that holds the sniffer and little
# more, so that each step drops what the last one was done with. The heap is
# the images' alone; the engine's buffers are not in it.
sink_lane() {   # <eager|pieces|tight> <archive> <out>
    case "$1" in
    pieces|tight)
        [ "$1" = pieces ] && room=170000 || room=$TIGHT
        OVLBOX_PIECES=$room OVLBOX_IMAGES=$B/manifest_eager.txt \
            qemu-m68k $B/sink_eager "$2" "$3" ;;
    *)  OVLBOX_IMAGES=$B/manifest_$1.txt qemu-m68k $B/sink_$1 "$2" "$3" ;;
    esac
}
TIGHT=62000
graded=0
for fx in $ORACLE_FIXTURES; do
    [ -f "fixtures/$fx" ] || continue
    [ -f "fixtures/manifests/$fx.json" ] || continue
    for lane in eager pieces tight; do
        out=$(mktemp -d)
        sink_lane $lane "fixtures/$fx" "$out" >/dev/null 2>&1 \
            || { rm -rf "$out"; fail "$lane: extracting $fx"; }
        python3 tools/check_mac_sink.py "fixtures/manifests/$fx.json" \
            "$out" "fixtures/$fx" >/dev/null \
            || { rm -rf "$out"; fail "$lane: $fx is not byte-exact"; }
        rm -rf "$out"
    done
    graded=$((graded + 1))
done
echo "overlay-host: $graded fixture(s) byte-exact against the oracle, whole and in pieces"

perimage=0
for fx in $CONTROL_FIXTURES; do
    [ -f "fixtures/$fx" ] || { echo "  absent, skipped: $fx"; continue; }
    # The EXIT STATUS is compared as well as the tree, and neither is required
    # to be success: two of this list's entries fail per-entry under the mock
    # File Manager, which cannot give them names of their own. What the lane
    # asserts is that the overlay build does exactly what the resident one
    # does — including failing the same entry.
    ctl=$(mktemp -d)
    # `if`, not `cmd; rc=$?`: `set -e` is on, so a plain failing command ends
    # the script before the status can be read — which it silently did here
    # once, making the whole lane look like it had passed.
    if qemu-m68k $B/sink_resident "fixtures/$fx" "$ctl" >/dev/null 2>&1
    then rc_ctl=0; else rc_ctl=$?; fi
    for lane in eager pieces tight; do
        out=$(mktemp -d)
        if sink_lane $lane "fixtures/$fx" "$out" >/dev/null 2>&1
        then rc_lane=0; else rc_lane=$?; fi
        [ "$rc_lane" = "$rc_ctl" ] \
            || { rm -rf "$out" "$ctl"; fail "$lane: $fx exited $rc_lane, the resident build $rc_ctl"; }
        diff -r "$ctl" "$out" >/dev/null \
            || { rm -rf "$out" "$ctl"; fail "$lane: $fx differs from the resident build"; }
        rm -rf "$out"
    done
    rm -rf "$ctl"
    perimage=$((perimage + 1))
done
echo "overlay-host: $perimage fixture(s) identical to the resident build, whole and in pieces"

# The ciphers' images, which no fixture above reaches (the corpus holds
# nothing encrypted): tools/synth_crypt.py's archive of each cipher but
# StuffIt classic's (its 'MKey' is the shell's to read from a resource fork),
# extracted with the password through the images, against the resident build
# of the same engine with the same password. The control must succeed, so a
# run in which a cipher image is not kept (CRYPT forwards to the image that
# holds the cipher, and an image the release did not keep answers
# UNC_ERR_MEM) differs from it. DECISIONS.md 2026-12-22, *the ciphers an
# archive's format names*.
ENC=$B/enc
mkdir -p $ENC
for k in sit5-rc4 packit-xor packit-des cpt arc-garble zip-crypt zip-aes \
         zip-aes128 zip-ses zip-ses128; do
    python3 tools/synth_crypt.py --kind $k --password hushnow \
        -o $ENC/$k.bin >/dev/null || fail "synth_crypt $k"
done
encrypted_lane() {   # <sink binary suffix: eager|pieces|resident> <archive> <out>
    if [ "$1" = resident ]; then
        MACSINK_PASSWORD=hushnow qemu-m68k $B/sink_resident "$2" "$3" \
            >/dev/null 2>&1
    else
        MACSINK_PASSWORD=hushnow sink_lane "$1" "$2" "$3" >/dev/null 2>&1
    fi
}
encgraded=0
for fx in $ENC/*.bin; do
    ctl=$(mktemp -d)
    encrypted_lane resident "$fx" "$ctl" \
        || { rm -rf "$ctl"; fail "the resident build did not extract $fx with its password"; }
    for lane in eager pieces tight; do
        out=$(mktemp -d)
        encrypted_lane $lane "$fx" "$out" \
            || { rm -rf "$out" "$ctl"; fail "$lane: $(basename $fx) did not extract through its cipher image"; }
        diff -r "$ctl" "$out" >/dev/null \
            || { rm -rf "$out" "$ctl"; fail "$lane: $(basename $fx) differs from the resident build"; }
        rm -rf "$out"
    done
    rm -rf "$ctl"
    encgraded=$((encgraded + 1))
done
echo "overlay-host: $encgraded encrypted archive(s) decrypted through the cipher images, identical to the resident build, whole and in pieces"

# ---------------------------------------------------------------------------
# Can it fail? Five breaks, each of which a green run must catch. This is the
# project's rule about tests that cannot fail, applied to the newest suite
# here rather than discovered about it later (CLAUDE.md, *Traps*).
# ---------------------------------------------------------------------------
if [ "$1" = "--mutate" ]; then
    echo "overlay-host: can it fail? twenty-seven breaks in the loader, eleven in the plan's table, seven in what an encrypted archive needs"
    MUT=$B/mut
    # <name> <manifest> <file> <old> <new>
    #
    # The mutation is applied by tests/ovlbox/mutate.py, which FAILS when its
    # pattern is absent: a sed that matches nothing exits 0, and the first
    # version of this lane reported a break as uncaught when it had never been
    # applied at all.
    mutate() {
        name=$1; man=$2; target=$3; old=$4; new=$5
        rm -rf $MUT; mkdir -p $MUT
        cp mac/ovl_reloc.c mac/ovl_load_eager.c \
           mac/release_plan.inc.c mac/ovl_part.inc.c \
           mac/ovl_part_plan.inc.c $MUT/
        python3 tests/ovlbox/mutate.py "$MUT/$target" "$old" "$new" \
            || fail "the mutation '$name' did not apply"
        eval "$NATIVE -std=gnu99 -I$MUT $INC $DEFS \
            tests/ovlbox/ovl_load_test.c tests/ovlbox/ovlbox.c \
            tests/ovlbox/ovlbox_plan.c \
            mac/ovl_shim.c tests/ovlbox/ovlbox_seghooks.c $MUT/ovl_reloc.c $MUT/ovl_load_eager.c \
            $RESIDENT_SRC -o $B/mut_bin" 2>$B/cc.log \
            || { grep -v multi-char $B/cc.log | head; fail "building mutant $name"; }
        # A break can have the loader ask for ever; the test takes a second.
        if OVLBOX_IMAGES=$man timeout 60 $B/mut_bin $IMG >$B/mut.log 2>&1; then
            echo "  NOT CAUGHT: $name" >&2
            sed -n '1,12p' $B/mut.log >&2
            fail "the loader test passed with '$name' broken"
        fi
        echo "  caught: $name"
    }
    # The relocation arithmetic itself.
    mutate "the delta dropped" \
        $B/manifest_eager.txt ovl_reloc.c \
        "+ (unsigned long)delta;" "+ 0;"
    # The trailer read with the table in the wrong place, which makes every
    # offset look like it is outside the image and skips the lot.
    mutate "the trailer table mislocated" \
        $B/manifest_eager.txt ovl_reloc.c \
        "table = size - 4 - n * 4;" "table = size - 4;"
    # The kept copy's SECOND fixup, by the DIFFERENCE of two addresses — the
    # subtlest line in the loader, and the one no tier can see fail.
    mutate "the kept copy relocated by its own address" $B/manifest_eager.txt ovl_load_eager.c \
        "(long)dst - (long)src);" "(long)dst);"
    # The bundle's first image (mac/ovl_part.inc.c), and the plan's part.
    pieces() {
        mutate "$1" \
            $B/manifest_eager.txt $2 "$3" "$4"
    }
    # The documented instruction-cache flush, at the bundle site.
    pieces "the bundle fixup does not flush" ovl_part.inc.c \
        "(long)p);
    }
    gPartHost->flush();" "(long)p);
    }"
    # The bundle lent to a dialog (DECISIONS.md 2026-12-28 and 2026-12-29).
    pieces "the loan cuts into the image before" ovl_part.inc.c \
        "        end = ovl_be32(e + 4);" "        end = ovl_be32(e + 4) - 4;"
    pieces "an image is lent before the room held" ovl_part.inc.c \
        "GetHandleSize(gPart) <= end) {" "GetHandleSize(gPart) > 0) {"
    pieces "the sniffer that was lent is not read again" ovl_load_eager.c \
        "OVL_PIECES(OVL_PART_ROOM, NULL, sniff)" "1"
    pieces "the room held leaves nothing beside it" ovl_part.inc.c \
        "FreeMem() - PART_BESIDE" "FreeMem()"
    pieces "an image read from beside its place in the file" ovl_part.inc.c \
        "gPartAt + (long)ovl_be32(ent + 4), PART_DIR + at" \
        "gPartAt + (long)ovl_be32(ent + 4) + 4, PART_DIR + at"
    pieces "an image read alone is not relocated" ovl_part.inc.c \
        "part_unpack(b + at, b + dst, size);
    gPartHost->fixup(b + dst, size, (long)(b + dst));" \
        "part_unpack(b + at, b + dst, size);"
    pieces "an image read alone is not counted" ovl_part.inc.c \
        "    b[1]++;
    return 1;" "    return 1;"
    # The decoders packed in the bundle (DECISIONS.md 2026-12-29).
    pieces "an offset one short" ovl_part.inc.c "c >> 1) + 1;" "c >> 1);"
    pieces "a kept image unpacked and not relocated" ovl_part.inc.c \
        "            gPartHost->fixup(b + dst, size, (long)(b + dst));" ""
    pieces "a ready image moved and not relocated" ovl_part.inc.c \
        "if (full == 0) gPartHost->fixup" "if (0) gPartHost->fixup"
    pieces "a packed image unpacked over its own bytes" ovl_part.inc.c \
        "at = (unsigned long)GetHandleSize(gPart) & ~3UL;" \
        "at = part_past(w - 12);"
    pieces "the block ends short of its last image's aligned end" ovl_part.inc.c \
        "part_grow(PART_ALIGN(dst + size), 0)" "part_grow(dst + size, 0)"
    pieces "what was unpacked is still listed packed" ovl_part.inc.c \
        "        b[1]--;" ""
    pieces "no room is held for a decoder" ovl_part.inc.c \
        "    if (n == PART_ALL) part_hold();" ""
    pieces "the release does not unpack what it keeps" ovl_part_plan.inc.c \
        "        plan_want(host, out + 2, out + 2 + n, OVL_WANT_KB(8) | OVL_WANT_DROP);" ""
    pieces "a set's join is not made ready beside a whole bundle" \
        ovl_part_plan.inc.c \
        "    return plan_want(host, t, shared_images(t, k)," \
        "    return 1 || plan_want(host, t, shared_images(t, k),"
    pieces "an envelope in an envelope keeps a bundle its reader has no room beside" \
        ovl_part_plan.inc.c \
        "UNC_FORMAT_LZ4 ? 128 : 56)" "UNC_FORMAT_LZ4 ? 0 : 0)"
    pieces "a bundle in pieces says it is whole" ovl_part.inc.c \
        "r = PART_HERE != PART_ALL;" "r = 0;"
    pieces "what is done with is not dropped" ovl_part.inc.c \
        "        PART_DIR[1] = (unsigned char)i;" "        break;"
    pieces "what the plan keeps is not read" ovl_part_plan.inc.c \
        "    plan_want(host, out + 2, out + 2 + n, OVL_WANT_KB(8) | drop);" ""
    pieces "an envelope in an envelope keeps nothing in pieces" \
        ovl_part_plan.inc.c "(n == 0 ||" "(0 ||"
    mutate "the grow zone procedure outlives the dialog" $B/manifest_eager.txt ovl_load_eager.c \
        "    SetGrowZone(NULL);" ""
    # The bundle left unlocked, which the mock's compacting heap then moves.
    mutate "the loader does not lock the bundle" \
        $B/manifest_eager.txt ovl_load_eager.c \
        "    HLock(gBundle);
    OVL_PIECES(OVL_PART_FIX" "    OVL_PIECES(OVL_PART_FIX"
    # And the release that keeps nothing it must: the shared images, which
    # every image reaches through the host vector. The plan is the set's
    # setup image's on the Macintosh and compiled in here (ovlbox_plan.c).
    mutate "the shared images are not kept" \
        $B/manifest_eager.txt release_plan.inc.c \
        "    k = shared_images(out + 2, k);" "    /* not kept */"
    # A wrong mask, which compiles and shows only as a per-entry "not enough
    # memory" on the archive that needs the image: the golden table must
    # catch each group's mask cut by one bit, and a group's images swapped.
    gmut() {
        name=$1; old=$2; new=$3
        rm -rf $MUT; mkdir -p $MUT
        cp mac/release_plan.inc.c src/unc_images.h $MUT/
        python3 tests/ovlbox/mutate.py "$MUT/unc_images.h" "$old" "$new" \
            || fail "the mutation '$name' did not apply"
        build_golden $B/mut_golden "-I$MUT"
        if $B/mut_golden check tests/ovlbox/plan_golden.txt >/dev/null 2>&1; then
            echo "  NOT CAUGHT: $name" >&2
            fail "the plan's golden test passed with '$name' broken"
        fi
        echo "  caught: $name"
    }
    # The loader's plan buffer, which nothing bounds at run time: 22 bytes
    # hold 20 keeps, one short of the table's longest plan, and must fail.
    build_golden $B/mut_golden "-DOVL_PLAN_MAX=22"
    if $B/mut_golden check tests/ovlbox/plan_golden.txt >/dev/null 2>&1; then
        fail "the plan's golden test passed with the loader's plan[] too short"
    fi
    echo "  caught: the loader's plan buffer shorter than the longest plan"
    gmut "the zip mask cut by a bit" "METHOD(ZIPOLD, ZIPOLD, 0x7EL)" "METHOD(ZIPOLD, ZIPOLD, 0x7CL)"
    gmut "zip's Deflate64 left out of the mask" "METHOD(ZIPOLD, NUFXZ, 0x1200L)" "METHOD(ZIPOLD, NUFXZ, 0x1000L)"
    gmut "StuffIt's module bit moved" "METHOD(SITMETH, CCUBE, 0x10000L)" "METHOD(SITMETH, CCUBE, 0x20000L)"
    gmut "SuperDisk!'s mask short of 15" "METHOD(SDLZ, SDLZ, 0xFC00L)" "METHOD(SDLZ, SDLZ, 0x7C00L)"
    gmut "ARC's mask taking Trimmed's 12" "METHOD(ARCPAK, ARCPAK, 0x0C00L)" "METHOD(ARCPAK, ARCPAK, 0x1C00L)"
    gmut "a method group in another image" "METHOD(SSALG, SSALG, 0x18L)" "METHOD(SSALG, LZHDYN, 0x18L)"
    gmut "PackIt listed as a count of its own" "GROUP(PACKITENC, COUNT_ONLY)" "GROUP(PACKITENC, COUNT)"
    # And a USES row, which compiles and shows as a call through a vector
    # slot nobody patched: the golden table must catch a shared image
    # missing from an image's row and one given to another.
    gmut "SpaceSaver's Alg 3 and 4 without the bit reader" "USES(SSALG, UNC_SHARED(BITIN))" "USES(SSALG, UNC_SHARED(CRCXM))"
    gmut "AppleLink's LZW swapped for LZAH" "USES(SQP, UNC_SHARED(LZW))" "USES(SQP, UNC_SHARED(LZAH))"
    # The ciphers' images: which of them a format keeps. The golden table
    # catches a cipher image not kept, one given to a format that cannot have
    # it, and a zip's two told apart wrongly; and an encrypted archive
    # extracted through the images fails where its cipher image is not kept
    # and passes where another's is not.
    pmut() {
        name=$1; old=$2; new=$3
        rm -rf $MUT; mkdir -p $MUT
        cp mac/release_plan.inc.c $MUT/
        python3 tests/ovlbox/mutate.py "$MUT/release_plan.inc.c" "$old" "$new" \
            || fail "the mutation '$name' did not apply"
        build_golden $B/mut_golden "-I$MUT"
        if $B/mut_golden check tests/ovlbox/plan_golden.txt >/dev/null 2>&1; then
            echo "  NOT CAUGHT: $name" >&2
            fail "the plan's golden test passed with '$name' broken"
        fi
        echo "  caught: $name"
    }
    pmut "StuffIt's DES image not kept" \
        "if (cs & CS_DES) *k++ = OVL_ID_CRYPTDES - OVL_ID_CRYPT;" "/* not kept */"
    pmut "ARC given the DES image" "    0,                                              /* XOR: CRYPT's own */" \
        "    CS_DES,                                         /* XOR: CRYPT's own */"
    pmut "a zip's AES kept for the traditional cipher" \
        "(((zr >> UNC_ZIP_SCAN_CIPHER) & UNC_ZIP_SCAN_AES)" "(((zr >> UNC_ZIP_SCAN_CIPHER) & UNC_ZIP_SCAN_ZIPCRYPT)"
    for k in packit-des:CS_DES packit-xor:CS_DES zip-aes:CS_AES zip-crypt:CS_AES zip-ses:CS_SES zip-aes:CS_SES \
             cpt:CS_CPT sit5-rc4:CS_RC4 arc-garble:CS_DES; do
        arc=${k%%:*}; img=${k##*:}
        rm -rf $MUT; mkdir -p $MUT
        cp mac/release_plan.inc.c $MUT/
        python3 tests/ovlbox/mutate.py "$MUT/release_plan.inc.c" \
            "if (cs & $img) *k++ =" "if (0 && (cs & $img)) *k++ =" \
            || fail "the mutation '$img' did not apply"
        SINK_EXTRA="-I$MUT"
        build_sink $B/sink_mut "tests/ovlbox/ovlbox.c tests/ovlbox/ovlbox_plan.c mac/ovl_shim.c tests/ovlbox/ovlbox_seghooks.c mac/ovl_reloc.c mac/ovl_load_eager.c $RESIDENT_SRC" "$SINK_DEFS"
        SINK_EXTRA=""
        ctl=$(mktemp -d); out=$(mktemp -d)
        encrypted_lane resident "$ENC/$arc.bin" "$ctl" || fail "the control did not extract $arc"
        if MACSINK_PASSWORD=hushnow OVLBOX_IMAGES=$B/manifest_eager.txt \
               qemu-m68k $B/sink_mut "$ENC/$arc.bin" "$out" >/dev/null 2>&1 \
           && diff -r "$ctl" "$out" >/dev/null; then same=1; else same=0; fi
        rm -rf "$ctl" "$out"
        # The archive that needs the image must come out differently, the
        # one that does not (a cipher of another image) the same.
        case "$k" in
        packit-des:*|zip-aes:CS_AES|zip-ses:*|cpt:*|sit5-rc4:*)
            [ $same = 0 ] || fail "$arc extracted with $img not kept" ;;
        *)  [ $same = 1 ] || fail "$arc failed with $img not kept, which it does not need" ;;
        esac
        echo "  caught: $img not kept, $arc $([ $same = 1 ] && echo unaffected || echo fails)"
    done
fi

echo "overlay-host: ok"
