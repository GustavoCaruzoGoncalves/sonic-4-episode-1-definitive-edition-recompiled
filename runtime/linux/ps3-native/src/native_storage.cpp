/*
 * ps3_native_storage -- CellFs / file I/O emulation for Linux
 *
 * Maps PS3 VFS paths to the host filesystem and implements cellFs
 * operations on top of POSIX I/O.
 */

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include <map>
#include <mutex>
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>

#include "ps3emu/ps3types.h"
#include "ps3emu/error_codes.h"

static std::mutex g_fd_lock;
static std::map<int, FILE*> g_fds;
static int g_next_fd = 4; /* Start after stdin/stdout/stderr */
static std::string g_vfs_root;

static std::string vfs_path(const char* guest_path)
{
    if (!g_vfs_root.empty()) {
        return g_vfs_root + guest_path;
    }
    return std::string(guest_path);
}

extern "C" {

void ps3_native_storage_set_vfs_root(const char* root)
{
    g_vfs_root = root ? root : "";
}

int32_t ps3_native_fs_open(uint32_t* out_fd, const char* path, int32_t flags, int32_t mode)
{
    std::string host = vfs_path(path);
    const char* mode_str = (flags & 2) ? "rb+" : ((flags & 1) ? "rb" : "wb");
    FILE* f = fopen(host.c_str(), mode_str);
    if (!f) {
        *out_fd = 0;
        return CELL_ENOENT;
    }

    std::lock_guard<std::mutex> lk(g_fd_lock);
    int host_fd = g_next_fd++;
    g_fds[host_fd] = f;
    *out_fd = host_fd;
    return CELL_OK;
}

int32_t ps3_native_fs_close(uint32_t fd)
{
    std::lock_guard<std::mutex> lk(g_fd_lock);
    auto it = g_fds.find(fd);
    if (it == g_fds.end()) return CELL_EBADF;

    fclose(it->second);
    g_fds.erase(it);
    return CELL_OK;
}

int32_t ps3_native_fs_read(uint32_t fd, void* buf, uint64_t size, uint64_t* bytes_read)
{
    std::lock_guard<std::mutex> lk(g_fd_lock);
    auto it = g_fds.find(fd);
    if (it == g_fds.end()) return CELL_EBADF;

    size_t rd = fread(buf, 1, (size_t)size, it->second);
    *bytes_read = rd;
    return CELL_OK;
}

int32_t ps3_native_fs_write(uint32_t fd, const void* buf, uint64_t size, uint64_t* bytes_written)
{
    std::lock_guard<std::mutex> lk(g_fd_lock);
    auto it = g_fds.find(fd);
    if (it == g_fds.end()) return CELL_EBADF;

    size_t wr = fwrite(buf, 1, (size_t)size, it->second);
    *bytes_written = wr;
    return CELL_OK;
}

int32_t ps3_native_fs_lseek(uint32_t fd, int64_t offset, int32_t whence, uint64_t* new_pos)
{
    std::lock_guard<std::mutex> lk(g_fd_lock);
    auto it = g_fds.find(fd);
    if (it == g_fds.end()) return CELL_EBADF;

    int res = fseek(it->second, (long)offset, whence);
    if (res != 0) return CELL_EIO;

    *new_pos = ftell(it->second);
    return CELL_OK;
}

int32_t ps3_native_fs_stat(const char* path, void* stat_buf)
{
    std::string host = vfs_path(path);
    struct stat st;
    if (stat(host.c_str(), &st) != 0) return CELL_ENOENT;

    /* Map POSIX stat to PS3 CellFsStat */
    if (stat_buf) {
        memset(stat_buf, 0, 0x100); /* PS3 stat size */
        uint32_t* buf32 = (uint32_t*)stat_buf;
        buf32[0] = (uint32_t)(st.st_mode & 0xFFFF);
        buf32[1] = (uint32_t)(st.st_size & 0xFFFFFFFF);
        buf32[2] = (uint32_t)((st.st_size >> 32) & 0xFFFFFFFF);
    }
    return CELL_OK;
}

int32_t ps3_native_fs_mkdir(const char* path, int32_t mode)
{
    (void)mode;
    std::string host = vfs_path(path);
    if (mkdir(host.c_str(), 0755) != 0 && errno != EEXIST)
        return CELL_ENOENT;
    return CELL_OK;
}

int32_t ps3_native_fs_remove(const char* path)
{
    std::string host = vfs_path(path);
    if (remove(host.c_str()) != 0) return CELL_ENOENT;
    return CELL_OK;
}

int32_t ps3_native_fs_rmdir(const char* path)
{
    std::string host = vfs_path(path);
    if (rmdir(host.c_str()) != 0) return CELL_ENOTDIR;
    return CELL_OK;
}

int32_t ps3_native_fs_get_directory_list(uint32_t* out_fd, const char* path)
{
    std::string host = vfs_path(path);
    DIR* dir = opendir(host.c_str());
    if (!dir) {
        *out_fd = 0;
        return CELL_ENOENT;
    }

    std::lock_guard<std::mutex> lk(g_fd_lock);
    int fd = g_next_fd++;
    g_fds[fd] = (FILE*)dir; /* Store DIR* as FILE* */
    *out_fd = fd;
    return CELL_OK;
}

int32_t ps3_native_fs_read_directory(uint32_t fd, void* entries, uint32_t max_entries, uint32_t* count)
{
    std::lock_guard<std::mutex> lk(g_fd_lock);
    auto it = g_fds.find(fd);
    if (it == g_fds.end()) return CELL_EBADF;

    DIR* dir = (DIR*)it->second;
    struct dirent* ent;
    uint32_t n = 0;

    while (n < max_entries && (ent = readdir(dir)) != nullptr) {
        /* Skip . and .. */
        if (ent->d_name[0] == '.' && ent->d_name[1] == '\0') continue;
        if (ent->d_name[0] == '.' && ent->d_name[1] == '.' && ent->d_name[2] == '\0') continue;

        /* Copy entry name */
        char* dest = ((char*)entries) + n * 512;
        strncpy(dest, ent->d_name, 511);
        dest[511] = '\0';
        n++;
    }

    *count = n;
    return CELL_OK;
}

} /* extern "C */
