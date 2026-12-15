# shrinkit_build.sh — builds NufxLib 3.1.0's nulib2 and its sample Launder
# from reference/nulib2, INSIDE tools/sandbox.py's box (run_shrinkit.py runs
# it so): no network, the source read-only at /src, the binaries to /out.
# Without ./configure, which needs awk, which the box does not have: the
# config.h files below say what configure would on this machine (glibc,
# zlib and libbz2 present).
set -e
cp -r /src /out/s
cd /out/s/nufxlib
cat > config.h <<'H'
#define STDC_HEADERS 1
#define HAVE_FDOPEN 1
#define HAVE_FTRUNCATE 1
#define HAVE_LOCALTIME_R 1
#define HAVE_MEMMOVE 1
#define HAVE_MKDIR 1
#define HAVE_MKSTEMP 1
#define HAVE_MKTIME 1
#define HAVE_SNPRINTF 1
#define HAVE_STRCASECMP 1
#define HAVE_STRNCASECMP 1
#define HAVE_STRERROR 1
#define HAVE_STRTOUL 1
#define HAVE_TIMELOCAL 1
#define HAVE_VSNPRINTF 1
#define HAVE_FCNTL_H 1
#define HAVE_STDLIB_H 1
#define HAVE_SYS_STAT_H 1
#define HAVE_SYS_TIME_H 1
#define HAVE_SYS_TYPES_H 1
#define HAVE_UNISTD_H 1
#define HAVE_UTIME_H 1
#define SNPRINTF_DECLARED 1
#define VSNPRINTF_DECLARED 1
#define ENABLE_SQ 1
#define ENABLE_LZW 1
#define ENABLE_LZC 1
#define ENABLE_DEFLATE 1
#define ENABLE_BZIP2 1
H
for f in Archive ArchiveIO Bzip2 Charset Compress Crc16 Debug Deferred Deflate Entry Expand FileIO Funnel Lzc Lzw MiscStuff MiscUtils Record SourceSink Squeeze Thread Value Version; do gcc -O1 -w -I. -DHAVE_CONFIG_H -c $f.c -o $f.o; done
ar rcs libnufx.a *.o
cd ../nulib2
printf '%s\n' '#define STDC_HEADERS 1' '#define HAVE_MEMMOVE 1' '#define HAVE_MKDIR 1' '#define HAVE_STRCASECMP 1' '#define HAVE_STRNCASECMP 1' '#define HAVE_STRERROR 1' '#define HAVE_STRTOUL 1' '#define HAVE_DIRENT_H 1' '#define HAVE_FCNTL_H 1' '#define HAVE_LIMITS_H 1' '#define HAVE_STDLIB_H 1' '#define HAVE_STRINGS_H 1' '#define HAVE_SYS_STAT_H 1' '#define HAVE_SYS_TIME_H 1' '#define HAVE_SYS_TYPES_H 1' '#define HAVE_UNISTD_H 1' '#define HAVE_UTIME_NULL 1' > config.h
for f in *.c; do gcc -O1 -w -I. -I../nufxlib -DHAVE_CONFIG_H -c $f -o ${f%.c}.o; done
gcc -o /out/nulib2 *.o ../nufxlib/libnufx.a -lz -lbz2
ls -la /out/nulib2
cd ../nufxlib/samples
gcc -O1 -w -I. -I.. -DHAVE_CONFIG_H -o /out/launder Launder.c ../libnufx.a -lz -lbz2
ls -la /out/launder
