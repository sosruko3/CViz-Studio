"""Low-level X-Ray collectors for LLDB: DWARF struct layouts and CPU registers."""

import platform

import lldb

from tracer_common import ARM64_REGS, MemLogTracker, X86_64_REGS
from lldb_types import is_stl_type, strip_type, struct_display_name, type_full_name

# Apple LLDB exposes x29/x30 under aliases fp/lr on some versions.
_ARM64_REG_ALIASES = {
    "x29": ("x29", "fp"),
    "x30": ("x30", "lr"),
}


def detect_arch(target=None, frame=None):
    """Return canonical architecture name ('arm64' or 'x86_64')."""
    if target is None and frame is not None:
        try:
            target = frame.GetThread().GetProcess().GetTarget()
        except Exception:
            target = None
    if target is not None:
        try:
            triple = (target.GetTriple() or "").lower()
            if "arm64" in triple or "aarch64" in triple:
                return "arm64"
            if "x86_64" in triple or "x86-64" in triple:
                return "x86_64"
        except Exception:
            pass
    mach = (platform.machine() or "").lower()
    if mach in ("aarch64", "arm64"):
        return "arm64"
    return "x86_64"


def detect_abi(target=None, frame=None):
    """Return canonical ABI name ('aapcs64' or 'sysv')."""
    return "aapcs64" if detect_arch(target, frame) == "arm64" else "sysv"


def _find_reg_value(frame, reg_name):
    candidates = _ARM64_REG_ALIASES.get(reg_name, (reg_name,))
    for cand in candidates:
        try:
            rv = frame.FindRegister(cand)
            if rv is not None and rv.IsValid():
                return rv
        except Exception:
            continue
    return None


def _infer_type_align(sbtype, depth=0):
    if depth > 6 or sbtype is None or not sbtype.IsValid():
        return 1
    try:
        al = sbtype.GetByteAlign()
        if al and int(al) > 0:
            return int(al)
    except Exception:
        pass
    try:
        st = strip_type(sbtype)
        tc = st.GetTypeClass()
        if tc == lldb.eTypeClassArray:
            return _infer_type_align(st.GetArrayElementType(), depth + 1)
        if tc == lldb.eTypeClassPointer:
            return max(1, int(st.GetByteSize()))
        if tc in (lldb.eTypeClassStruct, lldb.eTypeClassClass):
            max_al = 1
            for i in range(st.GetNumberOfFields()):
                fld = st.GetFieldAtIndex(i)
                if not fld or not fld.IsValid() or not fld.GetName():
                    continue
                max_al = max(max_al, _infer_type_align(fld.GetType(), depth + 1))
            return min(16, max_al)
        return max(1, min(16, int(st.GetByteSize())))
    except Exception:
        return 1


def record_struct_layout(sbtype, struct_layouts):
    if sbtype is None or not sbtype.IsValid():
        return
    try:
        st = strip_type(sbtype)
        if st.GetTypeClass() not in (lldb.eTypeClassStruct, lldb.eTypeClassClass) or is_stl_type(st):
            return
        name = struct_display_name(st)
        if not name or name in struct_layouts:
            return
        total_sz = int(st.GetByteSize())
        if total_sz <= 0:
            return
        fields_out = []
        max_f_align = 1
        for i in range(st.GetNumberOfFields()):
            fld = st.GetFieldAtIndex(i)
            if fld is None or not fld.IsValid():
                continue
            fname = fld.GetName()
            if not fname:
                continue
            ft = strip_type(fld.GetType())
            try:
                byte_off = int(fld.GetOffsetInBytes())
            except Exception:
                continue
            if byte_off < 0:
                continue
            f_sz = int(ft.GetByteSize()) if ft and ft.IsValid() else 0
            f_al = _infer_type_align(ft)
            max_f_align = max(max_f_align, f_al)
            raw_ft = fld.GetType()
            tname = (type_full_name(raw_ft) or type_full_name(ft) or "field").strip()
            fields_out.append({
                "name": fname,
                "typeName": tname,
                "byteOffset": byte_off,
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
    except Exception:
        pass


def capture_registers(frame, target=None):
    regs = {}
    if frame is None or not frame.IsValid():
        return regs
    reg_names = ARM64_REGS if detect_arch(target, frame) == "arm64" else X86_64_REGS
    for r in reg_names:
        rv = _find_reg_value(frame, r)
        if rv is None:
            continue
        try:
            err = lldb.SBError()
            val = rv.GetValueAsUnsigned(err, 0)
            if err.Success():
                regs[r] = hex(int(val) & 0xFFFFFFFFFFFFFFFF)
        except Exception:
            try:
                regs[r] = hex(int(rv.GetValueAsUnsigned(0)) & 0xFFFFFFFFFFFFFFFF)
            except Exception:
                continue
    return regs


def read_frame_sp_bp(frame, target=None):
    if frame is None or not frame.IsValid():
        return "", ""
    sp_name, bp_name = ("sp", "x29") if detect_arch(target, frame) == "arm64" else ("rsp", "rbp")
    rsp = ""
    rbp = ""
    rv_sp = _find_reg_value(frame, sp_name)
    if rv_sp is not None:
        try:
            rsp = hex(int(rv_sp.GetValueAsUnsigned(0)) & 0xFFFFFFFFFFFFFFFF)
        except Exception:
            pass
    rv_bp = _find_reg_value(frame, bp_name)
    if rv_bp is not None:
        try:
            rbp = hex(int(rv_bp.GetValueAsUnsigned(0)) & 0xFFFFFFFFFFFFFFFF)
        except Exception:
            pass
    return rsp, rbp


__all__ = [
    "MemLogTracker",
    "capture_registers",
    "detect_abi",
    "detect_arch",
    "read_frame_sp_bp",
    "record_struct_layout",
]
