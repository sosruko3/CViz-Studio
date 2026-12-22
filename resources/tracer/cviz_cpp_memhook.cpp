#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <new>

#if defined(__unix__) || defined(__APPLE__)
#include <fcntl.h>
#include <unistd.h>
#if defined(__APPLE__)
#include <dlfcn.h>
#endif
#elif defined(_WIN32)
#include <windows.h>
#endif

namespace {

thread_local bool g_in_memhook = false;

#if defined(__unix__) || defined(__APPLE__)
int get_memlog_fd() noexcept {
    static int fd = -2;
    if (fd == -2) {
        const char* path = std::getenv("CVIZ_MEMLOG");
        if (path && path[0] != '\0') {
            fd = ::open(path, O_WRONLY | O_CREAT | O_APPEND, 0644);
        } else {
            fd = -1;
        }
    }
    return fd;
}

void write_all(int fd, const char* buf, std::size_t len) noexcept {
    std::size_t off = 0;
    while (off < len) {
        ssize_t n = ::write(fd, buf + off, len - off);
        if (n <= 0) break;
        off += static_cast<std::size_t>(n);
    }
}

void log_cpp_alloc(void* ptr, std::size_t sz) noexcept {
    if (!ptr) return;
    const int fd = get_memlog_fd();
    if (fd < 0) return;
    char buf[128];
    const int n = std::snprintf(buf, sizeof(buf), "A\t%p\t%zu\n", ptr, sz);
    if (n > 0) {
        write_all(fd, buf, static_cast<std::size_t>(n < static_cast<int>(sizeof(buf)) ? n : static_cast<int>(sizeof(buf)) - 1));
    }
}

void log_cpp_free(void* ptr) noexcept {
    if (!ptr) return;
    const int fd = get_memlog_fd();
    if (fd < 0) return;
    char buf[128];
    const int n = std::snprintf(buf, sizeof(buf), "F\t%p\n", ptr);
    if (n > 0) {
        write_all(fd, buf, static_cast<std::size_t>(n < static_cast<int>(sizeof(buf)) ? n : static_cast<int>(sizeof(buf)) - 1));
    }
}
#elif defined(_WIN32)
HANDLE get_memlog_handle() noexcept {
    static HANDLE h = INVALID_HANDLE_VALUE;
    static bool init = false;
    if (!init) {
        init = true;
        /* Cached CreateFileW avoids per-alloc NTFS/Defender open overhead and preserves UTF-16 paths and LF endings. */
        const wchar_t* path = _wgetenv(L"CVIZ_MEMLOG");
        if (path && path[0] != L'\0') {
            h = CreateFileW(
                path, FILE_APPEND_DATA,
                FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr
            );
        }
    }
    return h;
}

void write_all_win32(HANDLE h, const char* buf, std::size_t len) noexcept {
    DWORD written = 0;
    std::size_t off = 0;
    while (off < len) {
        const DWORD chunk = static_cast<DWORD>(len - off);
        if (!WriteFile(h, buf + off, chunk, &written, nullptr) || written == 0) break;
        off += static_cast<std::size_t>(written);
    }
}

void log_cpp_alloc(void* ptr, std::size_t sz) noexcept {
    if (!ptr) return;
    const HANDLE h = get_memlog_handle();
    if (h == INVALID_HANDLE_VALUE) return;
    char buf[128];
    const int n = std::snprintf(buf, sizeof(buf), "A\t%p\t%zu\n", ptr, sz);
    if (n > 0) {
        write_all_win32(h, buf, static_cast<std::size_t>(n < static_cast<int>(sizeof(buf)) ? n : static_cast<int>(sizeof(buf)) - 1));
    }
}

void log_cpp_free(void* ptr) noexcept {
    if (!ptr) return;
    const HANDLE h = get_memlog_handle();
    if (h == INVALID_HANDLE_VALUE) return;
    char buf[128];
    const int n = std::snprintf(buf, sizeof(buf), "F\t%p\n", ptr);
    if (n > 0) {
        write_all_win32(h, buf, static_cast<std::size_t>(n < static_cast<int>(sizeof(buf)) ? n : static_cast<int>(sizeof(buf)) - 1));
    }
}
#elif defined(__APPLE__)
    /* Exact Mach-O image check via dladdr (libSystem) avoids fragile ASLR distance assumptions. */
    Dl_info selfInfo{};
    Dl_info callerInfo{};
    if (!dladdr(reinterpret_cast<const void*>(&is_user_executable_caller), &selfInfo))
        return false;
    if (!dladdr(callerAddr, &callerInfo))
        return false;
    return selfInfo.dli_fbase != nullptr && selfInfo.dli_fbase == callerInfo.dli_fbase;
#else
void log_cpp_alloc(void*, std::size_t) noexcept {}
void log_cpp_free(void*) noexcept {}
#endif

bool is_user_executable_caller(const void* callerAddr) noexcept {
    if (!callerAddr) return false;
#if defined(_WIN32)
    /* Exact PE module check avoids ASLR distance fragility when DLLs map near the executable. */
    HMODULE selfMod = nullptr;
    HMODULE callerMod = nullptr;
    const DWORD flags = GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                        GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT;
    if (!GetModuleHandleExW(flags, reinterpret_cast<LPCWSTR>(&is_user_executable_caller), &selfMod))
        return false;
    if (!GetModuleHandleExW(flags, reinterpret_cast<LPCWSTR>(callerAddr), &callerMod))
        return false;
    return selfMod == callerMod;
#elif defined(__APPLE__)
    /* Exact Mach-O image check via dladdr (libSystem) avoids fragile ASLR distance assumptions. */
    Dl_info selfInfo{};
    Dl_info callerInfo{};
    if (!dladdr(reinterpret_cast<const void*>(&is_user_executable_caller), &selfInfo))
        return false;
    if (!dladdr(callerAddr, &callerInfo))
        return false;
    return selfInfo.dli_fbase != nullptr && selfInfo.dli_fbase == callerInfo.dli_fbase;
#else
    const std::uintptr_t self = reinterpret_cast<std::uintptr_t>(&is_user_executable_caller);
    const std::uintptr_t ret = reinterpret_cast<std::uintptr_t>(callerAddr);
    const std::uintptr_t dist = (ret > self) ? (ret - self) : (self - ret);
    // Filter out internal shared-library allocations (e.g. libstdc++ sync_with_stdio buffers)
    return dist < (64ULL * 1024ULL * 1024ULL);
#endif
}

void* traced_alloc(std::size_t sz, const void* callerAddr) noexcept {
    const std::size_t actual = sz > 0 ? sz : 1;
    void* p = std::malloc(actual);
    if (p && !g_in_memhook && is_user_executable_caller(callerAddr)) {
        g_in_memhook = true;
        log_cpp_alloc(p, sz);
        g_in_memhook = false;
    }
    return p;
}

void traced_free(void* p) noexcept {
    if (!p) return;
    if (!g_in_memhook) {
        g_in_memhook = true;
        log_cpp_free(p);
        g_in_memhook = false;
    }
    std::free(p);
}

} // namespace

void* operator new(std::size_t sz) {
    if (void* p = traced_alloc(sz, __builtin_return_address(0))) return p;
    throw std::bad_alloc();
}

void* operator new[](std::size_t sz) {
    if (void* p = traced_alloc(sz, __builtin_return_address(0))) return p;
    throw std::bad_alloc();
}

void* operator new(std::size_t sz, const std::nothrow_t&) noexcept {
    return traced_alloc(sz, __builtin_return_address(0));
}

void* operator new[](std::size_t sz, const std::nothrow_t&) noexcept {
    return traced_alloc(sz, __builtin_return_address(0));
}

void operator delete(void* p) noexcept {
    traced_free(p);
}

void operator delete[](void* p) noexcept {
    traced_free(p);
}

void operator delete(void* p, std::size_t) noexcept {
    traced_free(p);
}

void operator delete[](void* p, std::size_t) noexcept {
    traced_free(p);
}
