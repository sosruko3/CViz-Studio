"""Debugger-agnostic constants, helpers, and CVIZ_MEMLOG tracker shared by GDB and LLDB tracers."""

import os

MAX_ARRAY_LEN = 64
MAX_STRUCT_ARRAY_LEN = 32
MAX_GRID_DIM = 16

SIBLING_LEN_FIELDS = ("capacity", "cap", "size", "len", "length", "count", "n")

X86_64_REGS = (
    "rip", "rsp", "rbp",
    "rax", "rbx", "rcx", "rdx", "rsi", "rdi",
    "r8", "r9", "r10", "r11", "r12", "r13", "r14", "r15",
    "eflags",
)

ARM64_REGS = (
    "pc", "sp", "x29", "x30",
    "x0", "x1", "x2", "x3", "x4", "x5", "x6", "x7",
    "x8", "x9", "x10", "x11", "x12", "x13", "x14", "x15",
    "cpsr",
)


def norm_hex(val):
    try:
        if isinstance(val, str):
            s = val.strip().lower()
            if s.startswith("0x"):
                s = s[2:]
            return hex(int(s, 16))
        return hex(int(val))
    except (ValueError, TypeError):
        return ""


def is_stl_namespace(name):
    if not name:
        return False
    return (
        name.startswith("std::")
        or name.startswith("struct std::")
        or name.startswith("class std::")
        or name.startswith("__gnu_cxx::")
        or name.startswith("__1::")
    )


class MemLogTracker:
    """Incrementally drains CVIZ_MEMLOG (C unbuf.h / C++ cviz_cpp_memhook.cpp) per step."""

    def __init__(self, log_path):
        self.log_path = log_path
        self.offset = 0
        self.live_allocs = {}
        self.live_bytes = 0
        self.peak_bytes = 0
        self.total_allocs = 0
        self.total_frees = 0

    def reset_file(self):
        if self.log_path:
            try:
                with open(self.log_path, "w", encoding="utf-8"):
                    pass
            except OSError:
                pass

    def skip_pre_main(self):
        if self.log_path and os.path.exists(self.log_path):
            try:
                self.offset = os.path.getsize(self.log_path)
            except OSError:
                pass

    def drain(self, step_idx, fallback_file="", fallback_line=0):
        if self.log_path and os.path.exists(self.log_path):
            try:
                with open(self.log_path, "rb") as f:
                    f.seek(self.offset)
                    chunk = f.read()
                last_nl = chunk.rfind(b"\n")
                if last_nl != -1:
                    complete = chunk[:last_nl + 1]
                    self.offset += len(complete)
                    text = complete.decode("utf-8", errors="replace")
                    for raw_line in text.splitlines():
                        parts = raw_line.split("\t")
                        if not parts:
                            continue
                        kind = parts[0]
                        if kind == "A" and len(parts) >= 3:
                            addr = norm_hex(parts[1])
                            try:
                                sz = int(parts[2])
                            except ValueError:
                                sz = 0
                            afile = os.path.abspath(parts[3]) if len(parts) >= 4 and parts[3] else fallback_file
                            try:
                                aline = int(parts[4]) if len(parts) >= 5 and parts[4] else fallback_line
                            except ValueError:
                                aline = fallback_line
                            if addr:
                                if addr in self.live_allocs:
                                    self.live_bytes -= self.live_allocs[addr]["size"]
                                self.live_allocs[addr] = {
                                    "addr": addr,
                                    "size": sz,
                                    "file": afile,
                                    "line": aline,
                                    "allocStep": step_idx,
                                }
                                self.live_bytes += sz
                                self.total_allocs += 1
                                if self.live_bytes > self.peak_bytes:
                                    self.peak_bytes = self.live_bytes
                        elif kind == "F" and len(parts) >= 2:
                            addr = norm_hex(parts[1])
                            if addr and addr in self.live_allocs:
                                old = self.live_allocs.pop(addr)
                                self.live_bytes = max(0, self.live_bytes - old["size"])
                                self.total_frees += 1
            except OSError:
                pass

        active = sorted(self.live_allocs.values(), key=lambda x: (x["allocStep"], x["addr"]))[:64]
        return {
            "liveBytes": self.live_bytes,
            "liveCount": len(self.live_allocs),
            "peakBytes": self.peak_bytes,
            "totalAllocs": self.total_allocs,
            "totalFrees": self.total_frees,
            "activeLeaks": active,
        }
