#define _POSIX_C_SOURCE 200809L
#if defined(__APPLE__)
#define _DARWIN_C_SOURCE 1
#endif

#include "platform_internal.h"
#include "pav_platform.h"
#include "pavillion.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#ifndef _WIN32
#include <sys/resource.h>
#include <sys/statvfs.h>
#endif

#include "pav_compat.h"
#ifdef _WIN32
#include <windows.h>
#include <psapi.h>
#elif defined(__APPLE__)
#include <mach/mach.h>
#endif

static const PavPlatform *g_platform;

void pav_platform_install(const PavPlatform *platform) {
    if (g_platform == NULL && platform != NULL) {
        g_platform = platform;
    }
}

const PavPlatform *pav_platform(void) {
    return g_platform;
}

int pav_path_join(char *out, size_t len, const char *a, const char *b) {
    size_t na;
    size_t nb;
    int sep;

    if (out == NULL || len == 0 || a == NULL || b == NULL) {
        return -1;
    }
    na = strlen(a);
    nb = strlen(b);
    sep = (na > 0 && a[na - 1] != '/') ? 1 : 0;
    if (na + (size_t)sep + nb + 1 > len) {
        return -1;
    }
    memcpy(out, a, na);
    if (sep) {
        out[na] = '/';
    }
    memcpy(out + na + (size_t)sep, b, nb + 1);
    return 0;
}

/* API.md Conventions: "/x"; on Windows also "C:\x", "C:/x", and UNC "\\\\h\\s". */
int pav_path_is_absolute(const char *path) {
    if (path == NULL) {
        return 0;
    }
    if (path[0] == '/') {
        return 1;
    }
#ifdef _WIN32
    if (((path[0] >= 'A' && path[0] <= 'Z') || (path[0] >= 'a' && path[0] <= 'z')) && path[1] == ':' &&
        (path[2] == '/' || path[2] == '\\')) {
        return 1;
    }
    if (path[0] == '\\' && path[1] == '\\') {
        return 1;
    }
#endif
    return 0;
}

int pav_path_parent(char *out, size_t len, const char *path) {
    const char *slash;
    size_t n;

    if (out == NULL || path == NULL) {
        return -1;
    }
    slash = strrchr(path, '/');
#ifdef _WIN32
    {
        const char *back = strrchr(path, '\\');

        if (back != NULL && (slash == NULL || back > slash)) {
            slash = back;
        }
        /* "C:\x" or "C:/x": the parent is the drive root "C:\". */
        if (slash == path + 2 && path[1] == ':') {
            if (len < 4) {
                return -1;
            }
            memcpy(out, path, 3);
            out[3] = '\0';
            return 0;
        }
    }
#endif
    if (slash == NULL) {
        return -1;
    }
    if (slash == path) {
        if (len < 2) {
            return -1;
        }
        out[0] = '/';
        out[1] = '\0';
        return 0;
    }
    n = (size_t)(slash - path);
    if (n >= len) {
        return -1;
    }
    memcpy(out, path, n);
    out[n] = '\0';
    return 0;
}

int pav_exists(const char *path) {
    struct stat st;

    return path != NULL && stat(path, &st) == 0;
}

int pav_is_dir(const char *path) {
    struct stat st;

    return path != NULL && stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

int pav_file_private(const char *path) {
    if (path == NULL || chmod(path, 0600) != 0) {
        return -1;
    }
    return 0;
}

int64_t pav_file_size(const char *path) {
    struct stat st;

    if (path == NULL || stat(path, &st) != 0 || !S_ISREG(st.st_mode)) {
        return -1;
    }
    return (int64_t)st.st_size;
}

int pav_dir_each(const char *path, int (*visit)(const char *name, void *user), void *user) {
    DIR *dir;
    struct dirent *ent;

    if (path == NULL || visit == NULL) {
        return -1;
    }
    dir = opendir(path);
    if (dir == NULL) {
        return -1;
    }
    while ((ent = readdir(dir)) != NULL) {
        int rc;

        if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0) {
            continue;
        }
        rc = visit(ent->d_name, user);
        if (rc != 0) {
            closedir(dir);
            return rc;
        }
    }
    closedir(dir);
    return 0;
}

const char *pav_platform_arch(void) {
#if defined(__x86_64__) || defined(_M_X64)
    return "x86_64";
#elif defined(__aarch64__) || defined(_M_ARM64)
    return "aarch64";
#elif defined(__i386__) || defined(_M_IX86)
    return "x86";
#else
    return "unknown";
#endif
}

int64_t pav_posix_now_ms(void) {
    struct timespec ts;

    if (clock_gettime(CLOCK_REALTIME, &ts) != 0 || ts.tv_sec < 0) {
        return -1;
    }
    return (int64_t)ts.tv_sec * 1000 + (int64_t)(ts.tv_nsec / 1000000L);
}

int pav_posix_volume_free(const char *path, int64_t *out) {
    if (path == NULL || path[0] == '\0' || out == NULL) {
        return -1;
    }
#ifdef _WIN32
    {
        ULARGE_INTEGER avail;

        if (!GetDiskFreeSpaceExA(path, &avail, NULL, NULL)) {
            return -1;
        }
        if (avail.QuadPart > (ULONGLONG)INT64_MAX) {
            return -1;
        }
        *out = (int64_t)avail.QuadPart;
        return 0;
    }
#else
    {
        struct statvfs st;
        unsigned long long blocks;
        unsigned long long frag;

        if (statvfs(path, &st) != 0) {
            return -1;
        }
        blocks = (unsigned long long)st.f_bavail;
        frag = (unsigned long long)(st.f_frsize != 0 ? st.f_frsize : st.f_bsize);
        if (frag == 0 || blocks > (unsigned long long)INT64_MAX / frag) {
            return -1;
        }
        *out = (int64_t)(blocks * frag);
        return 0;
    }
#endif
}

int64_t pav_now_ms(void) {
    const PavPlatform *platform = pav_platform();

    if (platform != NULL && platform->now_ms != NULL) {
        return platform->now_ms();
    }
    return pav_posix_now_ms();
}

int pav_usage_kb(void) {
    const PavPlatform *platform = pav_platform();

    if (platform != NULL && platform->usage_kb != NULL) {
        return platform->usage_kb();
    }
    return -1;
}

int pav_posix_usage_kb(void) {
#ifdef _WIN32
    PROCESS_MEMORY_COUNTERS info;
    DWORD copied = sizeof(info);
    SIZE_T rss_kb;

    if (!GetProcessMemoryInfo(GetCurrentProcess(), &info, copied)) {
        return -1;
    }
    rss_kb = (SIZE_T)info.WorkingSetSize / 1024;
    if (rss_kb > INT32_MAX) {
        return -1;
    }
    return (int)rss_kb;
#elif defined(__APPLE__)
    struct mach_task_basic_info info;
    mach_msg_type_number_t count = MACH_TASK_BASIC_INFO_COUNT;

    if (task_info(mach_task_self(), MACH_TASK_BASIC_INFO,
                  (task_info_t)&info, &count) != KERN_SUCCESS) {
        return -1;
    }
    return (int)(info.resident_size / 1024);
#else
    struct rusage ru;

    if (getrusage(RUSAGE_SELF, &ru) != 0) {
        return -1;
    }
    return (int)ru.ru_maxrss;
#endif
}

#ifdef __linux__

static long pav_linux_page_size(void) {
    long ps = sysconf(_SC_PAGESIZE);
    if (ps < 0) {
        ps = 4096;
    }
    return ps;
}

static int pav_linux_current_rss_kb(void) {
    FILE *f = fopen("/proc/self/statm", "r");
    unsigned long resident;
    long pages;

    if (f == NULL) {
        return -1;
    }
    if (fscanf(f, "%*s %lu", &resident) != 1) {
        fclose(f);
        return -1;
    }
    fclose(f);
    pages = pav_linux_page_size();
    {
        unsigned long kb = (resident * (unsigned long)pages) / 1024;
        if (kb > INT32_MAX) {
            return -1;
        }
        return (int)kb;
    }
}

static int pav_linux_child_rss_sum(void) {
    DIR *d = opendir("/proc/self/task");
    struct dirent *ent;
    long pages = pav_linux_page_size();
    int total = 0;

    if (d == NULL) {
        return 0;
    }
    while ((ent = readdir(d)) != NULL) {
        if (ent->d_name[0] == '.') {
            continue;
        }
        {
            char path[512];
            FILE *cf;
            snprintf(path, sizeof(path), "/proc/self/task/%s/children", ent->d_name);
            cf = fopen(path, "r");
            if (cf != NULL) {
                char line[4096];
                while (fgets(line, sizeof(line), cf) != NULL) {
                    char *p = line;
                    while (*p != '\0') {
                        char *end;
                        pid_t cpid;
                        char *start;
                        while (*p == ' ' || *p == '\t' || *p == '\n') {
                            p++;
                        }
                        if (*p == '\0') {
                            break;
                        }
                        start = p;
                        cpid = (pid_t)strtoul(p, &end, 10);
                        if (end == start) {
                            p++;
                            continue;
                        }
                        {
                            char cp_path[256];
                            FILE *rf;
                            unsigned long resident;
                            snprintf(cp_path, sizeof(cp_path), "/proc/%d/statm", (int)cpid);
                            rf = fopen(cp_path, "r");
                            if (rf != NULL) {
                                if (fscanf(rf, "%*s %lu", &resident) == 1) {
                                    unsigned long kb = (resident * (unsigned long)pages) / 1024;
                                    if (kb < INT32_MAX) {
                                        total += (int)kb;
                                    }
                                }
                                fclose(rf);
                            }
                        }
                        p = end;
                    }
                }
                fclose(cf);
            }
        }
    }
    closedir(d);
    return total;
}

static int pav_linux_child_count(void) {
    DIR *d = opendir("/proc/self/task");
    struct dirent *ent;
    int count = 0;

    if (d == NULL) {
        return 0;
    }
    while ((ent = readdir(d)) != NULL) {
        if (ent->d_name[0] == '.') {
            continue;
        }
        {
            char path[512];
            FILE *cf;
            snprintf(path, sizeof(path), "/proc/self/task/%s/children", ent->d_name);
            cf = fopen(path, "r");
            if (cf != NULL) {
                char line[4096];
                while (fgets(line, sizeof(line), cf) != NULL) {
                    char *p = line;
                    while (*p != '\0') {
                        char *end;
                        char *start;
                        while (*p == ' ' || *p == '\t' || *p == '\n') {
                            p++;
                        }
                        if (*p == '\0') {
                            break;
                        }
                        start = p;
                        (void)strtoul(p, &end, 10);
                        if (end == start) {
                            p++;
                            continue;
                        }
                        count++;
                        p = end;
                    }
                }
                fclose(cf);
            }
        }
    }
    closedir(d);
    return count;
}

#endif /* __linux__ */

int pav_posix_memory_info(PavMemoryInfo *out) {
    if (out == NULL) {
        return -1;
    }
    memset(out, 0, sizeof(*out));
#ifdef _WIN32
    {
        PROCESS_MEMORY_COUNTERS info;
        DWORD copied = sizeof(info);
        SIZE_T rss_kb;

        if (!GetProcessMemoryInfo(GetCurrentProcess(), &info, copied)) {
            return -1;
        }
        rss_kb = (SIZE_T)info.WorkingSetSize / 1024;
        if (rss_kb > INT32_MAX) {
            return -1;
        }
        out->current_rss_kb = (int)rss_kb;
        out->peak_rss_kb = (int)((SIZE_T)info.PeakWorkingSetSize / 1024);
        /* TODO: enumerate child processes via CreateToolhelp32Snapshot. */
        return 0;
    }
#elif defined(__APPLE__)
    {
        struct mach_task_basic_info info;
        mach_msg_type_number_t count = MACH_TASK_BASIC_INFO_COUNT;

        if (task_info(mach_task_self(), MACH_TASK_BASIC_INFO,
                      (task_info_t)&info, &count) != KERN_SUCCESS) {
            return -1;
        }
        out->current_rss_kb = (int)(info.resident_size / 1024);
        {
            struct rusage ru;
            if (getrusage(RUSAGE_SELF, &ru) == 0) {
                /* macOS stores ru_maxrss in bytes; Linux stores it in KB. */
                out->peak_rss_kb = (int)(ru.ru_maxrss / 1024);
            }
        }
        /* TODO: enumerate child processes via proc_listpids + proc_pidinfo. */
        return 0;
    }
#else
    {
        struct rusage ru_self;

        if (getrusage(RUSAGE_SELF, &ru_self) != 0) {
            return -1;
        }
        out->current_rss_kb = pav_linux_current_rss_kb();
        out->peak_rss_kb = (int)ru_self.ru_maxrss;
        if (out->peak_rss_kb < out->current_rss_kb) {
            out->peak_rss_kb = out->current_rss_kb;
        }
        out->children_rss_kb = pav_linux_child_rss_sum();
        out->child_count = pav_linux_child_count();
        return 0;
    }
#endif
}

int pav_memory_info(PavMemoryInfo *out) {
    const PavPlatform *platform = pav_platform();

    if (platform != NULL && platform->memory_info != NULL) {
        return platform->memory_info(out);
    }
    return -1;
}

int pav_format_memory_info(char *out, size_t len, const PavMemoryInfo *info) {
    char core_mb[32];
    char peak_mb[32];
    char child_mb[32];

    if (out == NULL || len == 0 || info == NULL) {
        return -1;
    }
    if (pav_format_usage_mb(core_mb, sizeof(core_mb), info->current_rss_kb) != 0 ||
        pav_format_usage_mb(peak_mb, sizeof(peak_mb), info->peak_rss_kb) != 0 ||
        pav_format_usage_mb(child_mb, sizeof(child_mb), info->children_rss_kb) != 0) {
        return -1;
    }
    {
        int n = snprintf(out, len, "core=%s peak=%s webkit=%s (%d children)",
                         core_mb, peak_mb, child_mb, info->child_count);
        if (n < 0 || (size_t)n >= len) {
            return -1;
        }
        return 0;
    }
}

int pav_format_utc(char *out, size_t len, int64_t ms) {
    time_t sec;
    struct tm tm;
    int msec;
    int n;

    if (out == NULL || ms < 0) {
        return -1;
    }
    sec = (time_t)(ms / 1000);
    msec = (int)(ms % 1000);
    if (gmtime_r(&sec, &tm) == NULL) {
        return -1;
    }
    n = snprintf(out, len, "%04d-%02d-%02dT%02d:%02d:%02d.%03dZ", tm.tm_year + 1900, tm.tm_mon + 1,
                 tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec, msec);
    if (n < 0 || (size_t)n >= len) {
        return -1;
    }
    return 0;
}

static int ensure_one(const char *path) {
    struct stat st;

    if (path == NULL || path[0] == '\0') {
        return -1;
    }
    if (stat(path, &st) == 0) {
        return S_ISDIR(st.st_mode) ? 0 : -1;
    }
    if (mkdir(path, 0700) != 0) {
        if (errno == EEXIST && stat(path, &st) == 0 && S_ISDIR(st.st_mode)) {
            return 0;
        }
        return -1;
    }
    /* umask would otherwise widen 0700. An existing directory keeps its mode. */
    if (chmod(path, 0700) != 0) {
        return -1;
    }
    return 0;
}

int pav_posix_mkdir_private(const char *path) {
    char buf[4096];
    size_t len;
    size_t i;

    if (path == NULL) {
        return -1;
    }
    len = strlen(path);
    if (len == 0 || len >= sizeof(buf)) {
        return -1;
    }
    memcpy(buf, path, len + 1);
    for (i = 1; i < len; i++) {
        if (buf[i] != '/') {
            continue;
        }
        buf[i] = '\0';
        if (ensure_one(buf) != 0) {
            return -1;
        }
        buf[i] = '/';
    }
    return ensure_one(buf);
}

static int write_temp(const char *path, const void *buf, size_t n, int abort_rename) {
    char tmp[4608];
    size_t path_len;
    size_t off = 0;
    int fd;

    if (path == NULL || (n > 0 && buf == NULL)) {
        return -1;
    }
    path_len = strlen(path);
    if (path_len + 5 > sizeof(tmp)) {
        return -1;
    }
    memcpy(tmp, path, path_len);
    memcpy(tmp + path_len, ".tmp", 5);
    fd = open(tmp, O_CREAT | O_TRUNC | O_WRONLY | O_BINARY, 0600);
    if (fd < 0) {
        return -1;
    }
    if (fchmod(fd, 0600) != 0) {
        close(fd);
        unlink(tmp);
        return -1;
    }
    while (off < n) {
        const char *bytes = buf;
        ssize_t wrote = write(fd, bytes + off, n - off);

        if (wrote < 0) {
            if (errno == EINTR) {
                continue;
            }
            close(fd);
            unlink(tmp);
            return -1;
        }
        if (wrote == 0) {
            close(fd);
            unlink(tmp);
            return -1;
        }
        off += (size_t)wrote;
    }
    if (fsync(fd) != 0) {
        close(fd);
        unlink(tmp);
        return -1;
    }
    if (close(fd) != 0) {
        unlink(tmp);
        return -1;
    }
    if (abort_rename) {
        unlink(tmp);
        return -1;
    }
#ifdef _WIN32
    /* rename() will not replace an existing file on Windows. */
    if (!MoveFileExA(tmp, path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
#else
    if (rename(tmp, path) != 0) {
#endif
        unlink(tmp);
        return -1;
    }
    return 0;
}

int pav_posix_write_private(const char *path, const void *buf, size_t n) {
    return write_temp(path, buf, n, 0);
}

int pav_posix_write_abort(const char *path, const void *buf, size_t n) {
    return write_temp(path, buf, n, 1);
}

int pav_thread_create(void **out, void *(*fn)(void *), void *arg) {
    pthread_t *thread;
    pthread_attr_t attr;
    int rc;

    if (out == NULL || fn == NULL) {
        return -1;
    }
    thread = malloc(sizeof(*thread));
    if (thread == NULL) {
        return -1;
    }
    if (pthread_attr_init(&attr) != 0) {
        free(thread);
        return -1;
    }
    /* C-CORE Lock: every thread this helper creates uses a 512 KB stack. */
    if (pthread_attr_setstacksize(&attr, 512u * 1024u) != 0) {
        pthread_attr_destroy(&attr);
        free(thread);
        return -1;
    }
    rc = pthread_create(thread, &attr, fn, arg);
    pthread_attr_destroy(&attr);
    if (rc != 0) {
        free(thread);
        return -1;
    }
    *out = thread;
    return 0;
}

int pav_thread_join(void *thread) {
    pthread_t *value = thread;
    int rc;

    if (value == NULL) {
        return -1;
    }
    rc = pthread_join(*value, NULL);
    free(value);
    return rc == 0 ? 0 : -1;
}
