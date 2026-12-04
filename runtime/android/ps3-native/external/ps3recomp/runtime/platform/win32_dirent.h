/*
 * ps3recomp - <dirent.h> for Windows
 *
 * runtime/ppu/ppu_fs.cpp walks host directories with the POSIX API --
 * opendir/readdir/closedir -- to answer the guest's cellFsOpendir. MSVC ships
 * no <dirent.h>, so that file did not compile on Windows without help, and
 * every game port quietly carried its own copy of a Win32 shim on the include
 * path to get past it. Putting one here deletes that copy from all of them.
 *
 * On POSIX this is just the system header, so call sites include this and stop
 * thinking about it.
 *
 * Scope is deliberately the four names ppu_fs.cpp actually uses, with d_name
 * as the only dirent field: no d_type, no rewinddir/seekdir/telldir, no
 * wide-character variant. UTF-8 paths use FindFirstFileW, which reports "." and ".." as
 * readdir does, so the caller's skip logic needs no special case.
 */
#ifndef PS3RECOMP_WIN32_DIRENT_H
#define PS3RECOMP_WIN32_DIRENT_H

#ifndef _WIN32

#include <dirent.h>

#else

#ifndef WIN32_LEAN_AND_MEAN
#  define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <wchar.h>

struct dirent {
    char d_name[4*MAX_PATH];
};

typedef struct DIR {
    HANDLE           h;
    WIN32_FIND_DATAW fd;
    int              pending;   /* FindFirstFile already produced an entry */
    struct dirent    ent;
} DIR;

static inline DIR* opendir(const char* path)
{
    if (!path || !*path) return NULL;

    int width=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,path,-1,NULL,0);
    if (!width) { errno=EINVAL; return NULL; }
    wchar_t* pattern=(wchar_t*)malloc((width+2)*sizeof(wchar_t));
    if (!pattern) { errno=ENOMEM; return NULL; }
    MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,path,-1,pattern,width);
    size_t n=width-1;
    /* Tolerate a trailing separator: "dir/" and "dir" must both work. Appending
     * blindly would produce a doubled separator before the wildcard, which
     * matches nothing. */
    if (n && (pattern[n - 1] == L'/' || pattern[n - 1] == L'\\')) n--;
    pattern[n]     = L'\\';
    pattern[n + 1] = L'*';
    pattern[n + 2] = 0;

    DIR* d = (DIR*)calloc(1, sizeof(DIR));
    if (!d) { free(pattern); errno=ENOMEM; return NULL; }

    d->h = FindFirstFileW(pattern, &d->fd);
    DWORD error=d->h==INVALID_HANDLE_VALUE ? GetLastError() : ERROR_SUCCESS;
    free(pattern);
    if (d->h == INVALID_HANDLE_VALUE) {
        free(d);
        switch (error) {
        case ERROR_ACCESS_DENIED: errno=EACCES; break;
        case ERROR_DIRECTORY: errno=ENOTDIR; break;
        case ERROR_FILE_NOT_FOUND: case ERROR_PATH_NOT_FOUND: errno=ENOENT; break;
        case ERROR_TOO_MANY_OPEN_FILES: errno=EMFILE; break;
        case ERROR_NOT_ENOUGH_MEMORY: case ERROR_OUTOFMEMORY: errno=ENOMEM; break;
        case ERROR_FILENAME_EXCED_RANGE: errno=ENAMETOOLONG; break;
        default: errno=EIO; break;
        }
        return NULL;
    }

    d->pending = 1;
    return d;
}

static inline struct dirent* readdir(DIR* d)
{
    if (!d || d->h == INVALID_HANDLE_VALUE) return NULL;

    if (d->pending) d->pending = 0;
    else if (!FindNextFileW(d->h, &d->fd)) {
        errno=GetLastError()==ERROR_NO_MORE_FILES ? 0 : EIO; return NULL;
    }

    /* Preserve UTF-8 bytes; callers enforce their guest name-length limit. */
    if (!WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,d->fd.cFileName,-1,
                            d->ent.d_name,sizeof d->ent.d_name,NULL,NULL)) {
        errno=EILSEQ; return NULL;
    }
    return &d->ent;
}

static inline int closedir(DIR* d)
{
    if (!d) return -1;
    if (d->h != INVALID_HANDLE_VALUE) FindClose(d->h);
    free(d);
    return 0;
}

#endif /* _WIN32 */
#endif /* PS3RECOMP_WIN32_DIRENT_H */
