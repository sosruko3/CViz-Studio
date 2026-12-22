"""Low-level X-Ray collectors: CVIZ_MEMLOG leak tracker, DWARF struct layouts, and CPU registers."""

import gdb
import os
import platform

from tracer_common import ARM64_REGS, MemLogTracker, X86_64_REGS
from tracer_types import (
    is_stl_type,
    norm_hex,
    strip_type,
    struct_display_name,
    type_full_name,
)


def detect_arch(frame=None):
    """Return canonical architecture name ('arm64' or 'x86_64')."""
    if frame is not None:
        try:
            arch = frame.architecture()
            if arch is not None:
                name = (arch.name() or "").lower()
                if "aarch64" in name or "arm64" in name:
                    return "arm64"
                if "x86-64" in name or "x86_64" in name:
                    return "x86_64"
        except (gdb.error, AttributeError):
            pass
    mach = (platform.machine() or "").lower()
    if mach in ("aarch64", "arm64"):
        return "arm64"
    if mach in ("amd64", "x64", "x86_64"):
        return "x86_64"
    return "x86_64"


def detect_abi(frame=None):
    """Return canonical ABI name ('aapcs64', 'win64', or 'sysv')."""
    arch = detect_arch(frame)
    if arch == "arm64":
        return "aapcs64"
    if arch == "x86_64" and os.name == "nt":
        return "win64"
    return "sysv"


def _infer_type_align(t):
    try:
        al = getattr(t, "alignof", None)
        if al is not None and int(al) > 0:
            return int(al)
    except (gdb.error, ValueError, TypeError):
        pass
    try:
        st = strip_type(t)
        if st.code == gdb.TYPE_CODE_ARRAY:
            return _infer_type_align(st.target())
        if st.code == gdb.TYPE_CODE_PTR:
            return max(1, int(st.sizeof))
        if st.code == gdb.TYPE_CODE_STRUCT:
            max_al = 1
            for f in st.fields():
                if not f.name or getattr(f, "artificial", False):
                    continue
                if not hasattr(f, "bitpos"):
                    continue
                max_al = max(max_al, _infer_type_align(f.type))
            return min(16, max_al)
        return max(1, min(16, int(st.sizeof)))
    except (gdb.error, ValueError):
        return 1


def record_struct_layout(t, struct_layouts):
    try:
        st = strip_type(t)
        if st.code != gdb.TYPE_CODE_STRUCT or is_stl_type(st):
            return
        name = struct_display_name(st)
        if not name or name in struct_layouts:
            return
        total_sz = int(st.sizeof)
        if total_sz <= 0:
            return
        fields_out = []
        max_f_align = 1
        for fld in st.fields():
            if not fld.name or getattr(fld, "artificial", False):
                continue
            if getattr(fld, "is_base_class", False):
                continue
            try:
                bitpos = fld.bitpos
            except (gdb.error, AttributeError):
                continue
            ft = strip_type(fld.type)
            try:
                f_sz = int(ft.sizeof)
            except (gdb.error, ValueError):
                f_sz = 0
            f_al = _infer_type_align(ft)
            max_f_align = max(max_f_align, f_al)
            tname = (fld.type.name or type_full_name(fld.type) or type_full_name(ft) or "field").strip()
            fields_out.append({
                "name": fld.name,
                "typeName": tname,
                "byteOffset": int(bitpos) // 8,
                "byteSize": f_sz,
                "alignment": f_al,
            })
        if not fields_out:
            return
        st_align = max(_infer_type_align(st), max_f_align)
        struct_layouts[name] = {
            "name": name,
            "totalSize": total_sz,
            "alignment": st_align,
            "fields": fields_out,
        }
    except (gdb.error, ValueError):
        pass


def capture_registers(frame):
    regs = {}
    if frame is None:
        return regs
    reg_names = ARM64_REGS if detect_arch(frame) == "arm64" else X86_64_REGS
    for r in reg_names:
        try:
            rv = frame.read_register(r)
            regs[r] = hex(int(rv) & 0xFFFFFFFFFFFFFFFF)
        except (gdb.error, ValueError):
            continue
    return regs


def read_frame_sp_bp(frame):
    sp_name, bp_name = ("sp", "x29") if detect_arch(frame) == "arm64" else ("rsp", "rbp")
    rsp = ""
    rbp = ""
    try:
        rsp = hex(int(frame.read_register(sp_name)) & 0xFFFFFFFFFFFFFFFF)
    except (gdb.error, ValueError):
        pass
    try:
        rbp = hex(int(frame.read_register(bp_name)) & 0xFFFFFFFFFFFFFFFF)
    except (gdb.error, ValueError):
        pass
    return rsp, rbp
