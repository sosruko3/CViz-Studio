#ifndef _CVIZ_UNBUF_H
#define _CVIZ_UNBUF_H

#include <stdio.h>
#include <stdlib.h>

#ifdef __cplusplus
#include <iostream>
#endif

#if defined(__unix__) || defined(__APPLE__)
#include <fcntl.h>
#include <unistd.h>
#endif

__attribute__((constructor))
static void _cviz_unbuf(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
#ifdef __cplusplus
    std::cout << std::unitbuf;
#endif
}

#ifndef __cplusplus

#if defined(__unix__) || defined(__APPLE__)
static inline int _cviz_memlog_fd(void) {
    static int fd = -2;
    if (fd == -2) {
        const char* path = getenv("CVIZ_MEMLOG");
        if (path && path[0] != '\0') {
            fd = open(path, O_WRONLY | O_CREAT | O_APPEND, 0644);
        } else {
            fd = -1;
        }
    }
    return fd;
}

static inline void _cviz_write_all(int fd, const char* buf, size_t len) {
    size_t off = 0;
    while (off < len) {
        ssize_t n = write(fd, buf + off, len - off);
        if (n <= 0) break;
        off += (size_t)n;
    }
}

static inline void _cviz_log_alloc(const void* ptr, size_t size, const char* file, int line) {
    if (!ptr) return;
    int fd = _cviz_memlog_fd();
    if (fd < 0) return;
    char buf[512];
    int n = snprintf(buf, sizeof(buf), "A\t%p\t%zu\t%s\t%d\n", ptr, size, file ? file : "", line);
    if (n > 0) {
        _cviz_write_all(fd, buf, (size_t)(n < (int)sizeof(buf) ? n : (int)sizeof(buf) - 1));
    }
}

static inline void _cviz_log_free(const void* ptr) {
    if (!ptr) return;
    int fd = _cviz_memlog_fd();
    if (fd < 0) return;
    char buf[128];
    int n = snprintf(buf, sizeof(buf), "F\t%p\n", ptr);
    if (n > 0) {
        _cviz_write_all(fd, buf, (size_t)(n < (int)sizeof(buf) ? n : (int)sizeof(buf) - 1));
    }
}
#else
static inline void _cviz_log_alloc(const void* ptr, size_t size, const char* file, int line) {
    if (!ptr) return;
    const char* path = getenv("CVIZ_MEMLOG");
    if (!path || path[0] == '\0') return;
    FILE* f = fopen(path, "a");
    if (f) {
        fprintf(f, "A\t%p\t%zu\t%s\t%d\n", ptr, size, file ? file : "", line);
        fclose(f);
    }
}

static inline void _cviz_log_free(const void* ptr) {
    if (!ptr) return;
    const char* path = getenv("CVIZ_MEMLOG");
    if (!path || path[0] == '\0') return;
    FILE* f = fopen(path, "a");
    if (f) {
        fprintf(f, "F\t%p\n", ptr);
        fclose(f);
    }
}
#endif

static inline void* _cviz_malloc(size_t size, const char* file, int line) {
    void* p = malloc(size);
    _cviz_log_alloc(p, size, file, line);
    return p;
}

static inline void* _cviz_calloc(size_t nmemb, size_t size, const char* file, int line) {
    void* p = calloc(nmemb, size);
    _cviz_log_alloc(p, nmemb * size, file, line);
    return p;
}

static inline void* _cviz_realloc(void* ptr, size_t size, const char* file, int line) {
    void* p = realloc(ptr, size);
    if (p) {
        if (ptr) _cviz_log_free(ptr);
        _cviz_log_alloc(p, size, file, line);
    } else if (ptr && size == 0) {
        _cviz_log_free(ptr);
    }
    return p;
}

static inline void _cviz_free(void* ptr) {
    if (ptr) _cviz_log_free(ptr);
    free(ptr);
}

#define malloc(s) _cviz_malloc((s), __FILE__, __LINE__)
#define calloc(n, s) _cviz_calloc((n), (s), __FILE__, __LINE__)
#define realloc(p, s) _cviz_realloc((p), (s), __FILE__, __LINE__)
#define free(p) _cviz_free((p))

#endif /* !__cplusplus */

#endif
