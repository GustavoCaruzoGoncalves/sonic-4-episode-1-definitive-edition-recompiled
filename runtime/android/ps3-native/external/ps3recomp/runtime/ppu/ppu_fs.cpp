/*
 * ps3recomp - cellFs VFS (sys_fs HLE)
 *
 * Backs the game's file I/O with the real host filesystem so it can load its
 * data/config/assets. Guest PS3 paths (/dev_bdvd/..., /app_home/..., /dev_hdd0,
 * etc.) are translated to a host root (the game directory that contains
 * PS3_GAME), set by the boot harness from the EBOOT path (or $PS3_VFS_ROOT).
 *
 * Only the calls the boot actually imports are implemented:
 *   cellFsOpen/Close/Read/Write/Lseek/Stat/Fstat/Opendir/Readdir/Closedir/
 *   Mkdir/Rmdir/Unlink/Fsync.
 *
 * Context-aware HLE: guest pointers (path, buffers, out params) are read/written
 * through vm_base in big-endian.
 */
#define PPU_NO_INLINE_STORES   /* declares its own out-of-line vm_write32/64 below */
#include "../memory/vm_watch_hooks.h"
#include <errno.h>
#include "ppu_recomp.h"      /* ppu_context */
#include "../../libs/filesystem/edat.h"
#include "ps3emu/nid.h"      /* ps3_compute_nid */
#include "ps3emu/error_codes.h"
#include "ps3emu/guest_call.h" /* ps3_invoke_guest: AIO completion is a guest OPD */
#include "ps3emu/fs_write_check.h"
#include "sdata_decrypt.h"   /* SDATA/EDAT (NPD) decryption for cellFsSdataOpen */
#include "s4_l10n_overlay.h" /* texts of the language chosen in the launcher */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <errno.h>
#include <mutex>
#include <atomic>
#include <filesystem>
#include <sys/stat.h>
#include "../platform/win32_dirent.h"   /* <dirent.h>, or a Win32 stand-in */
#include "../platform/ps3_dev_flash.h"   /* ps3_dev_flash_path: PS3_DEV_FLASH may name several roots */

/* Guest-resolving host backtrace (ppu_loader.cpp). Must be declared at file scope:
 * `extern "C"` inside a function body is ill-formed in C++. */
extern "C" void ydkj_host_bt(const char* tag);
#include <fcntl.h>
#ifdef _WIN32
#include <io.h>          /* open/close on MinGW */
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>     /* SetEndOfFile: cellFsAllocateFileAreaWithoutZeroFill */
#else
#include <unistd.h>
#endif
#ifndef O_BINARY
#define O_BINARY 0       /* POSIX has no text/binary distinction */
#endif

/* 64-bit file offsets and sizes. Windows is LLP64: `long` is 32 bits, so
 * fseek(long)/ftell and `struct stat` (st_size is a 32-bit _off_t on MinGW, and
 * stat() is stat64i32) cannot express a file past 2 GiB. Disc archives are
 * routinely bigger: Lseek truncated the offset, Fstat's size came from ftell's
 * overflow result and Stat's from the 32-bit wrapper, and what those return
 * differs between CRTs: MinGW-w64's own stat() wrapper (msvcrt builds) fails
 * with EOVERFLOW, UCRT's _stat64i32 (llvm-mingw) returns the size truncated, so
 * the same title took different paths depending on the toolchain. POSIX LP64
 * is unaffected. */
#ifdef _WIN32
#  define FS_SEEK64(f, o, w) _fseeki64((f), (int64_t)(o), (w))
#  define FS_TELL64(f)       ((int64_t)_ftelli64(f))
typedef struct _stat64 fs_stat64_t;
/* _stat64 rejects a trailing slash (MinGW's stat wrapper stripped it). */
static int FS_STAT64(const char* p, fs_stat64_t* s)
{
    char t[1100]; size_t n = strlen(p);
    if (n >= sizeof t) {
#ifdef PS3_NATIVE_STRICT
        return _wstat64(std::filesystem::u8path(p).c_str(), s);
#else
        return _stat64(p, s);
#endif
    }
    memcpy(t, p, n + 1);
    while (n > 1 && (t[n - 1] == '/' || t[n - 1] == '\\') && t[n - 2] != ':') t[--n] = 0;
#ifdef PS3_NATIVE_STRICT
    return _wstat64(std::filesystem::u8path(t).c_str(), s);
#else
    return _stat64(t, s);
#endif
}
#else
#  define FS_SEEK64(f, o, w) fseeko((f), (off_t)(o), (w))
#  define FS_TELL64(f)       ((int64_t)ftello(f))
#  define FS_STAT64(p, s)    stat((p), (s))
typedef struct stat fs_stat64_t;
#endif

extern "C" uint8_t* vm_base;
#ifdef PS3_NATIVE_STRICT
extern "C" [[noreturn]] void ps3_native_stop(void);
extern "C" int ps3_native_guest_range_backed(uint32_t, uint32_t);
extern "C" void ppu_write_coherent(uint32_t, const void*, uint32_t);
extern "C" int32_t ps3_native_install_open(const char*, uint32_t, FILE**);
extern "C" void ps3_native_install_charge(uint64_t);
extern "C" int32_t ps3_native_fs_existing_mount(const char*,const char*,const char*,const char*);
extern "C" int ppu_process_control_at_least(uint64_t);
#endif
extern "C" void ppu_guest_caller(char* out, size_t n);
extern "C" uint32_t ppu_vm_size;
extern "C" void     ps3_hle_register_ctx(uint32_t nid, const char* name, void (*fn)(ppu_context*));
extern "C" void     vm_write32(uint64_t a, uint32_t v);
extern "C" void     vm_write64(uint64_t a, uint64_t v);
#include "../platform/win32_backtrace.h"   /* RtlCaptureStackBackTrace / GetModuleHandleA on POSIX */
#include "ps3emu/log_first.h"
#include "ps3emu/ps3_env_once.h"   /* ps3_env_once: each switch looked up once */

/* Host root that the PS3 mount points map into (dir containing PS3_GAME). */
extern "C" const char* ppu_vfs_root = ".";

/* CELL_FS return / mode / flag constants. */
#define CELL_OK              0
#define CELL_FS_ENOENT       (-2147418106)   /* 0x80010006 -- was -2147418090, which is 0x80010016 = CELL_ENOTCONN, not ENOENT */
#define CELL_FS_EISDIR       (-2147418094)   /* 0x80010012 */
/* 0x8001002B. This was -2147418111 = 0x80010001, which is CELL_EAGAIN ("try
 * again"), not EIO: a title that retries on EAGAIN spun on a hard I/O failure. */
#define CELL_FS_EIO          (-2147418069)
#define CELL_FS_EBADF        (-2147418070)   /* 0x8001002A: not an open fd */
#define CELL_FS_EMFILE       (-2147418068)   /* 0x8001002C: fd table full */
#define CELL_FS_EINVAL       (-2147418110)   /* 0x80010002 */
#define CELL_FS_EFAULT       ((int32_t)0x8001000Du)
#define CELL_FS_ENOSYS       (-2147418109)   /* 0x80010003 */
#define CELL_FS_S_IFDIR      0x4000u
#define CELL_FS_S_IFREG      0x8000u
#define CELL_FS_O_RDONLY     0
#define CELL_FS_O_WRONLY     1
#define CELL_FS_O_RDWR       2
/* Open flags: the PS3 SDK values (octal), byte for byte the set
 * libs/filesystem/cellFs.h declares. The hex guesses that used to be here
 * (O_CREAT 0x0200, O_TRUNC 0x0400, O_APPEND 0x0100) put the right numbers on
 * the wrong names -- 0x200 and 0x400 are TRUNC and APPEND, not CREAT and
 * TRUNC -- so a title opening a file with O_RDWR|O_CREAT (flags 0x42 =
 * 000002 | 000100) hit an unnamed bit and got a plain read-only open; the file
 * was never created. */
#define CELL_FS_O_CREAT      0x0040   /* 000100 */
#define CELL_FS_O_TRUNC      0x0200   /* 001000 */
#define CELL_FS_O_APPEND     0x0400   /* 002000 */
#define CELL_FS_O_EXCL       0x0080   /* 000200 */
#define CELL_FS_SEEK_SET     0
#define CELL_FS_SEEK_CUR     1
#define CELL_FS_SEEK_END     2
#define CELL_FS_TYPE_DIR     1
#define CELL_FS_TYPE_REG     2

/* ---- guest memory string helpers ---- */
static void guest_strcpy(char* dst, uint32_t gaddr, size_t cap)
{
    size_t i = 0;
    for (; i < cap - 1; i++) {
        if (ppu_vm_size && gaddr + i >= ppu_vm_size) break;
        char c = (char)vm_base[gaddr + i];
        if (!c) break;
        dst[i] = c;
    }
    dst[i] = 0;
}

/* Defined in runtime/syscalls/sys_fs.c -- shared by all three path
 * translators. (extern "C" is ill-formed at block scope.) */
extern "C" void ps3_vfs_ps3game_fallback(char* path, size_t cap);

/* Translate a guest path to a host path under ppu_vfs_root. Known PS3 mount
 * prefixes are stripped; the rest is appended to the root. */
static void host_path(char* out, size_t cap, const char* guest)
{
#ifdef PS3_NATIVE_STRICT
    if ((!strncmp(guest,"/dev_flash2",11) || !strncmp(guest,"/dev_flash3",11)) && (!guest[11] || guest[11]=='/')) {
        const bool third=guest[10]=='3';
        std::filesystem::path root;
#ifdef _WIN32
        if (const auto* configured=_wgetenv(third ? L"PS3_FLASH3_ROOT" : L"PS3_FLASH2_ROOT")) root=configured;
#else
        if (const auto* configured=getenv(third ? "PS3_FLASH3_ROOT" : "PS3_FLASH2_ROOT")) root=std::filesystem::u8path(configured);
#endif
        if (root.empty()) { fprintf(stderr,"[native-blocked] explicit flash state mount is missing\n"); fflush(stderr); ps3_native_stop(); }
        if (guest[11]) root/=std::filesystem::u8path(guest+12);
        const auto text=root.u8string();
        if (text.size()>=cap) { fprintf(stderr,"[native-blocked] flash path exceeds VFS buffer\n"); fflush(stderr); ps3_native_stop(); }
        memcpy(out,text.data(),text.size()); out[text.size()]=0; return;
    }
#endif
    if (guest && (strcmp(guest, "/dev/null") == 0 || strcmp(guest, "dev/null") == 0)) {
#ifdef _WIN32
        snprintf(out, cap, "NUL");
#else
        snprintf(out, cap, "/dev/null");
#endif
        return;
    }

#if defined(_WIN32) && defined(PS3_NATIVE_STRICT)
    const wchar_t* mounted = nullptr;
    if (!strncmp(guest, "/dev_hdd0", 9) && (!guest[9] || guest[9] == '/')) mounted = _wgetenv(L"PS3_HDD0_ROOT");
    if (!strncmp(guest, "/dev_hdd1", 9) && (!guest[9] || guest[9] == '/')) mounted = _wgetenv(L"PS3_HDD1_ROOT");
    if (mounted) {
        auto path = std::filesystem::path(mounted);
        if (guest[9]) path /= std::filesystem::u8path(guest + 10);
        const auto utf8 = path.u8string();
        if (utf8.size() >= cap) {
            fprintf(stderr, "[native-blocked] HDD path exceeds VFS buffer\n"); fflush(stderr); ps3_native_stop();
        }
        memcpy(out, utf8.data(), utf8.size()); out[utf8.size()] = 0;
        return;
    }
#endif
    const char* rel = guest;
    /* /dev_hdd0 overlays the installed game-update dir (a disc title patched to
     * e.g. v1.30 runs the update's EBOOT and reads its patchN.farc from
     * /dev_hdd0/game/<title>/), mirroring the PS3/RPCS3 layout: base data on
     * /dev_bdvd (disc), update data on /dev_hdd0. Set PS3_HDD0_ROOT to the host
     * dir that /dev_hdd0 maps into (the one containing game/<title>/). */
    static const char* hdd0_root = nullptr; static int hdd0_init = 0;
    if (!hdd0_init) { hdd0_root = ps3_env_once("PS3_HDD0_ROOT"); hdd0_init = 1; }
    if (hdd0_root && strncmp(guest, "/dev_hdd0/", 10) == 0) {
        snprintf(out, cap, "%s/%s", hdd0_root, guest + 10);
        for (char* p = out; *p; p++) if (*p == '\\') *p = '/';
        return;
    }

    /* /dev_hdd1 is the CACHE partition (cellSysCacheMount mounts it), and it
     * must be WRITABLE and separate from the disc mount: without its own root
     * the mount table below resolves /dev_hdd1 to <ppu_vfs_root>/cache/..., i.e.
     * into the read-only disc tree, so a title's first cache open fails and it
     * never creates its media threads. PS3_HDD1_ROOT selects the host dir, the
     * same convention as PS3_HDD0_ROOT. */
    static const char* hdd1_root = nullptr; static int hdd1_init = 0;
    if (!hdd1_init) { hdd1_root = ps3_env_once("PS3_HDD1_ROOT"); hdd1_init = 1; }
    if (hdd1_root && *hdd1_root && strncmp(guest, "/dev_hdd1/", 10) == 0) {
        snprintf(out, cap, "%s/%s", hdd1_root, guest + 10);
        for (char* p = out; *p; p++) if (*p == '\\') *p = '/';
        return;
    }

    /* /dev_flash is FIRMWARE, not game data — mapping it into the game root (the
     * old behaviour) makes every firmware lookup miss. YDKJ's FMOD asks for
     * /dev_flash/sys/external/flashMP3.pic and, on a miss, prints "mp3 failed to
     * load MP3 codec (are you using the correct flash?)" and then crashes.
     * Serve it from a real dev_flash tree instead ($PS3_DEV_FLASH, else RPCS3's). */
    if (strncmp(guest, "/dev_flash/", 11) == 0) {
        const char* fw = ps3_env_once("PS3_DEV_FLASH");
        if (!fw || !*fw) fw = "D:/recomp/tools/rpcs3/dev_flash";
        ps3_dev_flash_path(out, cap, fw, guest + 11);
        for (char* p = out; *p; p++) if (*p == '\\') *p = '/';
        return;
    }

    static const char* mounts[] = {
        "/dev_bdvd/", "/app_home/", "/dev_hdd0/", "/dev_hdd1/",
        "/dev_flash/", "/host_root/", "/dev_usb000/", "/dev_usb/"
    };
    for (size_t i = 0; i < sizeof(mounts)/sizeof(mounts[0]); i++) {
        size_t n = strlen(mounts[i]);
        if (strncmp(guest, mounts[i], n) == 0) { rel = guest + n; break; }
        /* Every mount above ends in '/', so a BARE device root never matched
         * its own mount: "/dev_bdvd" is not a prefix-match for "/dev_bdvd/".
         * It fell through to the strip-leading-slash case and resolved to
         * <root>/dev_bdvd, which does not exist -- so a title that opendirs or
         * stats the device to check the medium is present reads it as "no
         * disc". YDKJ does exactly that, 27 times a boot, and consequently
         * loaded none of its Scaleform UI or FMOD banks: no logos, no legal
         * screen, just a clear colour.
         *
         * libs/filesystem/cellFs.c already carries this fix (Tokyo Jungle hit
         * the same wall and retried forever); ppu_fs is the other half of the
         * split filesystem and never got it. Map the bare root to the mount
         * directory itself. */
        if (n > 1 && strncmp(guest, mounts[i], n - 1) == 0 && guest[n - 1] == '\0') {
            rel = guest + n - 1;   /* points at the NUL -> <root>/ */
            break;
        }
    }
    if (rel == guest && guest[0] == '/') rel = guest + 1;   /* strip leading '/' */
    snprintf(out, cap, "%s/%s", ppu_vfs_root, rel);
    for (char* p = out; *p; p++) if (*p == '\\') *p = '/';
    ps3_vfs_ps3game_fallback(out, cap);
}

/* ---- fd / dir handle tables ---- */
#define FS_MAX 256
static FILE* g_files[FS_MAX];
static uint8_t g_fd_usm[FS_MAX];
static char    g_fd_path[FS_MAX][192];   /* guest path per fd (diagnostics) */   /* 1 if this fd is an open .usm movie (read tracker) */
static DIR*  g_dirs[FS_MAX];
/* Last transfer direction on each fd's stream: 0 none, 1 read, 2 write.
 *
 * C allows a read after a write on one stream only once it has been flushed or
 * repositioned, and a write after a read only once it has been repositioned;
 * otherwise the result is undefined. cellFs has no such rule, so a title may
 * write and then read on one fd with nothing in between. FIOS does exactly
 * that with its HDD cache: it writes a 512-byte header into a new cache.idx
 * and reads on. On the MSVC CRT that read returned 3584 bytes of stale buffer
 * and the header never reached the file (size still 0), so the index never
 * validated and FIOS rebuilt it for good -- ICO stayed on a black screen.
 * fs_set_dir() repositions in place (SEEK_CUR 0) when the direction changes. */
static uint8_t g_fd_dir[FS_MAX];
static int fs_set_dir(int fd, FILE* f, uint8_t dir)
{
    if (g_fd_dir[fd] && g_fd_dir[fd] != dir && FS_SEEK64(f, 0, SEEK_CUR)) return -1;
    g_fd_dir[fd] = dir;
    return 0;
}
static char  g_dir_path[FS_MAX][1024];   /* host path per open dir (for readdir stat) */
#ifdef PS3_NATIVE_STRICT
static char g_dir_guest[FS_MAX][1024];
static void directory_path_safe(const char* guest,const char* host) {
    namespace fs=std::filesystem;
    fs::path root=fs::u8path(ppu_vfs_root);
    const char* variable=nullptr;
    if (!strncmp(guest,"/dev_hdd0",9) && (!guest[9] || guest[9]=='/')) variable="PS3_HDD0_ROOT";
    if (!strncmp(guest,"/dev_hdd1",9) && (!guest[9] || guest[9]=='/')) variable="PS3_HDD1_ROOT";
    if (!strncmp(guest,"/dev_flash2",11) && (!guest[11] || guest[11]=='/')) variable="PS3_FLASH2_ROOT";
    if (!strncmp(guest,"/dev_flash3",11) && (!guest[11] || guest[11]=='/')) variable="PS3_FLASH3_ROOT";
    if (variable) {
#ifdef _WIN32
        const std::wstring name(variable,variable+strlen(variable));
        const wchar_t* configured=_wgetenv(name.c_str());
        root=configured ? fs::path(configured) : fs::path();
#else
        const char* configured=getenv(variable);
        root=configured ? fs::u8path(configured) : fs::path();
#endif
    }
    std::error_code error;
    const auto canonical=root.empty() ? fs::path() : fs::canonical(root,error);
    const auto resolved=fs::weakly_canonical(fs::u8path(host),error);
    bool safe=!error && !canonical.empty();
    auto at=resolved.begin();
    for (const auto& part:canonical) {
        if (at==resolved.end() || *at++!=part) { safe=false; break; }
    }
    if (!safe) { fprintf(stderr,"[native-blocked] escaping or unavailable directory mount\n"); fflush(stderr); ps3_native_stop(); }
}
#endif

/* Guest threads open, read and close concurrently (FIOS media threads, audio
 * streamers). Allocation and release take this lock, so two opens can no longer
 * claim the same slot, and every handler reads its slot once (fd_file/fd_dir)
 * rather than re-reading a pointer another thread's close may have cleared. */
static std::mutex g_fd_lock;
/* runtime/syscalls/sys_fs.c keeps its own descriptor table, but on hardware
 * cellFs and the raw sys_fs_* calls share ONE kernel fd space. Never hand out
 * a number the other table already owns; the bridge in sys_fs.c reads an fd
 * this table owns (MLB's Bink SDK does sys_fs_read on a cellFs fd). */
#ifdef _MSC_VER
extern "C" int sys_fs_fd_active_absent(int fd) { (void)fd; return 0; }
extern "C" int sys_fs_fd_active(int fd);
#  ifdef _M_IX86
#    pragma comment(linker, "/alternatename:_sys_fs_fd_active=_sys_fs_fd_active_absent")
#  else
#    pragma comment(linker, "/alternatename:sys_fs_fd_active=sys_fs_fd_active_absent")
#  endif
#else
extern "C" __attribute__((weak)) int sys_fs_fd_active(int fd) { (void)fd; return 0; }
#endif
static bool sys_fs_owns_fd(int fd) { return sys_fs_fd_active(fd) != 0; }
static uint8_t g_fd_access[FS_MAX];
static int fd_alloc_file(FILE* f, const char* path = "", uint8_t access = 0)
{
    std::lock_guard<std::mutex> hold(g_fd_lock);
    for (int i = 3; i < FS_MAX; i++)
        if (!g_files[i] && !g_dirs[i] && !sys_fs_owns_fd(i)) {
            g_fd_dir[i] = 0;
            g_fd_access[i] = access;
            g_fd_usm[i] = strstr(path, ".usm") != nullptr;
            snprintf(g_fd_path[i], sizeof g_fd_path[i], "%s", path);
            __atomic_store_n(&g_files[i], f, __ATOMIC_RELEASE);
            return i;
        }
    return -1;
}
static int fd_alloc_dir(DIR* d,const char* path="",const char* guest="")
{
    std::lock_guard<std::mutex> hold(g_fd_lock);
    for (int i = 3; i < FS_MAX; i++)
        if (!g_files[i] && !g_dirs[i] && !sys_fs_owns_fd(i)) {
            snprintf(g_dir_path[i],sizeof g_dir_path[i],"%s",path);
#ifdef PS3_NATIVE_STRICT
            snprintf(g_dir_guest[i],sizeof g_dir_guest[i],"%s",guest);
#endif
            __atomic_store_n(&g_dirs[i], d, __ATOMIC_RELEASE);
            return i;
        }
    return -1;
}
static FILE* fd_file(int fd)
{
    return fd >= 0 && fd < FS_MAX ? __atomic_load_n(&g_files[fd], __ATOMIC_ACQUIRE) : nullptr;
}
static DIR* fd_dir(int fd)
{
    return fd >= 0 && fd < FS_MAX ? __atomic_load_n(&g_dirs[fd], __ATOMIC_ACQUIRE) : nullptr;
}
/* Bridged fd accessor for runtime/syscalls/sys_fs.c. One kernel fd space on
 * hardware: MLB's Bink SDK opens the .BIK with cellFs and then reads it with
 * sys_fs_read, which used to hit the empty sys_fs table and return EBADF. */
extern "C" FILE* ppu_cellfs_file_for_fd(int fd)
{
    return fd_file(fd);
}

#ifdef PS3_NATIVE_STRICT
static void fs_guest_count(uint32_t address, uint64_t count, unsigned width) {
    uint8_t bytes[8];
    for (unsigned i = 0; i < width; ++i) bytes[i] = (uint8_t)(count >> ((width - i - 1) * 8));
    ppu_write_coherent(address, bytes, width);
}
#endif

/* ---- handlers ---- */
static void cellFsOpen(ppu_context* ctx)
{
#ifdef PS3_NATIVE_STRICT
    if (ctx->gpr[5] > UINT32_MAX || !ctx->gpr[5] ||
        !ps3_native_guest_range_backed((uint32_t)ctx->gpr[5], 4)) {
        ctx->gpr[3] = (int64_t)CELL_FS_EFAULT; return;
    }
    if (ctx->gpr[6] || ctx->gpr[7]) {
        fprintf(stderr, "[native-blocked] filesystem open extension arguments require audit\n");
        fflush(stderr); ps3_native_stop();
    }
#endif
    char gpath[1024], hpath[1100];
    guest_strcpy(gpath, (uint32_t)ctx->gpr[3], sizeof gpath);
#ifdef PS3_NATIVE_STRICT
    if (gpath[0] != '/') { ctx->gpr[3] = (int64_t)CELL_FS_ENOENT; return; }
#endif
    uint32_t flags  = (uint32_t)ctx->gpr[4];
    uint32_t fd_ptr = (uint32_t)ctx->gpr[5];
#ifdef PS3_NATIVE_STRICT
    if (flags) {
        FILE* stream = nullptr;
        const int32_t result = ps3_native_install_open(gpath, flags, &stream);
        if (result) { ctx->gpr[3] = (int64_t)result; return; }
        const int descriptor = fd_alloc_file(stream, gpath, (uint8_t)(flags & 3));
        if (descriptor < 0) { fclose(stream); ctx->gpr[3] = (int64_t)CELL_FS_EMFILE; return; }
        fs_guest_count(fd_ptr, (uint32_t)descriptor, 4);
        fprintf(stderr, "[fs] installation open '%s' flags=0x%X -> fd %d\n", gpath, flags, descriptor);
        ctx->gpr[3] = CELL_OK; return;
    }
#endif
    host_path(hpath, sizeof hpath, gpath);

    /* NPDRM: see the note in sys_fs.c -- an EDAT is decrypted once into a cache
     * file and that is opened in its place. */
    { char dec_path[1200];
      const char* use = edat_resolve(hpath, dec_path, sizeof dec_path);
      if (use != hpath) snprintf(hpath, sizeof hpath, "%s", use); }

    /* fopen() mode strings can't express the PS3/POSIX open semantics (e.g.
     * O_WRONLY without create+truncate, or O_CREAT without O_TRUNC), so build
     * real open() flags from the access mode (low 2 bits) + the modifiers, then
     * wrap the fd in a FILE* with fdopen() (which neither creates nor truncates
     * -- that was already decided by open()). */
    int acc = flags & 0x3;
    int oflags = (acc == CELL_FS_O_RDWR)   ? O_RDWR
               : (acc == CELL_FS_O_WRONLY) ? O_WRONLY : O_RDONLY;
    if (flags & CELL_FS_O_CREAT)  oflags |= O_CREAT;
    if (flags & CELL_FS_O_TRUNC)  oflags |= O_TRUNC;
    if (flags & CELL_FS_O_APPEND) oflags |= O_APPEND;

    /* A bare device root ("/dev_bdvd") resolves to a DIRECTORY, and open() on a
     * directory fails on Windows. Real cellFsOpen answers EISDIR there, and a
     * title reads that as "the medium is mounted" -- YDKJ probes the disc this
     * way before loading its Scaleform UI and FMOD banks, so the ENOENT it got
     * instead read as "no disc" and it drew nothing but a clear colour.
     * S_IFMT/S_IFDIR rather than S_ISDIR: MSVC's CRT does not define the macro. */
    {
        fs_stat64_t _dst;
        if (FS_STAT64(hpath, &_dst) == 0 && (_dst.st_mode & S_IFMT) == S_IFDIR) {
            ctx->gpr[3] = (uint64_t)(int64_t)CELL_FS_EISDIR;
            return;
        }
    }
#if defined(_WIN32) && defined(PS3_NATIVE_STRICT)
    int hfd = _wopen(std::filesystem::u8path(hpath).c_str(), oflags | _O_BINARY | _O_NOINHERIT, _S_IREAD | _S_IWRITE);
#else
    int hfd = open(hpath, oflags | O_BINARY, 0666);
#endif
    if (hfd < 0) {
        fprintf(stderr, "[fs] open FAIL '%s' -> '%s' (flags=0x%X)\n", gpath, hpath, flags);
        ctx->gpr[3] = (uint64_t)(int64_t)CELL_FS_ENOENT; return;
    }
    const char* fmode = (acc == CELL_FS_O_RDWR)
                        ? ((flags & CELL_FS_O_APPEND) ? "ab+" : "rb+")
                        : (acc == CELL_FS_O_WRONLY)
                          ? ((flags & CELL_FS_O_APPEND) ? "ab" : "wb")
                          : "rb";
    FILE* f = fdopen(hfd, fmode);
    if (!f) {
        close(hfd);
        ctx->gpr[3] = (uint64_t)(int64_t)CELL_FS_EIO; return;
    }
    s4_overlay_open(gpath, f);
    int fd = fd_alloc_file(f, gpath);
    if (fd < 0) { fclose(f); ctx->gpr[3] = (uint64_t)(int64_t)CELL_FS_EMFILE; return; }
    if (fd_ptr) vm_write32(fd_ptr, (uint32_t)fd);
    /* FS_CALLER=1: name the guest function that opened each file. A title whose
     * streaming layer opens a file and never reads it (You Don't Know Jack's
     * movies) is diagnosed from the opener: its sibling read path is the one
     * that is not running. */
    { char who[64] = "?";
      if (ps3_env_once("FS_CALLER")) { ppu_guest_caller(who, sizeof who);
          fprintf(stderr, "[fs] open '%s' -> fd %d  (opened by %s)\n", gpath, fd, who);
          /* FS_STACK=<substr>: every open funnels through one guest wrapper, so
           * one caller level says nothing about WHICH subsystem wanted the file.
           * Dump the guest call chain for the opens that matter. */
          { const char* want = ps3_env_once("FS_STACK");
            if (want && *want && strstr(gpath, want)) ydkj_host_bt("fs-open");
          } }
      else fprintf(stderr, "[fs] open '%s' -> fd %d\n", gpath, fd); }
    if (ps3_env_once("PS3_FSLOG_BT") && strstr(gpath, ".usm")) {
        /* Resolve to GUEST functions (raw host RVAs are useless here): this tells us
         * which criMv/criFs function opened the movie, so the reader-attach path
         * (stream+0x10, never wired => movie opened but never read) can be found. */
        fprintf(stderr,"[USMBT] open '%s' -> fd %d\n", gpath, fd); fflush(stderr);
        ydkj_host_bt("usm-open");
    }
    ctx->gpr[3] = CELL_OK;
}

#ifdef PS3_NATIVE_STRICT
extern "C" void ps3_hle_call(uint32_t, ppu_context*);
extern "C" void ps3_native_fs_path_gate(ppu_context*);
extern "C" int64_t ps3_native_fs_open_syscall(ppu_context* ctx) {
    const uint64_t mode = ctx->gpr[6], arg = ctx->gpr[7];
    if (ctx->gpr[4] || mode) {
        fprintf(stderr, "[native-blocked] LV2 filesystem mutation requires audit\n");
        fflush(stderr); ps3_native_stop();
    }
    ctx->gpr[6] = arg; ctx->gpr[7] = ctx->gpr[8];
    ps3_native_fs_path_gate(ctx);
    cellFsOpen(ctx);
    ctx->gpr[6] = mode; ctx->gpr[7] = arg;
    return (int64_t)ctx->gpr[3];
}
#endif

/* cellFsSdataOpen(path, flags, fd*, arg*, size): opens a PS3 SDATA/EDAT
 * encrypted-data file and returns an fd whose reads yield the DECRYPTED
 * plaintext. LBP 1.30 stores its SPU job code modules inside patch.sdat (an
 * FSHb container, zlib-compressed C0DEC0DE modules) and opens it via this call;
 * leaving it faked (default CELL_OK, no handle) meant the container was never
 * read -> zero job modules loaded -> every SPU physics job dispatched into an
 * empty code buffer -> the loading freeze.
 *
 * Our run env's PS3_HDD0_ROOT (RPCS3 dev_hdd0) already holds patch.sdat in
 * DECRYPTED form (magic "FSHb", not "NPD"), so we just open it read-only --
 * no EDAT decryption needed. (A title supplying a still-encrypted NPD .sdat
 * would need the SDATA block cipher; not required here.) The license `arg`
 * (gpr[6]) and its size (gpr[7]) are ignored. */
static void cellFsSdataOpen(ppu_context* ctx)
{
    char gpath[1024], hpath[1100];
    guest_strcpy(gpath, (uint32_t)ctx->gpr[3], sizeof gpath);
    uint32_t fd_ptr = (uint32_t)ctx->gpr[5];
    host_path(hpath, sizeof hpath, gpath);

    /* Same NPDRM step cellFsOpen does: an encrypted container is decrypted once
     * into a cache file and that is opened in its place. This used to be a
     * second, weaker decryptor local to this function (sdata_decrypt below),
     * which handled the self-keyed SDATA form only and refused every real EDAT
     * -- so a title whose data file was EDAT rather than SDATA got "success
     * without a handle" here while the very same file opened fine through
     * cellFsOpen. One decryptor, reached from both doors. */
    { char dec_path[1200];
      const char* use = edat_resolve(hpath, dec_path, sizeof dec_path);
      if (use != hpath) snprintf(hpath, sizeof hpath, "%s", use); }

    int hfd = open(hpath, O_RDONLY | O_BINARY, 0666);
    if (hfd < 0) {
        fprintf(stderr, "[fs] SdataOpen FAIL '%s' -> '%s'\n", gpath, hpath);
        ctx->gpr[3] = (uint64_t)(int64_t)CELL_FS_ENOENT; return;
    }
    FILE* f = fdopen(hfd, "rb");
    if (!f) { close(hfd); ctx->gpr[3] = (uint64_t)(int64_t)CELL_FS_EIO; return; }
    /* If the file IS still NPD-encrypted, we can't serve it plaintext here --
     * warn loudly rather than hand back ciphertext the title will choke on.
     * Use portable fread/fseek (POSIX read()/ssize_t aren't available under the
     * exe's compiler). */
    unsigned char magic[4] = {0};
    size_t got = fread(magic, 1, 4, f);
    fseek(f, 0, SEEK_SET);
    if (got == 4 && magic[0]=='N' && magic[1]=='P' && magic[2]=='D') {
        /* NPD-encrypted SDATA: decrypt it in full and serve the plaintext from
         * an anonymous tmpfile so the title's reads see the real container. */
        fseek(f, 0, SEEK_END); long enc_sz = ftell(f); fseek(f, 0, SEEK_SET);
        uint8_t* enc = (enc_sz > 0) ? (uint8_t*)malloc((size_t)enc_sz) : nullptr;
        size_t rd = enc ? fread(enc, 1, (size_t)enc_sz, f) : 0;
        fclose(f);
        size_t dec_sz = 0;
        uint8_t* dec = (enc && rd == (size_t)enc_sz) ? sdata_decrypt(enc, rd, &dec_sz) : nullptr;
        free(enc);
        if (!dec) {
            fprintf(stderr, "[fs] SdataOpen '%s' NPD decrypt FAILED (unsupported "
                    "EDAT/needs license); returning success without a handle\n", gpath);
            ctx->gpr[3] = CELL_OK; return;   /* don't feed the title ciphertext */
        }
        char dmagic[4] = {0};
        if (dec_sz >= 4) memcpy(dmagic, dec, 4);
        FILE* tf = tmpfile();
        if (!tf || fwrite(dec, 1, dec_sz, tf) != dec_sz) {
            if (tf) fclose(tf); free(dec);
            ctx->gpr[3] = (uint64_t)(int64_t)CELL_FS_EIO; return;
        }
        free(dec);
        rewind(tf);
        int fd = fd_alloc_file(tf);
        if (fd < 0) { fclose(tf); ctx->gpr[3] = (uint64_t)(int64_t)CELL_FS_EMFILE; return; }
        if (fd_ptr) vm_write32(fd_ptr, (uint32_t)fd);
        fprintf(stderr, "[fs] SdataOpen '%s' -> fd %d (NPD decrypted, 0x%zX bytes, magic '%c%c%c%c')\n",
                gpath, fd, dec_sz,
                dmagic[0]?dmagic[0]:'?', dmagic[1]?dmagic[1]:'?',
                dmagic[2]?dmagic[2]:'?', dmagic[3]?dmagic[3]:'?');
        ctx->gpr[3] = CELL_OK;
        return;
    }
    int fd = fd_alloc_file(f);
    if (fd < 0) { fclose(f); ctx->gpr[3] = (uint64_t)(int64_t)CELL_FS_EMFILE; return; }
    if (fd_ptr) vm_write32(fd_ptr, (uint32_t)fd);
    fprintf(stderr, "[fs] SdataOpen '%s' -> fd %d (magic %c%c%c%c)\n", gpath, fd,
            magic[0]?magic[0]:'?', magic[1]?magic[1]:'?', magic[2]?magic[2]:'?', magic[3]?magic[3]:'?');
    ctx->gpr[3] = CELL_OK;
}

static void cellFsClose(ppu_context* ctx)
{
    int fd = (int)(uint32_t)ctx->gpr[3];
    if (ps3_env_once("FS_CALLER")) { char w[64]="?"; ppu_guest_caller(w,sizeof w);
        fprintf(stderr, "[fs] close fd=%d  (by %s)\n", fd, w); }
    FILE* f = nullptr;
    if (fd >= 0 && fd < FS_MAX) {
        std::lock_guard<std::mutex> hold(g_fd_lock);
        f = g_files[fd];
        if (f) {
            if (g_fd_usm[fd] && ps3_env_once("PS3_FSLOG_READS")) fprintf(stderr, "[USMRD] CLOSE usm fd=%d\n", fd);
            __atomic_store_n(&g_files[fd], (FILE*)nullptr, __ATOMIC_RELEASE);
            g_fd_usm[fd] = 0; g_fd_dir[fd] = 0;
            g_fd_access[fd] = 0;
        }
    }
    if (!f) { ctx->gpr[3] = (uint64_t)(int64_t)CELL_FS_EBADF; return; }
    ctx->gpr[3] = fclose(f) == 0 ? (uint64_t)CELL_OK : (uint64_t)(int64_t)CELL_FS_EIO;
}

/* Pre-fault a guest range so the kernel can write into it.
 *
 * The flat VM is MEM_RESERVEd and each page is committed on FIRST ACCESS by a
 * vectored exception handler. That covers CPU access from lifted code, but
 * fread/fwrite move data through the kernel, and a kernel write to a reserved
 * page does not raise a user-mode exception -- the I/O just fails, returning 0
 * with ferror set. Twisted Metal hit this on every read whose destination the
 * guest had not touched yet: read 1 of a file succeeded, read 2 into a fresh
 * page came back n=0 eof=0 err=1, and the title logged its own
 * "Short read ... Possible reasons include disc eject" and gave up.
 *
 * Touch each page read-then-write so the fault happens here, in user mode,
 * where the handler can commit it. Read-then-write rather than a plain store so
 * nothing already in the buffer is disturbed. */
static inline void fs_prefault(uint32_t buf, uint64_t len)
{
    if (!vm_base || !len) return;
    volatile uint8_t* p = (volatile uint8_t*)(vm_base + buf);
    for (uint64_t o = 0; o < len; o += 0x1000) p[o] = p[o];
    p[len - 1] = p[len - 1];
}

/* PS3_AUDIO_TRACE=1. data.cpk file bytes, content base 0x800:
 * SND_FX.CSB at 0x6800 (4656536, @UTF), SONICDL_SNG01.CPK at 0x477800
 * (100138368, CPK), SONICDL_SNG01.CSB at 0x63F7800 (3464, CRILAYLA). */
static void fs_sound_note(int fd, int64_t pos, size_t n, uint32_t lr, uint32_t dest)
{
    static int trace = -1;
    if (trace < 0) {
        const char* e = getenv("PS3_AUDIO_TRACE");
        trace = (e && *e && *e != '0') ? 1 : 0;
    }
    if (!trace || !n || fd < 0 || fd >= 64 || pos < 0) return;
    if (!strstr(g_fd_path[fd], "data.cpk")) return;
    static uint64_t fx, sng, csb, other;
    static unsigned reads;
    const uint64_t a = (uint64_t)pos, b = a + (uint64_t)n;
    auto overlap = [](uint64_t a0, uint64_t a1, uint64_t b0, uint64_t b1) -> uint64_t {
        uint64_t lo = a0 > b0 ? a0 : b0, hi = a1 < b1 ? a1 : b1;
        return hi > lo ? hi - lo : 0;
    };
    const uint64_t nfx = overlap(a, b, 0x6800ull, 0x6800ull + 4656536ull);
    const uint64_t nsng = overlap(a, b, 0x477800ull, 0x477800ull + 100138368ull);
    const uint64_t ncsb = overlap(a, b, 0x63F7800ull, 0x63F7800ull + 3464ull);
    if (!fx && nfx) fprintf(stderr, "[fs-sound] first effects read pos=0x%llX n=%zu lr=0x%08X dest=0x%08X\n", (unsigned long long)a, n, lr, dest);
    if (!sng && nsng) fprintf(stderr, "[fs-sound] first song read pos=0x%llX n=%zu lr=0x%08X dest=0x%08X\n", (unsigned long long)a, n, lr, dest);
    if (!csb && ncsb) fprintf(stderr, "[fs-sound] first cuesheet read pos=0x%llX n=%zu lr=0x%08X dest=0x%08X\n", (unsigned long long)a, n, lr, dest);
    if (nsng) {
        static uint32_t dest_lo = 0xFFFFFFFFu, dest_hi;
        static uint64_t song_mark;
        if (dest < dest_lo) dest_lo = dest;
        if (dest + (uint32_t)n > dest_hi) dest_hi = dest + (uint32_t)n;
        if (sng + nsng >= song_mark + 0x10000ull || !song_mark) {
            song_mark = sng + nsng;
            fprintf(stderr, "[fs-sound] song bytes=%llu dest=0x%08X..0x%08X last=0x%08X n=%zu pos=0x%llX\n",
                    (unsigned long long)song_mark, dest_lo, dest_hi, dest, n, (unsigned long long)a);
        }
    }
    fx += nfx; sng += nsng; csb += ncsb;
    other += (uint64_t)n - (nfx + nsng + ncsb > (uint64_t)n ? (uint64_t)n : nfx + nsng + ncsb);
    if ((++reads % 200u) == 0u || reads == 1u)
        fprintf(stderr, "[fs-sound] reads=%u fx=%llu sng=%llu csb=%llu other=%llu\n",
                reads, (unsigned long long)fx, (unsigned long long)sng,
                (unsigned long long)csb, (unsigned long long)other);
}

static void cellFsRead(ppu_context* ctx)
{
#ifdef PS3_NATIVE_STRICT
    const auto buffer = ctx->gpr[4], requested = ctx->gpr[5], count = ctx->gpr[6];
    if (buffer > UINT32_MAX || requested > UINT32_MAX || count > UINT32_MAX ||
        (requested && !ps3_native_guest_range_backed((uint32_t)buffer, (uint32_t)requested)) ||
        (count && !ps3_native_guest_range_backed((uint32_t)count, 8))) {
        ctx->gpr[3] = (int64_t)CELL_FS_EFAULT; return;
    }
    std::lock_guard<std::mutex> hold(g_fd_lock);
    const int descriptor = (int)(uint32_t)ctx->gpr[3];
    FILE* stream = fd_file(descriptor);
    if (!stream) { ctx->gpr[3] = (int64_t)CELL_FS_EBADF; return; }
    if (g_fd_access[descriptor] == 1) {
        if (count) fs_guest_count((uint32_t)count, 0, 8);
        ctx->gpr[3] = (int64_t)CELL_FS_EBADF; return;
    }
    if (fs_set_dir(descriptor, stream, 1)) { ctx->gpr[3] = (int64_t)CELL_FS_EIO; return; }
    clearerr(stream);
    const int64_t sound_pos = (int64_t)ftell(stream);
    uint8_t chunk[65536];
    uint64_t total = 0;
    while (total < requested) {
        const size_t length = (size_t)((requested - total) < sizeof chunk ? requested - total : sizeof chunk);
        size_t read = fread(chunk, 1, length, stream);
        if (sound_pos >= 0) {
            const size_t seen = s4_overlay_read(g_fd_path[descriptor], sound_pos + (int64_t)total, chunk, read, length);
            if (seen > read) { read = seen; FS_SEEK64(stream, sound_pos + (int64_t)(total + read), SEEK_SET); clearerr(stream); }   /* past the end of the file is an error on the Switch, for the seek too */
        }
        if (read) ppu_write_coherent((uint32_t)(buffer + total), chunk, (uint32_t)read);
        total += read;
        if (read < length) break;
    }
    if (count) {
        uint8_t bytes[8];
        for (unsigned i = 0; i < 8; ++i) bytes[i] = (uint8_t)(total >> (56 - i * 8));
        ppu_write_coherent((uint32_t)count, bytes, 8);
    }
    fs_sound_note(descriptor, sound_pos, (size_t)total, (uint32_t)ctx->lr, (uint32_t)buffer);
    ctx->gpr[3] = ferror(stream) ? (int64_t)CELL_FS_EIO : CELL_OK;
    return;
#endif
    int fd          = (int)(uint32_t)ctx->gpr[3];
    uint32_t buf    = (uint32_t)ctx->gpr[4];
    uint64_t nbytes = ctx->gpr[5];
    uint32_t nread_ptr = (uint32_t)ctx->gpr[6];
    FILE* f = fd_file(fd);
    if (!f) { ctx->gpr[3] = (uint64_t)(int64_t)CELL_FS_EBADF; return; }
    uint64_t raw_nbytes = ctx->gpr[5];
    long fpos_before = ftell(f);
    if (ppu_vm_size && (uint64_t)buf + nbytes > ppu_vm_size) nbytes = ppu_vm_size - buf;
    fs_prefault(buf, nbytes);
    fs_set_dir(fd, f, 1);
    vm_note_write(buf, (size_t)nbytes);   /* kernel write into guest memory */
    size_t n = fread(vm_base + buf, 1, (size_t)nbytes, f);   /* raw bytes, no swap */
    if (fd >= 0 && fd < FS_MAX) {
        const size_t seen = s4_overlay_read(g_fd_path[fd], fpos_before, vm_base + buf, n, (size_t)nbytes);
        if (seen > n) { n = seen; FS_SEEK64(f, (int64_t)fpos_before + (int64_t)n, SEEK_SET); clearerr(f); }
    }
    vm_note_write_check(n < (size_t)nbytes && ferror(f) && errno == EFAULT, "cellFsRead");
    /* PS3_FSLOG_EOF=<fd>,<bytes>: report end-of-file past <bytes> on one descriptor.
     * The intro cinematic is 28 seconds and this port renders it at a few frames
     * a second, so it cannot be watched to its end -- truncating the stream makes
     * the demuxer see EOF and the movie finish, which is what advances the title
     * to whatever follows the intro. Deliberately a testing knob, not a fix. */
    { static int efd = -2; static long elim = 0;
      if (efd == -2) { const char* e = ps3_env_once("PS3_FSLOG_EOF");
          if (e) { efd = atoi(e); const char* c = strchr(e, 44); elim = c ? atol(c + 1) : 0; }
          else efd = -1; }
      if (efd >= 0 && fd == efd && elim > 0 && fpos_before >= elim) {
          static int once = 0;
          if (!once++) fprintf(stderr, "[fs] PS3_FSLOG_EOF: fd=%d truncated at %ld bytes\n", fd, elim);
          n = 0;
      } }
    if (g_fd_usm[fd] && ps3_env_once("PS3_FSLOG_READS")) fprintf(stderr, "[USMRD] READ usm fd=%d nbytes=%llu -> %zu magic=%02X%02X%02X%02X pos=%ld lr=0x%08X\n", fd, (unsigned long long)nbytes, n, vm_base[buf], vm_base[buf+1], vm_base[buf+2], vm_base[buf+3], fpos_before, (uint32_t)ctx->lr);
    /* PS3_FSLOG_READS=<fd>: log every read on one descriptor. PS3_FSLOG caps at 20
     * lines and they are all spent before a movie ever opens, so it cannot
     * answer "is the streamer reading the .avi". */
    { static int wfd = -2;
      if (wfd == -2) { const char* e = ps3_env_once("PS3_FSLOG_READS"); wfd = e ? atoi(e) : -1; }
      if (wfd >= 0 && fd == wfd)
          fprintf(stderr, "[fsread] fd=%d want=%llu got=%zu pos=%ld\n",
                  fd, (unsigned long long)nbytes, n, fpos_before); }
    if (ps3_env_once("PS3_FSLOG")) { static int _fd=0; if(PS3_LOG_FIRST(_fd, 20)) fprintf(stderr,"[FSDBG] fd=%d raw_nbytes=0x%llX clamped=0x%llX buf=0x%08X fpos_before=%ld n=%zu eof=%d err=%d\n", fd,(unsigned long long)raw_nbytes,(unsigned long long)nbytes,buf,fpos_before,n,feof(f),ferror(f)); }
#ifdef _WIN32
    if (ps3_env_once("PS3_FSLOG") && buf==0 && raw_nbytes>0x10000) { static int _b=0; if(_b++<2){ void* fr[30]; unsigned short nn=RtlCaptureStackBackTrace(0,30,fr,0); uintptr_t mb=(uintptr_t)GetModuleHandleA(0); fprintf(stderr,"[FSBT] null-buf read caller rvas:"); for(unsigned short i=0;i<nn&&i<16;i++) fprintf(stderr," %llX",(unsigned long long)((uintptr_t)fr[i]-mb)); fprintf(stderr,"\n"); } }
#endif
    /* Per-fd totals, not just the first 50 lines. The flat cap made "this file is
     * opened and never read" unfalsifiable: reads on a later-opened fd fall off
     * the end of the log and look identical to reads that never happen.
     * FS_READ_ALL=1 logs every read; otherwise a per-fd first-read line plus a
     * periodic summary is enough to tell the two apart. */
    { static uint64_t tot=0; static int _n=0;
      static uint64_t per_fd[64]; static uint32_t cnt_fd[64];
      tot+=n;
      if (fd>=0 && fd<64) { per_fd[fd]+=n; cnt_fd[fd]++; }
      int first_for_fd = (fd>=0 && fd<64 && cnt_fd[fd]==1);
      if(PS3_LOG_FIRST(_n, 50) || first_for_fd || ps3_env_once("FS_READ_ALL"))
        fprintf(stderr,"[fs] read fd=%d nbytes=%llu -> %zu (magic=%02X%02X%02X%02X, total=%llu)%s\n",
                fd,(unsigned long long)nbytes,n,vm_base[buf],vm_base[buf+1],vm_base[buf+2],vm_base[buf+3],
                (unsigned long long)tot, first_for_fd?"  <= FIRST READ ON THIS FD":"");
      if (ps3_env_once("FS_READ_PATH") && fd>=0 && fd<64 && g_fd_path[fd][0])
          fprintf(stderr, "        from %s\n", g_fd_path[fd]);
      if ((_n % 2000)==0) { fprintf(stderr,"[fs] read summary after %d reads:",_n);
          for (int i=0;i<64;i++) if (cnt_fd[i]) fprintf(stderr," fd%d=%ux/%lluB",i,cnt_fd[i],(unsigned long long)per_fd[i]);
          fprintf(stderr,"\n"); }
      /* PS3_AUDIO_TRACE=1: bytes of data.cpk that land in the three sound
       * entries. ContentOffset is 0x6800; FileOffset is relative to it.
       * SND_FX.CSB 0xC800/4656536, SONICDL_SNG01.CPK 0x47D800/100138368,
       * SONICDL_SNG01.CSB 0x63FD800/3464. */
      { static int trace = -1;
        if (trace < 0) { const char* e = getenv("PS3_AUDIO_TRACE"); trace = (e && *e && *e != '0') ? 1 : 0; }
        if (trace && n && fd >= 0 && fd < 64 && strstr(g_fd_path[fd], "data.cpk") && fpos_before >= 0) {
            static uint64_t fx, sng, csb, other;
            static unsigned reads;
            const uint64_t pos = (uint64_t)fpos_before;
            const uint64_t endp = pos + (uint64_t)n;
            auto overlap = [](uint64_t a0, uint64_t a1, uint64_t b0, uint64_t b1) -> uint64_t {
                uint64_t lo = a0 > b0 ? a0 : b0, hi = a1 < b1 ? a1 : b1;
                return hi > lo ? hi - lo : 0;
            };
            const uint64_t nfx = overlap(pos, endp, 0xC800ull, 0xC800ull + 4656536ull);
            const uint64_t nsng = overlap(pos, endp, 0x47D800ull, 0x47D800ull + 100138368ull);
            const uint64_t ncsb = overlap(pos, endp, 0x63FD800ull, 0x63FD800ull + 3464ull);
            if (!sng && nsng)
                fprintf(stderr, "[fs-sound] first song read pos=0x%llX n=%zu lr=0x%08X\n",
                        (unsigned long long)pos, n, (unsigned)ctx->lr);
            if (!csb && ncsb)
                fprintf(stderr, "[fs-sound] first cuesheet read pos=0x%llX n=%zu lr=0x%08X\n",
                        (unsigned long long)pos, n, (unsigned)ctx->lr);
            if (!fx && nfx)
                fprintf(stderr, "[fs-sound] first effects read pos=0x%llX n=%zu lr=0x%08X\n",
                        (unsigned long long)pos, n, (unsigned)ctx->lr);
            fx += nfx; sng += nsng; csb += ncsb;
            other += (uint64_t)n - nfx - nsng - ncsb;
            if ((++reads % 500u) == 0u)
                fprintf(stderr, "[fs-sound] reads=%u fx=%llu sng=%llu csb=%llu other=%llu\n",
                        reads, (unsigned long long)fx, (unsigned long long)sng,
                        (unsigned long long)csb, (unsigned long long)other);
        } } }
    if (ps3_env_once("PS3_FSLOG_TOC") && nbytes >= 50000) {  /* data.toc read -> who parses it? */
        fprintf(stderr, "[TOC] data.toc read into buf=0x%08X n=%zu; lr=0x%08llX; guest-stack RAs:\n", buf, n, (unsigned long long)ctx->lr);
        uint32_t sp = (uint32_t)ctx->gpr[1];
        for (uint32_t i = 0; i < 128 && sp + i*4 + 4 <= ppu_vm_size; i++) {
            uint32_t a = sp + i*4; uint32_t w = (vm_base[a]<<24)|(vm_base[a+1]<<16)|(vm_base[a+2]<<8)|vm_base[a+3];
            if (w >= 0x10000u && w < 0x600000u) fprintf(stderr, "[TOC]   ra 0x%08X (@sp+0x%X)\n", w, i*4);
        }
    }
    if (nread_ptr) vm_write64(nread_ptr, n);
    ctx->gpr[3] = CELL_OK;
}

static void cellFsWrite(ppu_context* ctx)
{
#ifdef PS3_NATIVE_STRICT
    const uint64_t buffer = ctx->gpr[4], requested = ctx->gpr[5], count = ctx->gpr[6];
    if (!count || count > UINT32_MAX || !ps3_native_guest_range_backed((uint32_t)count, 8)) {
        ctx->gpr[3] = (int64_t)CELL_FS_EFAULT; return;
    }
    if (!buffer || buffer > UINT32_MAX || requested > UINT32_MAX ||
        (requested && !ps3_native_guest_range_backed((uint32_t)buffer, (uint32_t)requested))) {
        fs_guest_count((uint32_t)count, 0, 8);
        ctx->gpr[3] = (int64_t)CELL_FS_EFAULT; return;
    }
    std::lock_guard<std::mutex> hold(g_fd_lock);
    const int descriptor = (int)(uint32_t)ctx->gpr[3];
    FILE* stream = fd_file(descriptor);
    if (!stream || (requested && !g_fd_access[descriptor])) {
        fs_guest_count((uint32_t)count, 0, 8); ctx->gpr[3] = (int64_t)CELL_FS_EBADF; return;
    }
    if (fs_set_dir(descriptor, stream, 2)) {
        fs_guest_count((uint32_t)count, 0, 8); ctx->gpr[3] = (int64_t)CELL_FS_EIO; return;
    }
    ps3_native_install_charge(requested);
    clearerr(stream);
    const size_t written = requested ? fwrite(vm_base + (uint32_t)buffer, 1, (size_t)requested, stream) : 0;
    fs_guest_count((uint32_t)count, written, 8);
    ctx->gpr[3] = ferror(stream) || written != requested ? (int64_t)CELL_FS_EIO : CELL_OK;
    return;
#endif
    int fd          = (int)(uint32_t)ctx->gpr[3];
    uint32_t buf    = (uint32_t)ctx->gpr[4];
    uint64_t nbytes = ctx->gpr[5];
    uint32_t nwr_ptr = (uint32_t)ctx->gpr[6];
    FILE* f = fd_file(fd);
    if (!f) { ctx->gpr[3] = (uint64_t)(int64_t)CELL_FS_EBADF; return; }
    fs_prefault(buf, nbytes);   /* kernel READS the buffer; same reserved-page trap */
    fs_set_dir(fd, f, 2);
    clearerr(f);    /* ferror() is sticky: an old failure would look like this write's */
    size_t n = fwrite(vm_base + buf, 1, (size_t)nbytes, f);
    /* Flush here: a small write only reaches the kernel at the flush, so an
     * unflushed one always looks like it worked. */
    const int write_failed = ps3_fs_write_failed(n, nbytes, fflush(f) != 0 || ferror(f));
    /* DIAGNOSTIC (PS3_FSLOG_BT=1): dump the guest back-chain when the game logs the
     * render-config failure, to locate setScreenRenderTargetInternal & the config obj. */
    if (ps3_env_once("PS3_FSLOG_BT") && buf && nbytes > 0 && nbytes < 4096 && vm_base) {
        char tmp[256]; uint32_t nn = (uint32_t)(nbytes < 255 ? nbytes : 255);
        memcpy(tmp, vm_base + buf, nn); tmp[nn] = 0;
        if (strstr(tmp,"config") || strstr(tmp,"Config") || strstr(tmp,"Mystery") ||
            strstr(tmp,"downsample") || strstr(tmp,"RenderTarget")) {
            uint32_t sp = (uint32_t)ctx->gpr[1];
            fprintf(stderr, "[cfgbt] write \"%.60s\" lr=0x%08X sp=0x%08X\n", tmp, (uint32_t)ctx->lr, sp);
            for (int i = 0; i < 24 && sp && sp < 0x10000000u; i++) {
                uint32_t nsp; memcpy(&nsp, vm_base + sp, 4);
                nsp = ((nsp>>24)&0xFF)|((nsp>>8)&0xFF00)|((nsp<<8)&0xFF0000)|((nsp<<24)&0xFF000000);
                if (nsp <= sp || nsp >= 0x10000000u) break;
                uint32_t lr; memcpy(&lr, vm_base + nsp + 0x10, 4);
                lr = ((lr>>24)&0xFF)|((lr>>8)&0xFF00)|((lr<<8)&0xFF0000)|((lr<<24)&0xFF000000);
                fprintf(stderr, "[cfgbt]   #%d lr=0x%08X\n", i, lr);
                sp = nsp;
            }
            fflush(stderr);
        }
    }
    if (nwr_ptr) vm_write64(nwr_ptr, n);
    ctx->gpr[3] = write_failed ? (uint64_t)(int64_t)CELL_FS_EIO : CELL_OK;
}

/* cellFsFGetBlockSize(int fd, u64* sector_size, u64* block_size)
 * cellFsGetBlockSize(const char* path, u64* sector_size, u64* block_size)
 *
 * Titles ask the filesystem what granularity it wants and then size and ALIGN
 * their reads to the answer. Left unregistered, the call fell through to the
 * unresolved-NID path: the out-params were never written, so the title read
 * whatever was already in them.
 *
 * The Orange Box's chooser does exactly this. With no answer it re-seeks to
 * offset 0 and re-reads the same 64 KB of APP_CHOOSER.GRP forever -- 241,997
 * reads and 15.86 GB of I/O against a 4 MB file in one run -- because the
 * offset arithmetic it derives from the block size collapses to zero.
 *
 * Both out-params are u64 and big-endian, so they go through vm_write64.
 * PS3_FS_BLOCK_SIZE overrides the value for a title that wants a different
 * granularity. */
static void fs_report_block_size(ppu_context* ctx, uint32_t sec_ptr, uint32_t blk_ptr)
{
    static uint64_t bs = 0;
    if (!bs) {
        const char* e = ps3_env_once("PS3_FS_BLOCK_SIZE");
        bs = (e && *e) ? (uint64_t)strtoull(e, nullptr, 0) : 4096ull;
        if (!bs) bs = 4096ull;
    }
    if (sec_ptr) vm_write64(sec_ptr, bs);
    if (blk_ptr) vm_write64(blk_ptr, bs);
    ctx->gpr[3] = CELL_OK;
}

static void cellFsFGetBlockSize(ppu_context* ctx)
{
    int fd = (int)(uint32_t)ctx->gpr[3];
    if (!fd_file(fd)) {
        ctx->gpr[3] = (uint64_t)(int64_t)CELL_FS_EBADF;
        return;
    }
    fs_report_block_size(ctx, (uint32_t)ctx->gpr[4], (uint32_t)ctx->gpr[5]);
}

static void cellFsGetBlockSize(ppu_context* ctx)
{
    /* Path variant: the answer does not depend on the file, only the device,
     * and every mount we serve is backed by the same host filesystem. */
    fs_report_block_size(ctx, (uint32_t)ctx->gpr[4], (uint32_t)ctx->gpr[5]);
}

static void cellFsLseek(ppu_context* ctx)
{
#ifdef PS3_NATIVE_STRICT
    if (ctx->gpr[6] > UINT32_MAX || (ctx->gpr[6] && !ps3_native_guest_range_backed((uint32_t)ctx->gpr[6], 8))) {
        ctx->gpr[3] = (int64_t)CELL_FS_EFAULT; return;
    }
    std::lock_guard<std::mutex> hold(g_fd_lock);
#endif
    int fd        = (int)(uint32_t)ctx->gpr[3];
    int64_t off   = (int64_t)ctx->gpr[4];
    uint32_t wh   = (uint32_t)ctx->gpr[5];
    uint32_t pos_ptr = (uint32_t)ctx->gpr[6];
    FILE* f = fd_file(fd);
    if (!f) { ctx->gpr[3] = (uint64_t)(int64_t)CELL_FS_EBADF; return; }
    if (ps3_env_once("FS_CALLER")) { char w[64]="?"; ppu_guest_caller(w,sizeof w);
        fprintf(stderr, "[fs] lseek fd=%d off=%lld whence=%u  (by %s)\n", fd, (long long)off, wh, w); }
    /* An unknown whence, or a seek that would land before the start of the
     * file, is CELL_EINVAL and leaves the offset where it was. fseek failing
     * is not harmless on the MSVC CRT: it drops the stream's buffer and the
     * stream then reports the OS position, which is past the buffered data,
     * so the old position is put back explicitly. */
    if (wh > CELL_FS_SEEK_END) { ctx->gpr[3] = (uint64_t)(int64_t)CELL_FS_EINVAL; return; }
    int worigin = (wh == CELL_FS_SEEK_END) ? SEEK_END : (wh == CELL_FS_SEEK_CUR) ? SEEK_CUR : SEEK_SET;
    const int64_t before = FS_TELL64(f);
    if (worigin == SEEK_END && fd >= 0 && fd < FS_MAX) {    /* the end the game sees */
        const int64_t seen = s4_overlay_size(g_fd_path[fd], -1);
        if (seen >= 0) { off += seen; worigin = SEEK_SET; }
    }
    if (FS_SEEK64(f, off, worigin) != 0) {
        if (before >= 0) FS_SEEK64(f, before, SEEK_SET);
        ctx->gpr[3] = (uint64_t)(int64_t)CELL_FS_EINVAL; return;
    }
    int64_t p = FS_TELL64(f);
    if (pos_ptr) vm_write64(pos_ptr, (uint64_t)p);
    ctx->gpr[3] = CELL_OK;
}

/* CellFsStat is 0x34 (52) bytes, 4-byte aligned -- the s64/u64 members are
 * be_t<...,4> so there is NO 4-byte pad after gid (verified vs RPCS3:
 * CHECK_SIZE_ALIGN(CellFsStat, 52, 4)). Laying it out 8-byte-aligned (0x38,
 * pad@0x0C) shifts size/blksize +4 and overruns the struct by 4 bytes -- games
 * that embed a CellFsStat inside a larger object (e.g. Dantelion's
 * DLFileDeviceStream, stat@obj+0xD8) then have the trailing blksize clobber the
 * field right after the stat (the fd at obj+0x10c), which later fails lseek.
 * Layout: mode@0 uid@4 gid@8 atime@0x0C mtime@0x14 ctime@0x1C size@0x24 blksize@0x2C. */
static void write_stat(uint32_t sb, uint32_t mode, uint64_t size,
                       int64_t atime = 0, int64_t mtime = 0, int64_t ctime = 0, const char* guest = nullptr)
{
#ifdef PS3_NATIVE_STRICT
    uint64_t block = 0; uint32_t owner = 0;
    auto mount = [&](const char* prefix) {
        size_t n = strlen(prefix); return guest && !strncmp(guest, prefix, n) && (!guest[n] || guest[n] == '/');
    };
    // Guest mount geometry, independent of the host volume's capacity.
    if (mount("/dev_bdvd") || mount("/app_home")) { block = 2048; owner = UINT32_MAX; mode &= ~0222u; }
    else if (mount("/dev_hdd0")) block = 4096;
    else if (mount("/dev_hdd1")) { block = 32768; owner = UINT32_MAX; }
    else { fprintf(stderr, "[native-blocked] stat mount geometry requires audit\n"); fflush(stderr); ps3_native_stop(); }
    uint8_t bytes[52];
    auto put32 = [&](unsigned offset, uint32_t value) {
        for (unsigned i = 0; i < 4; ++i) bytes[offset + i] = (uint8_t)(value >> (24 - i * 8));
    };
    auto put64 = [&](unsigned offset, uint64_t value) { put32(offset, (uint32_t)(value >> 32)); put32(offset + 4, (uint32_t)value); };
    put32(0, mode); put32(4, owner); put32(8, owner);
    put64(12, (uint64_t)atime); put64(20, (uint64_t)mtime); put64(28, (uint64_t)ctime);
    put64(36, size); put64(44, block);
    ppu_write_coherent(sb, bytes, sizeof bytes);
    return;
#endif
    vm_write32(sb + 0x00, mode);
    vm_write32(sb + 0x04, 0);            /* uid */
    vm_write32(sb + 0x08, 0);            /* gid */
    vm_write64(sb + 0x0C, (uint64_t)atime);   /* seconds since the epoch */
    vm_write64(sb + 0x14, (uint64_t)mtime);
    vm_write64(sb + 0x1C, (uint64_t)ctime);
    vm_write64(sb + 0x24, size);         /* size */
    vm_write64(sb + 0x2C, 0x200);        /* blksize */
}

static void cellFsStat(ppu_context* ctx)
{
#ifdef PS3_NATIVE_STRICT
    if (ctx->gpr[4] > UINT32_MAX || !ctx->gpr[4] || !ps3_native_guest_range_backed((uint32_t)ctx->gpr[4], 52)) {
        ctx->gpr[3] = (uint64_t)(int64_t)CELL_FS_EFAULT; return;
    }
#endif
    char gpath[1024], hpath[1100];
    guest_strcpy(gpath, (uint32_t)ctx->gpr[3], sizeof gpath);
#ifdef PS3_NATIVE_STRICT
    if (gpath[0] != '/') { ctx->gpr[3] = (int64_t)CELL_FS_ENOENT; return; }
#endif
    uint32_t sb = (uint32_t)ctx->gpr[4];
    host_path(hpath, sizeof hpath, gpath);
    fs_stat64_t st;
    if (FS_STAT64(hpath, &st) != 0) {
        if (ps3_env_once("PS3_FSLOG")) fprintf(stderr, "[fs] stat '%s' -> ENOENT\n", gpath);
        ctx->gpr[3] = (uint64_t)(int64_t)CELL_FS_ENOENT; return;
    }
    st.st_size = s4_overlay_stat(gpath, hpath, st.st_size);
    if (ps3_env_once("PS3_FSLOG")) fprintf(stderr, "[fs] stat '%s' -> OK (size=%lld)\n", gpath, (long long)st.st_size);
    uint32_t mode = (st.st_mode & S_IFDIR) ? (CELL_FS_S_IFDIR | 0x1FF)
                                           : (CELL_FS_S_IFREG | 0x1B6);
    /* The file's own times; they used to be written as 0 (1970), and a title
     * that lists a directory and shows or compares file dates saw all of them
     * equal. */
    if (sb) write_stat(sb, mode, (uint64_t)st.st_size,
                       (int64_t)st.st_atime, (int64_t)st.st_mtime, (int64_t)st.st_ctime, gpath);
    if (ps3_env_once("PS3_FSLOG") && strstr(gpath,".toc")) fprintf(stderr,"[FSDBG] cellFsStat('%s') -> size=0x%llX\n",gpath,(unsigned long long)st.st_size);
    ctx->gpr[3] = CELL_OK;
}

static void cellFsFstat(ppu_context* ctx)
{
#ifdef PS3_NATIVE_STRICT
    const int handle = (int)(uint32_t)ctx->gpr[3];
    std::lock_guard<std::mutex> hold(g_fd_lock);
    FILE* stream = fd_file(handle);
    if (!stream) { ctx->gpr[3] = (uint64_t)(int64_t)CELL_FS_EBADF; return; }
    if (ctx->gpr[4] > UINT32_MAX || !ctx->gpr[4] || !ps3_native_guest_range_backed((uint32_t)ctx->gpr[4], 52)) {
        ctx->gpr[3] = (uint64_t)(int64_t)CELL_FS_EFAULT; return;
    }
    fs_stat64_t info;
#ifdef _WIN32
    const int result = _fstat64(_fileno(stream), &info);
#else
    const int result = fstat(fileno(stream), &info);
#endif
    if (result || info.st_size < 0) { ctx->gpr[3] = (uint64_t)(int64_t)CELL_FS_EIO; return; }
    write_stat((uint32_t)ctx->gpr[4], CELL_FS_S_IFREG | 0666, (uint64_t)s4_overlay_size(g_fd_path[handle], info.st_size),
               info.st_atime, info.st_mtime, info.st_ctime, g_fd_path[handle]);
    ctx->gpr[3] = CELL_OK; return;
#endif
    int fd      = (int)(uint32_t)ctx->gpr[3];
    uint32_t sb = (uint32_t)ctx->gpr[4];
    FILE* f = fd_file(fd);
    if (!f) { ctx->gpr[3] = (uint64_t)(int64_t)CELL_FS_EBADF; return; }
    if (ps3_env_once("FS_CALLER")) { char w[64]="?"; ppu_guest_caller(w,sizeof w);
        fprintf(stderr, "[fs] fstat fd=%d  (by %s)\n", fd, w); }
    int64_t cur = FS_TELL64(f);
    FS_SEEK64(f, 0, SEEK_END);
    int64_t sz = FS_TELL64(f);
    FS_SEEK64(f, cur, SEEK_SET);
    if (fd >= 0 && fd < FS_MAX) sz = s4_overlay_size(g_fd_path[fd], sz);
    /* FS_FSTAT_CAP=<bytes>: DIAGNOSTIC. Report a smaller size than the file
     * has. You Don't Know Jack reads a 100 KB archive whole but only probes
     * (open/fstat/close) its 500 KB and 2.4 MB ones; if that branch is driven
     * by the size it just asked for, capping it makes the title take the read
     * path. Answers whether the split is size-based -- nothing more. */
    { const char* cap = ps3_env_once("FS_FSTAT_CAP");
      const char* only = ps3_env_once("FS_FSTAT_CAP_PATH");
      if (cap && only && *only && !(g_fd_path[fd][0] && strstr(g_fd_path[fd], only))) cap = 0;
      if (cap) { long long c = strtoll(cap, 0, 0);
          if (c > 0 && sz > c) {
              fprintf(stderr, "[fs] fstat fd=%d size %lld -> capped %lld (FS_FSTAT_CAP)\n", fd, (long long)sz, c);
              sz = c; } } }
    if (sb) {
        /* Times only from the host: the size above also counts unflushed writes. */
        fs_stat64_t fst;   /* 64-bit: a 32-bit fstat fails on a file past 2 GiB */
#ifdef _WIN32
        const int have_t = _fstat64(_fileno(f), &fst) == 0;
#else
        const int have_t = fstat(fileno(f), &fst) == 0;
#endif
        write_stat(sb, CELL_FS_S_IFREG | 0x1B6, (uint64_t)sz,
                   have_t ? (int64_t)fst.st_atime : 0, have_t ? (int64_t)fst.st_mtime : 0,
                   have_t ? (int64_t)fst.st_ctime : 0);
    }
    if (ps3_env_once("PS3_FSLOG")) { static int _n=0; if(PS3_LOG_FIRST(_n, 12)) fprintf(stderr,"[FSDBG] cellFsFstat(fd=%d) -> size=0x%llX\n",fd,(unsigned long long)sz); }
    ctx->gpr[3] = CELL_OK;
}

static void cellFsOpendir(ppu_context* ctx)
{
#ifdef PS3_NATIVE_STRICT
    ps3_native_fs_path_gate(ctx);
    if (!ctx->gpr[4] || ctx->gpr[4]>UINT32_MAX || !ps3_native_guest_range_backed((uint32_t)ctx->gpr[4],4)) {
        ctx->gpr[3]=(int64_t)CELL_FS_EFAULT; return;
    }
#endif
    char gpath[1024], hpath[1100];
    guest_strcpy(gpath, (uint32_t)ctx->gpr[3], sizeof gpath);
#ifdef PS3_NATIVE_STRICT
    if (gpath[0]!='/') { ctx->gpr[3]=(int64_t)CELL_FS_ENOENT; return; }
#endif
    uint32_t fd_ptr = (uint32_t)ctx->gpr[4];
    host_path(hpath, sizeof hpath, gpath);
#ifdef PS3_NATIVE_STRICT
    directory_path_safe(gpath,hpath);
    if (strlen(hpath)>=sizeof g_dir_path[0]) {
        fprintf(stderr,"[native-blocked] directory path exceeds descriptor storage\n"); fflush(stderr); ps3_native_stop();
    }
#endif
    DIR* d = opendir(hpath);
    if (ps3_env_once("PS3_FSLOG")) fprintf(stderr, "[fs] opendir '%s' -> %s\n", gpath, d ? "OK" : "ENOENT");
    if (!d) {
        const int32_t error=errno==ENOENT ? CELL_FS_ENOENT : errno==EACCES ? (int32_t)CELL_EACCES :
            errno==ENOTDIR ? (int32_t)CELL_ENOTDIR : errno==ENOMEM ? (int32_t)CELL_ENOMEM :
            errno==EMFILE ? CELL_FS_EMFILE : errno==ENAMETOOLONG ? (int32_t)CELL_ENAMETOOLONG : CELL_FS_EIO;
        ctx->gpr[3]=(int64_t)error; return;
    }
    int fd = fd_alloc_dir(d,hpath,gpath);
    if (fd < 0) { closedir(d); ctx->gpr[3] = (uint64_t)(int64_t)CELL_FS_EMFILE; return; }
#ifdef PS3_NATIVE_STRICT
    fs_guest_count(fd_ptr,(uint32_t)fd,4);
#else
    if (fd_ptr) vm_write32(fd_ptr, (uint32_t)fd);
#endif
    ctx->gpr[3] = CELL_OK;
}

/* CellFsDirent: d_type(1) d_namlen(1) d_name[256]; total 0x102. */
static void cellFsReaddir(ppu_context* ctx)
{
#ifdef PS3_NATIVE_STRICT
    // Retail 4.93 0x29F47C..0x29F624 requires both outputs and copies 258+8 bytes.
    if (!ctx->gpr[4] || ctx->gpr[4]>UINT32_MAX || !ps3_native_guest_range_backed((uint32_t)ctx->gpr[4],258) ||
        !ctx->gpr[5] || ctx->gpr[5]>UINT32_MAX || !ps3_native_guest_range_backed((uint32_t)ctx->gpr[5],8)) {
        ctx->gpr[3]=(int64_t)CELL_FS_EFAULT; return;
    }
    std::lock_guard<std::mutex> hold(g_fd_lock);
#endif
    int fd          = (int)(uint32_t)ctx->gpr[3];
    uint32_t dirent = (uint32_t)ctx->gpr[4];
    uint32_t nread_ptr = (uint32_t)ctx->gpr[5];
    DIR* d = fd_dir(fd);
    if (!d) { ctx->gpr[3] = (uint64_t)(int64_t)CELL_FS_EBADF; return; }
    errno=0;
    struct dirent* e = readdir(d);
#ifdef PS3_NATIVE_STRICT
    if (!e) {
        if (errno) { ctx->gpr[3]=(int64_t)CELL_FS_EIO; return; }
        fs_guest_count(nread_ptr,0,8); ctx->gpr[3]=CELL_OK; return;
    }
    const size_t length=strlen(e->d_name);
    if (length>255) { ctx->gpr[3]=(int64_t)(int32_t)CELL_ENAMETOOLONG; return; }
    fs_stat64_t info;
    const auto entry=std::filesystem::u8path(g_dir_path[fd])/std::filesystem::u8path(e->d_name);
    directory_path_safe(g_dir_guest[fd],g_dir_path[fd]);
    std::error_code status_error;
    if (std::filesystem::is_symlink(std::filesystem::symlink_status(entry,status_error))) {
        fprintf(stderr,"[native-blocked] directory entry symlink semantics require audit\n"); fflush(stderr); ps3_native_stop();
    }
    const auto text=entry.u8string();
    if (FS_STAT64((const char*)text.c_str(),&info)) { ctx->gpr[3]=(int64_t)CELL_FS_EIO; return; }
    uint8_t bytes[258]{};
    bytes[0]=(info.st_mode&S_IFDIR) ? CELL_FS_TYPE_DIR : CELL_FS_TYPE_REG;
    bytes[1]=(uint8_t)length; memcpy(bytes+2,e->d_name,length);
    ppu_write_coherent(dirent,bytes,sizeof bytes); fs_guest_count(nread_ptr,sizeof bytes,8);
    ctx->gpr[3]=CELL_OK; return;
#endif
    if (!e) { if (nread_ptr) vm_write64(nread_ptr, 0); ctx->gpr[3] = CELL_OK; return; }
    char full[1300]; struct stat st;
    snprintf(full, sizeof full, "%s/%s", g_dir_path[fd], e->d_name);
    /* "." and ".." are always directories: a title that walks a tree skips the
     * dot entries by type and name, and one typed as a file would be handed
     * to its file handler. Not left to stat("<dir>//.") resolving. */
    const int dot = e->d_name[0] == '.' && (!e->d_name[1] || (e->d_name[1] == '.' && !e->d_name[2]));
    uint8_t type = (dot || (stat(full, &st) == 0 && (st.st_mode & S_IFDIR)))
                   ? CELL_FS_TYPE_DIR : CELL_FS_TYPE_REG;
    size_t nl = strlen(e->d_name); if (nl > 255) nl = 255;
    vm_base[dirent + 0] = type;
    vm_base[dirent + 1] = (uint8_t)nl;
    for (size_t i = 0; i < nl; i++) vm_base[dirent + 2 + i] = (uint8_t)e->d_name[i];
    vm_base[dirent + 2 + nl] = 0;
    if (nread_ptr) vm_write64(nread_ptr, 0x102);
    ctx->gpr[3] = CELL_OK;
}

/* CellFsDirectoryEntry is a 52-byte stat followed by a 258-byte dirent,
 * rounded to four-byte alignment: 312 bytes. entries_size is bytes, while
 * data_count is a big-endian u32 count of complete entries. The stream is
 * shared with cellFsReaddir and cellFsClosedir. */
static void cellFsGetDirectoryEntries(ppu_context* ctx)
{
    const uint32_t fd = (uint32_t)ctx->gpr[3];
    const uint32_t entries = (uint32_t)ctx->gpr[4];
    const uint32_t bytes = (uint32_t)ctx->gpr[5];
    const uint32_t count_ptr = (uint32_t)ctx->gpr[6];
    const uint64_t limit = ppu_vm_size ? ppu_vm_size : 0x100000000ull;
    if (!entries || !count_ptr || uint64_t(entries) + bytes > limit ||
        uint64_t(count_ptr) + 4 > limit) {
        ctx->gpr[3] = 0x8001000Du; // CELL_EFAULT
        return;
    }
    DIR* d = fd < 3 ? nullptr : fd_dir(fd);
    if (!d) {
        ctx->gpr[3] = 0x8001002Au; // CELL_EBADF
        return;
    }
    uint32_t count = 0;
    ctx->gpr[3] = CELL_OK;
    for (; count < bytes / 312; ++count) {
        errno = 0;
        struct dirent* entry = readdir(d);
        if (!entry) {
            if (errno) ctx->gpr[3] = 0x8001002Bu; // CELL_EIO
            break;
        }
        char path[1300];
        snprintf(path, sizeof path, "%s/%s", g_dir_path[fd], entry->d_name);
        struct stat st;
        if (stat(path, &st) != 0) {
            ctx->gpr[3] = 0x8001002Bu; // entry disappeared or cannot be inspected
            break;
        }
        uint32_t out = entries + count * 312;
        memset(vm_base + out, 0, 312);
        bool directory = (st.st_mode & S_IFDIR) != 0;
        write_stat(out, (directory ? CELL_FS_S_IFDIR : CELL_FS_S_IFREG) |
                        (uint32_t(st.st_mode) & 0777), uint64_t(st.st_size));
        vm_write64(out + 0x0C, uint64_t(st.st_atime));
        vm_write64(out + 0x14, uint64_t(st.st_mtime));
        vm_write64(out + 0x1C, uint64_t(st.st_ctime));
        size_t length = strlen(entry->d_name);
        if (length > 255) length = 255;
        vm_base[out + 52] = directory ? CELL_FS_TYPE_DIR : CELL_FS_TYPE_REG;
        vm_base[out + 53] = uint8_t(length);
        memcpy(vm_base + out + 54, entry->d_name, length);
    }
    vm_write32(count_ptr, count);
}

static void cellFsClosedir(ppu_context* ctx)
{
    int fd = (int)(uint32_t)ctx->gpr[3];
    DIR* d = nullptr;
    if (fd >= 0 && fd < FS_MAX) {
        std::lock_guard<std::mutex> hold(g_fd_lock);
        d = g_dirs[fd];
#ifdef PS3_NATIVE_STRICT
        if (!d) { ctx->gpr[3]=(int64_t)CELL_FS_EBADF; return; }
#endif
        __atomic_store_n(&g_dirs[fd], (DIR*)nullptr, __ATOMIC_RELEASE);
    }
#ifdef PS3_NATIVE_STRICT
    if (!d) { ctx->gpr[3]=(int64_t)CELL_FS_EBADF; return; }
#endif
    if (d) closedir(d);
    ctx->gpr[3] = CELL_OK;
}

#ifdef _WIN32
#include <direct.h>
#define HOST_MKDIR(p) _mkdir(p)
#else
#define HOST_MKDIR(p) mkdir((p), 0777)
#endif

/* Create `path` and any missing parent dirs on the host. Returns 0 on
 * success or if the directory already exists. */
static int host_mkdir_p(const char* path)
{
    char tmp[1100];
    snprintf(tmp, sizeof tmp, "%s", path);
    size_t len = strlen(tmp);
    while (len > 1 && (tmp[len-1] == '/' || tmp[len-1] == '\\')) tmp[--len] = 0;
    for (char* p = tmp + 1; *p; p++) {
        if (*p == '/' || *p == '\\') { char c = *p; *p = 0; HOST_MKDIR(tmp); *p = c; }
    }
    int r = HOST_MKDIR(tmp);
    if (r != 0) { struct stat st; if (stat(tmp, &st) == 0 && (st.st_mode & S_IFDIR)) r = 0; }
    return r;
}

/* cellFsMkdir(path, mode): create the guest directory on the host. A no-op stub
 * here silently breaks games that create then poll a dir (e.g. LBP's boot waits
 * for /dev_hdd0/game/<title>/USRDIR to appear). Create parents too. */
static void cellFsMkdir(ppu_context* ctx)
{
    char gpath[1024], hpath[1100];
    guest_strcpy(gpath, (uint32_t)ctx->gpr[3], sizeof gpath);
    host_path(hpath, sizeof hpath, gpath);
    int r = host_mkdir_p(hpath);
    if (ps3_env_once("PS3_FSLOG")) fprintf(stderr, "[fs] mkdir '%s' -> '%s' (%s)\n", gpath, hpath, r == 0 ? "OK" : "FAIL");
    ctx->gpr[3] = CELL_OK;   /* existing dir is benign for boot */
}
static void cellFsRmdir(ppu_context* ctx)  { ctx->gpr[3] = CELL_OK; }
static void cellFsUnlink(ppu_context* ctx)
{
    const uint32_t address = (uint32_t)ctx->gpr[3];
    if (!address) { ctx->gpr[3] = (uint64_t)(int64_t)(int32_t)CELL_EINVAL; return; }
    if (ppu_vm_size && address >= ppu_vm_size) {
        ctx->gpr[3] = (uint64_t)(int64_t)(int32_t)CELL_EFAULT; return;
    }
    char guest[1024], host[1100];
    guest_strcpy(guest, address, sizeof guest);
    host_path(host, sizeof host, guest);
#ifdef _WIN32
    const int result = _unlink(host);
#else
    const int result = unlink(host);
#endif
    uint32_t error = CELL_OK;
    if (result != 0) {
        switch (errno) {
        case ENOENT:  error = CELL_ENOENT; break;
        case ENOTDIR: error = CELL_ENOTDIR; break;
        case EACCES:  error = CELL_EACCES; break;
        case EPERM:   error = CELL_EPERM; break;
        case EBUSY:   error = CELL_EBUSY; break;
        case EISDIR:  error = CELL_EISDIR; break;
        default:      error = CELL_EIO; break;
        }
    }
    ctx->gpr[3] = (uint64_t)(int64_t)(int32_t)error;
}
static void cellFsFsync(ppu_context* ctx)
{
#ifdef PS3_NATIVE_STRICT
    std::lock_guard<std::mutex> hold(g_fd_lock);
    const int descriptor = (int)(uint32_t)ctx->gpr[3];
    FILE* stream = fd_file(descriptor);
    if (!stream || !g_fd_access[descriptor]) { ctx->gpr[3] = (int64_t)CELL_FS_EBADF; return; }
    int result = fflush(stream);
    if (!result) {
#ifdef _WIN32
        result = _commit(_fileno(stream));
#else
        do { result = fsync(fileno(stream)); } while (result && errno == EINTR);
#endif
    }
    ctx->gpr[3] = result ? (int64_t)CELL_FS_EIO : CELL_OK;
    return;
#endif
    int fd = (int)(uint32_t)ctx->gpr[3];
    if (FILE* f = fd_file(fd)) fflush(f);
    ctx->gpr[3] = CELL_OK;
}
/* (fd, u64 size). The libs/filesystem version looks fds up in its own table,
 * which cellFsOpen here never fills, so it always returned EBADF. */
static void cellFsFtruncate(ppu_context* ctx)
{
    FILE* f = fd_file((int)(uint32_t)ctx->gpr[3]);
    if (!f) { ctx->gpr[3] = (uint64_t)(int64_t)CELL_FS_EBADF; return; }
    fflush(f);
#ifdef _WIN32
    int rc = _chsize_s(_fileno(f), (long long)ctx->gpr[4]);
#else
    int rc = ftruncate(fileno(f), (off_t)ctx->gpr[4]);
#endif
    if (ps3_env_once("PS3_FSLOG")) fprintf(stderr, "[FSDBG] cellFsFtruncate(fd=%d, size=0x%llX) -> %d\n",
                                     (int)(uint32_t)ctx->gpr[3], (unsigned long long)ctx->gpr[4], rc);
    ctx->gpr[3] = rc == 0 ? CELL_OK : (uint64_t)(int64_t)CELL_FS_EIO;
}
/* Grow an existing host file to `size` bytes without writing the new space.
 * SetEndOfFile (Windows) and truncate (POSIX) move the end of file, and the
 * filesystem reads the gap back as zeroes. The CRT's _chsize_s writes those
 * zeroes itself: about 5 s for a 1.75 GB file, which is what one title asks
 * for. Returns 0 when the file is now at least `size` long (a longer file is
 * left alone), 1 when there is no such file, -1 when it cannot be grown. */
static int host_grow_file(const char* path, uint64_t size)
{
    fs_stat64_t st;
    if (FS_STAT64(path, &st) != 0) return 1;
    if ((uint64_t)st.st_size >= size) return 0;
#ifdef _WIN32
    HANDLE h = CreateFileA(path, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return -1;
    LARGE_INTEGER end;
    end.QuadPart = (LONGLONG)size;
    const BOOL ok = SetFilePointerEx(h, end, NULL, FILE_BEGIN) && SetEndOfFile(h);
    CloseHandle(h);
    return ok ? 0 : -1;
#else
    return truncate(path, (off_t)size) == 0 ? 0 : -1;
#endif
}

/* cellFsAllocateFileAreaWithoutZeroFill(path, u64 size): reserve `size` bytes
 * for the file without clearing them, so that afterwards the file is that long.
 *
 * Accepting the call and doing nothing left the file at whatever length its
 * writes had reached, and a title that checks the length when it next opens
 * the file finds it short. Red Dead Redemption sizes its disk cache this way
 * (cache.dat under /dev_hdd1, 0x6FE02000 bytes), reads the size back on the
 * next boot, and rebuilt the whole cache on every boot ("Cache file is wrong
 * size").
 *
 * This allocates; it never shrinks, and a file already long enough costs one
 * stat (LBP calls it repeatedly while it warms its cache). A missing file keeps
 * the previous answer, CELL_OK with nothing created. */
static void cellFsAllocateFileAreaWithoutZeroFill(ppu_context* ctx)
{
    char gpath[1024], hpath[1100];
    guest_strcpy(gpath, (uint32_t)ctx->gpr[3], sizeof gpath);
    host_path(hpath, sizeof hpath, gpath);
    const uint64_t size = ctx->gpr[4];
    const int rc = host_grow_file(hpath, size);
    if (ps3_env_once("PS3_FSLOG"))
        fprintf(stderr, "[fs] AllocateFileAreaWithoutZeroFill '%s' -> '%s' size=0x%llX (%s)\n",
                gpath, hpath, (unsigned long long)size,
                rc == 0 ? "OK" : rc > 0 ? "no such file" : "FAIL");
    ctx->gpr[3] = rc < 0 ? (uint64_t)(int64_t)CELL_FS_EIO : CELL_OK;
}

/* Free space for (path, u32* block_size, u64* free_block_count). Unregistered,
 * the call took the unresolved-NID path: CELL_OK with both out-params left as
 * unwritten, so a title sizing a cache read whatever was there. Report a
 * 4 KiB block and 32 GiB free: enough for any cache, and the same on every host. */
static void cellFsGetFreeSize(ppu_context* ctx)
{
    uint32_t bs = (uint32_t)ctx->gpr[4], fb = (uint32_t)ctx->gpr[5];
    if (bs) vm_write32(bs, 4096);
    if (fb) vm_write64(fb, (32ULL << 30) / 4096);
    ctx->gpr[3] = CELL_OK;
}
static void cellFsChmod(ppu_context* ctx) { ctx->gpr[3] = CELL_OK; }   /* host ignores PS3 mode bits */
static void cellFsUtime(ppu_context* ctx) { ctx->gpr[3] = CELL_OK; }   /* timestamps are not modelled */
/* SDATA opened from an already-open fd is not implemented: fail visibly rather
 * than return CELL_OK with *sdata_fd never written. */
static void cellFsSdataOpenByFd(ppu_context* ctx)
{
    static int n;
    if (PS3_LOG_FIRST(n, 4)) fprintf(stderr, "[fs] cellFsSdataOpenByFd(fd=%d) not implemented -> CELL_ENOSYS\n",
                         (int)(uint32_t)ctx->gpr[3]);
    ctx->gpr[3] = (uint64_t)(int64_t)CELL_FS_ENOSYS;
}

/* ---- cellFs AIO -----------------------------------------------------------
 *
 * Scott Pilgrim loads everything through cellFsAioRead: it opens gamedata.fat
 * with cellFsOpen and then never calls cellFsRead again. With the AIO NIDs
 * unresolved, its loader thread submitted requests that nothing ever completed
 * and the whole boot parked -- one open, no reads, and the main thread spinning.
 *
 * CellFsAio, big-endian, 0x28 bytes:
 *   0x00 u32 fd    0x08 u64 offset    0x10 u32 buf    0x18 u64 size    0x20 u64 user_data
 *
 * The completion callback is (CellFsAio* aio, s32 error, s32 id, u64 size).
 *
 * ponytail: the read runs synchronously and the callback fires before the
 * submit call returns. A title that submits, THEN arms the thing the callback
 * signals, would miss it -- move completion to a worker thread if one shows up.
 */
#ifdef _WIN32
#  define HOST_FSEEK64(f,off) _fseeki64((f), (__int64)(off), SEEK_SET)
#  define HOST_FTELL64(f)     _ftelli64(f)
#  define HOST_LOCKFILE(f)    _lock_file(f)
#  define HOST_UNLOCKFILE(f)  _unlock_file(f)
#else
#  define HOST_FSEEK64(f,off) fseeko((f), (off_t)(off), SEEK_SET)
#  define HOST_FTELL64(f)     ftello(f)
#  define HOST_LOCKFILE(f)    flockfile(f)
#  define HOST_UNLOCKFILE(f)  funlockfile(f)
#endif

static uint32_t guest_be32(uint32_t a)
{
    if (ppu_vm_size && (uint64_t)a + 4 > ppu_vm_size) return 0;
    return ((uint32_t)vm_base[a] << 24) | ((uint32_t)vm_base[a+1] << 16) |
           ((uint32_t)vm_base[a+2] << 8) | (uint32_t)vm_base[a+3];
}
static uint64_t guest_be64(uint32_t a)
{
    return ((uint64_t)guest_be32(a) << 32) | guest_be32(a + 4);
}

static void cellFsAioInit(ppu_context* ctx)   { ctx->gpr[3] = CELL_OK; }
static void cellFsAioFinish(ppu_context* ctx) { ctx->gpr[3] = CELL_OK; }
/* Nothing is ever outstanding, so a cancel has nothing to find. Real cellFs
 * answers CELL_FS_ENOENT for an unknown id and callers treat that as "already
 * done", which is exactly true here. */
static void cellFsAioCancel(ppu_context* ctx) { ctx->gpr[3] = CELL_OK; }

/* One id space for reads and writes: the completion callback and
 * cellFsAioCancel tell requests apart by id alone, and with a counter each a
 * read and a write in flight together could both be id 1. */
static std::atomic<int32_t> s_aio_next_id{1};

static void fs_aio_submit(ppu_context* ctx, bool write)
{
    uint32_t aio    = (uint32_t)ctx->gpr[3];
    uint32_t id_ptr = (uint32_t)ctx->gpr[4];
    uint32_t cb_opd = (uint32_t)ctx->gpr[5];

    int      fd     = (int)guest_be32(aio + 0x00);
    uint64_t offset = guest_be64(aio + 0x08);
    uint32_t buf    = guest_be32(aio + 0x10);
    uint64_t size   = guest_be64(aio + 0x18);

    int32_t id = s_aio_next_id++;
    if (id_ptr) vm_write32(id_ptr, (uint32_t)id);

    size_t n = 0;
    int32_t err = CELL_FS_ENOENT;
    if (FILE* f = fd_file(fd)) {
        if (ppu_vm_size && (uint64_t)buf + size > ppu_vm_size) size = ppu_vm_size - buf;
        fs_prefault(buf, size);   /* a read fills it, a write makes the kernel read it: both trap on reserved pages */
        /* AIO transfers are absolute: they must not move the fd's own
         * position, and the guest issues them from several threads at once
         * (FIOS media threads, audio streamers) on the same fd as its plain
         * reads. A bare seek + read on the shared FILE* did both: another
         * thread's seek could land between the two, and the next cellFsRead
         * continued from wherever the AIO stopped. Hold the stream lock across
         * seek, transfer and the seek back (stdio's own calls take the same
         * lock). */
        HOST_LOCKFILE(f);
        const int64_t pos = (int64_t)HOST_FTELL64(f);
        if (HOST_FSEEK64(f, offset) == 0) {
            if (!write) vm_note_write(buf, (size_t)size);   /* kernel write into guest memory */
            n = write ? fwrite(vm_base + buf, 1, (size_t)size, f)
                      : fread(vm_base + buf, 1, (size_t)size, f);
            if (!write) vm_note_write_check(n < (size_t)size && ferror(f) && errno == EFAULT, "cellFs aio read");
            if (!write && fd >= 0 && fd < FS_MAX) n = s4_overlay_read(g_fd_path[fd], (int64_t)offset, vm_base + buf, n, (size_t)size);
        }
        if (write) fflush(f);
        if (pos >= 0) HOST_FSEEK64(f, pos);
        HOST_UNLOCKFILE(f);
        err = (!write || n == size) ? CELL_OK : CELL_FS_EIO;
        if (!write) fs_sound_note(fd, (int64_t)offset, n, (uint32_t)ctx->lr, buf);
    }
    if (ps3_env_once("PS3_FSLOG"))
        fprintf(stderr, "[fs] aio %s id=%d fd=%d off=%llu size=%llu -> %zu\n", write ? "write" : "read",
                id, fd, (unsigned long long)offset, (unsigned long long)size, n);

    ctx->gpr[3] = CELL_OK;
    if (cb_opd) ps3_invoke_guest(cb_opd, aio, (uint64_t)(int64_t)err,
                                 (uint64_t)(int64_t)id, (uint64_t)n, 0, 0, 0, 0);
}

static void cellFsAioRead(ppu_context* ctx) { fs_aio_submit(ctx, false); }

/* MLB The Show 16 copies files into its /dev_hdd1 cache in 64 KB chunks, each
 * written with cellFsAioWrite, and polls a status word its completion callback
 * sets. With the NID unresolved the submit "succeeded", nothing was written, the
 * callback never ran, and the boot parked on the first screen. Same contract and
 * the same synchronous-completion shortcut as cellFsAioRead above. */
static void cellFsAioWrite(ppu_context* ctx) { fs_aio_submit(ctx, true); }

/* cellFsReadWithOffset(fd, u64 offset, void* buf, u64 size, u64* nread) and
 * cellFsWriteWithOffset(fd, u64 offset, const void* buf, u64 size, u64* nwrite):
 * the synchronous form of the AIO pair above, I/O at an absolute offset.
 *
 * Unregistered, both took the unresolved-NID path: CELL_OK with nothing read or
 * written and the count left unwritten. Red Dead Redemption reads its RPF
 * archives with the first -- the header came back empty and the title stopped
 * at "Cannot load archive" -- and writes its disk cache with the second, which
 * stayed at 0 bytes. Like the AIO pair they leave the fd's own position where it
 * was, under the stream lock, since a title issues them from several threads on
 * one fd alongside its plain reads. */
static void fs_io_with_offset(ppu_context* ctx, int write)
{
    int      fd     = (int)(uint32_t)ctx->gpr[3];
    uint64_t offset = ctx->gpr[4];
    uint32_t buf    = (uint32_t)ctx->gpr[5];
    uint64_t size   = ctx->gpr[6];
    uint32_t n_ptr  = (uint32_t)ctx->gpr[7];
    FILE* f = fd_file(fd);
    if (!f) { ctx->gpr[3] = (uint64_t)(int64_t)CELL_FS_EBADF; return; }
    if (ppu_vm_size && (uint64_t)buf + size > ppu_vm_size) size = ppu_vm_size - buf;
    fs_prefault(buf, size);   /* written by a read, read by a write: same reserved-page trap */
    size_t n = 0;
    HOST_LOCKFILE(f);
    const int64_t pos = (int64_t)HOST_FTELL64(f);
    if (HOST_FSEEK64(f, offset) == 0)
        n = write ? fwrite(vm_base + buf, 1, (size_t)size, f)
                  : fread(vm_base + buf, 1, (size_t)size, f);
    if (!write && fd >= 0 && fd < FS_MAX) n = s4_overlay_read(g_fd_path[fd], (int64_t)offset, vm_base + buf, n, (size_t)size);
    if (pos >= 0) HOST_FSEEK64(f, pos);
    HOST_UNLOCKFILE(f);
    if (!write) fs_sound_note(fd, (int64_t)offset, n, (uint32_t)ctx->lr, buf);
    if (ps3_env_once("PS3_FSLOG"))
        fprintf(stderr, "[fs] %s@ fd=%d off=%llu size=%llu -> %zu\n", write ? "write" : "read",
                fd, (unsigned long long)offset, (unsigned long long)size, n);
    if (n_ptr) vm_write64(n_ptr, n);
    ctx->gpr[3] = CELL_OK;
}
static void cellFsReadWithOffset(ppu_context* ctx)  { fs_io_with_offset(ctx, 0); }
static void cellFsWriteWithOffset(ppu_context* ctx) { fs_io_with_offset(ctx, 1); }

#ifdef PS3_NATIVE_STRICT
static int64_t fs_fcntl(ppu_context* ctx) {
    const uint32_t op = (uint32_t)ctx->gpr[4];
    const uint64_t argument = ctx->gpr[5], length = ctx->gpr[6];
    if (op != 0xC0000006u || length != 0x20) {
        fprintf(stderr, "[native-blocked] filesystem control requires audit op=0x%08X bytes=%llu\n", op, (unsigned long long)length);
        fflush(stderr); ps3_native_stop();
    }
    if (argument > UINT32_MAX || !argument || !ps3_native_guest_range_backed((uint32_t)argument, 0x20))
        return (int64_t)(int32_t)CELL_FS_EFAULT;
    const uint32_t a = (uint32_t)argument;
    if (vm_read32(a) != 0x20 || vm_read32(a + 4) != 0x10 || vm_read32(a + 8) != 0x18 || vm_read32(a + 0x14)) {
        fprintf(stderr, "[native-blocked] filesystem control C0000006 layout requires audit\n");
        fflush(stderr); ps3_native_stop();
    }
    const uint32_t name = vm_read32(a + 0x10), count = vm_read32(a + 0xC);
    if (!count || count > 1024 || !name || !ps3_native_guest_range_backed(name, count))
        return (int64_t)(int32_t)CELL_FS_EFAULT;
    std::string path;
    for (uint32_t i = 0; i < count; ++i) {
        const char byte = (char)vm_read8(name + i);
        if (!byte) break;
        path += byte;
    }
    bool canonical = path.find_first_of("\\:") == std::string::npos;
    for (size_t start = 0; start < path.size();) {
        auto end = path.find('/', start); if (end == std::string::npos) end = path.size();
        if (path.substr(start, end - start) == ".." || path.substr(start, end - start) == ".") canonical = false;
        start = end + 1;
    }
    const auto slash=path.find('/',1);
    const auto mount=path.substr(0,slash);
    const bool fat=mount=="/dev_flash2" || mount=="/dev_flash3";
    if (!canonical || (mount!="/dev_bdvd" && !fat)) {
        fprintf(stderr, "[native-blocked] filesystem control C0000006 mount requires audit path='%s'\n",path.c_str());
        fflush(stderr); ps3_native_stop();
    }
    if (fat) {
        char mapped[1100]; host_path(mapped,sizeof mapped,mount.c_str());
        directory_path_safe(mount.c_str(),mapped);
    }
    /* The read-only PS3 disc mount models UDF. Original 4.93 UDF vtable+D8
     * (0x162E18) returns ENOTSUP; 0x2AE4B0 initializes the auxiliary ID to 0,
     * and 0x2AB9C4 copies those two words to the caller's result at +0x18. */
    // FAT 4.93 factory 0x1DF98C/0x1DF930 uses vtable 0x35EF98. Its +D8
    // dispatch (0x1D3D64) rejects C0000006 with status 1; 0x1CC0D8 maps that
    // status to EINVAL (0x1CC2E8). It leaves the auxiliary ID at its initial 0.
    const uint8_t result[8] = {0x80, 1, 0, (uint8_t)(fat ? 2 : 0x37), 0, 0, 0, 0};
    ppu_write_coherent(a + 0x18, result, sizeof result);
    return CELL_OK;
}
#endif

#ifdef PS3_NATIVE_STRICT
extern "C" int64_t ps3_native_fs_dispatch(uint32_t number, ppu_context* ctx) {
    if (number == 801) return ps3_native_fs_open_syscall(ctx);
    if (number == 817) return fs_fcntl(ctx);
    if (number == 837) {
        // 4.93 0x17D74 uses attribute set 2 >= 0x4000...; 0x29FE44 returns EPERM.
        if (!ppu_process_control_at_least(UINT64_C(0x4000000000000000))) return (int32_t)CELL_EPERM;
        // r9 is not consumed when the original option count r10 is zero.
        if ((int32_t)ctx->gpr[6] || (int32_t)ctx->gpr[7] || (int32_t)ctx->gpr[8] || (uint32_t)ctx->gpr[10]) {
            fprintf(stderr,"[native-blocked] filesystem mount flags/protection/options require audit\n"); fflush(stderr); ps3_native_stop();
        }
        std::string names[3];
        for (unsigned i=0;i<3;++i) {
            const uint64_t address=ctx->gpr[3+i];
            for (uint32_t n=0;;++n) {
                if (!address || address+n>UINT32_MAX || !ps3_native_guest_range_backed((uint32_t)(address+n),1)) return (int32_t)CELL_FS_EFAULT;
                if (n==1024) { fprintf(stderr,"[native-blocked] filesystem mount name length requires audit\n"); fflush(stderr); ps3_native_stop(); }
                const char value=(char)vm_base[(uint32_t)(address+n)];
                if (!value) break;
                names[i]+=value;
            }
        }
        if (names[2]!="/dev_flash2" && names[2]!="/dev_flash3") {
            fprintf(stderr,"[native-blocked] filesystem mount target requires audit device='%s' type='%s' target='%s'\n",names[0].c_str(),names[1].c_str(),names[2].c_str());
            fflush(stderr); ps3_native_stop();
        }
        char mapped[1100]; host_path(mapped,sizeof mapped,names[2].c_str());
        directory_path_safe(names[2].c_str(),mapped);
        return ps3_native_fs_existing_mount(names[0].c_str(),names[1].c_str(),names[2].c_str(),mapped);
    }
    void (*handler)(ppu_context*) = nullptr;
    switch (number) {
    case 802: handler = cellFsRead; break;
    case 804: handler = cellFsClose; break;
    case 805: handler = cellFsOpendir; break;
    case 806: handler = cellFsReaddir; break;
    case 807: handler = cellFsClosedir; break;
    case 808: ps3_native_fs_path_gate(ctx); handler = cellFsStat; break;
    case 809: handler = cellFsFstat; break;
    case 818: handler = cellFsLseek; break;
    default: ps3_native_stop();
    }
    // LV2 is the server side of the original sys_fs client; never re-enter its NID.
    handler(ctx);
    return (int64_t)ctx->gpr[3];
}
#endif
extern "C" void ppu_fs_register(void)
{
    ps3_hle_register_ctx(ps3_compute_nid("cellFsOpen"),     "cellFsOpen",     cellFsOpen);
    /* Register by the literal import NID: LBP imports 0xB1840B53 for
     * cellFsSdataOpen, which ps3_compute_nid("cellFsSdataOpen") does NOT match
     * (the real exported symbol name differs from the friendly name). */
    ps3_hle_register_ctx(0xB1840B53u, "cellFsSdataOpen", cellFsSdataOpen);
    ps3_hle_register_ctx(ps3_compute_nid("cellFsClose"),    "cellFsClose",    cellFsClose);
    ps3_hle_register_ctx(ps3_compute_nid("cellFsRead"),     "cellFsRead",     cellFsRead);
    ps3_hle_register_ctx(ps3_compute_nid("cellFsWrite"),    "cellFsWrite",    cellFsWrite);
    ps3_hle_register_ctx(ps3_compute_nid("cellFsReadWithOffset"),  "cellFsReadWithOffset",  cellFsReadWithOffset);
    ps3_hle_register_ctx(ps3_compute_nid("cellFsWriteWithOffset"), "cellFsWriteWithOffset", cellFsWriteWithOffset);
    ps3_hle_register_ctx(ps3_compute_nid("cellFsLseek"),    "cellFsLseek",    cellFsLseek);
    ps3_hle_register_ctx(ps3_compute_nid("cellFsFGetBlockSize"), "cellFsFGetBlockSize", cellFsFGetBlockSize);
    ps3_hle_register_ctx(ps3_compute_nid("cellFsGetBlockSize"),  "cellFsGetBlockSize",  cellFsGetBlockSize);
    ps3_hle_register_ctx(ps3_compute_nid("cellFsStat"),     "cellFsStat",     cellFsStat);
    ps3_hle_register_ctx(ps3_compute_nid("cellFsFstat"),    "cellFsFstat",    cellFsFstat);
    ps3_hle_register_ctx(ps3_compute_nid("cellFsOpendir"),  "cellFsOpendir",  cellFsOpendir);
    ps3_hle_register_ctx(ps3_compute_nid("cellFsGetDirectoryEntries"), "cellFsGetDirectoryEntries", cellFsGetDirectoryEntries);
    ps3_hle_register_ctx(ps3_compute_nid("cellFsReaddir"),  "cellFsReaddir",  cellFsReaddir);
    ps3_hle_register_ctx(ps3_compute_nid("cellFsClosedir"), "cellFsClosedir", cellFsClosedir);
    ps3_hle_register_ctx(ps3_compute_nid("cellFsMkdir"),    "cellFsMkdir",    cellFsMkdir);
    ps3_hle_register_ctx(ps3_compute_nid("cellFsRmdir"),    "cellFsRmdir",    cellFsRmdir);
    ps3_hle_register_ctx(ps3_compute_nid("cellFsUnlink"),   "cellFsUnlink",   cellFsUnlink);
    ps3_hle_register_ctx(ps3_compute_nid("cellFsFsync"),    "cellFsFsync",    cellFsFsync);
    ps3_hle_register_ctx(ps3_compute_nid("cellFsFtruncate"), "cellFsFtruncate", cellFsFtruncate);
    ps3_hle_register_ctx(ps3_compute_nid("cellFsGetFreeSize"),   "cellFsGetFreeSize",   cellFsGetFreeSize);
    ps3_hle_register_ctx(ps3_compute_nid("cellFsChmod"),         "cellFsChmod",         cellFsChmod);
    ps3_hle_register_ctx(ps3_compute_nid("cellFsUtime"),         "cellFsUtime",         cellFsUtime);
    ps3_hle_register_ctx(ps3_compute_nid("cellFsSdataOpenByFd"), "cellFsSdataOpenByFd", cellFsSdataOpenByFd);
    ps3_hle_register_ctx(ps3_compute_nid("cellFsAllocateFileAreaWithoutZeroFill"),
                         "cellFsAllocateFileAreaWithoutZeroFill", cellFsAllocateFileAreaWithoutZeroFill);
    /* AIO by literal import NID -- ps3_compute_nid() of the friendly name does
     * not match the exported symbols. */
    ps3_hle_register_ctx(0xDB869F20u, "cellFsAioInit",   cellFsAioInit);
    ps3_hle_register_ctx(0x9F951810u, "cellFsAioFinish", cellFsAioFinish);
    ps3_hle_register_ctx(0xC1C507E7u, "cellFsAioRead",   cellFsAioRead);
    ps3_hle_register_ctx(0x4CEF342Eu, "cellFsAioWrite",  cellFsAioWrite);
    ps3_hle_register_ctx(0x7F13FC8Cu, "cellFsAioCancel", cellFsAioCancel);
}
