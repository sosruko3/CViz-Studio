"""Type inspection, scalar formatting, and C++ STL extraction helpers for lldb_tracer."""

import ast
import json

import lldb

from tracer_common import (
    MAX_ARRAY_LEN,
    MAX_GRID_DIM,
    MAX_STRUCT_ARRAY_LEN,
    is_stl_namespace,
    norm_hex,
)


def strip_type(t):
    if t is None or not t.IsValid():
        return t
    try:
        if t.IsReferenceType():
            t = t.GetDereferencedType()
        return t.GetCanonicalType()
    except Exception:
        return t


def type_full_name(t):
    if t is None or not t.IsValid():
        return ""
    try:
        return (t.GetName() or "").strip()
    except Exception:
        return ""


def is_stl_type(t):
    return is_stl_namespace(type_full_name(t)) or is_stl_namespace(type_full_name(strip_type(t)))


def is_stl_string(t):
    n = type_full_name(t)
    sn = type_full_name(strip_type(t))
    return "basic_string" in n or "basic_string" in sn or n == "std::string" or sn == "std::string"


def is_stl_vector(t):
    n = type_full_name(strip_type(t))
    return is_stl_namespace(n) and "vector<" in n


def is_stl_array(t):
    n = type_full_name(strip_type(t))
    return is_stl_namespace(n) and "array<" in n


def is_stl_smart_ptr(t):
    n = type_full_name(strip_type(t))
    return is_stl_namespace(n) and ("unique_ptr<" in n or "shared_ptr<" in n)


def struct_display_name(t):
    st = strip_type(t)
    name = type_full_name(st) or "struct"
    if name.startswith("struct "):
        name = name[7:]
    elif name.startswith("class "):
        name = name[6:]
    return name


def is_struct_ptr_type(t):
    st = strip_type(t)
    if st is None or not st.IsValid():
        return False
    if st.GetTypeClass() == lldb.eTypeClassPointer:
        target = strip_type(st.GetPointeeType())
        if target and target.IsValid() and target.GetTypeClass() in (lldb.eTypeClassStruct, lldb.eTypeClassClass):
            if not is_stl_type(target):
                return True
    return False


def is_char_type(t):
    if t is None or not t.IsValid():
        return False
    st = strip_type(t)
    if st.GetByteSize() != 1:
        return False
    if st.GetBasicType() == lldb.eBasicTypeChar:
        return True
    return type_full_name(t) == "char" or type_full_name(st) == "char"


def is_primitive_scalar_type(t):
    st = strip_type(t)
    if st is None or not st.IsValid():
        return False
    tc = st.GetTypeClass()
    if tc == lldb.eTypeClassEnumeration:
        return True
    if tc == lldb.eTypeClassBuiltin:
        bt = st.GetBasicType()
        return bt not in (lldb.eBasicTypeVoid, lldb.eBasicTypeNullPtr, lldb.eBasicTypeInvalid)
    return False


def _is_float_type(t):
    st = strip_type(t)
    bt = st.GetBasicType()
    return bt in (
        lldb.eBasicTypeFloat,
        lldb.eBasicTypeDouble,
        lldb.eBasicTypeLongDouble,
        lldb.eBasicTypeHalf,
    )


def _is_bool_type(t):
    return strip_type(t).GetBasicType() == lldb.eBasicTypeBool


def _child_by_name(val, name):
    try:
        ch = val.GetChildMemberWithName(name)
        if ch is not None and ch.IsValid():
            return ch
    except Exception:
        pass
    return None


def _get_non_synthetic(val):
    try:
        raw = val.GetNonSyntheticValue()
        if raw is not None and raw.IsValid():
            return raw
    except Exception:
        pass
    return val


def read_c_string(process, addr, max_len=48):
    if process is None or addr is None or int(addr) < 0x1000:
        return None
    try:
        err = lldb.SBError()
        raw = process.ReadMemory(int(addr), max_len, err)
        if err.Success() and raw:
            if isinstance(raw, (bytes, bytearray)):
                return bytes(raw).split(b"\x00", 1)[0].decode("utf-8", errors="replace")
            return str(raw).split("\x00", 1)[0]
    except Exception:
        pass
    try:
        err = lldb.SBError()
        s = process.ReadCStringFromMemory(int(addr), max_len, err)
        if err.Success() and s is not None:
            return s.split("\x00", 1)[0]
    except Exception:
        pass
    return None


def _get_libcxx_string_rep(raw_val):
    for path in (("__rep_",), ("__r_", "__value_"), ("__r_", "__first_")):
        cur = raw_val
        ok = True
        for key in path:
            nxt = _child_by_name(cur, key)
            if nxt is None:
                ok = False
                break
            cur = nxt
        if ok:
            return cur
    return None


def _extract_libcxx_string(raw_val, process):
    rep = _get_libcxx_string_rep(raw_val)
    if rep is None:
        return None
    s_rep = _child_by_name(rep, "__s")
    l_rep = _child_by_name(rep, "__l")
    if s_rep is None or l_rep is None:
        return None

    has_is_long = False
    is_long = False
    is_long_ch = _child_by_name(s_rep, "__is_long_")
    if is_long_ch is not None:
        is_long = bool(is_long_ch.GetValueAsUnsigned(0))
        has_is_long = True
    else:
        sz_ch = _child_by_name(s_rep, "__size_")
        if sz_ch is None:
            return None
        is_long = bool(sz_ch.GetValueAsUnsigned(0) & 1)

    if is_long:
        data_ptr = _child_by_name(l_rep, "__data_")
        sz_ch = _child_by_name(l_rep, "__size_")
        if data_ptr is None or sz_ch is None:
            return None
        addr = data_ptr.GetValueAsUnsigned(0)
        if addr < 0x1000:
            return None
        length = min(max(0, int(sz_ch.GetValueAsUnsigned(0))), 48)
        if length == 0:
            return json.dumps("")
        text = read_c_string(process, addr, length)
        return json.dumps(text) if text is not None else None

    sz_ch = _child_by_name(s_rep, "__size_")
    data_ch = _child_by_name(s_rep, "__data_")
    if sz_ch is None or data_ch is None:
        return None
    raw_sz = int(sz_ch.GetValueAsUnsigned(0)) & 0xFF
    short_len = raw_sz if has_is_long else (raw_sz >> 1)
    length = min(max(0, short_len), 22)
    if length == 0:
        return json.dumps("")
    addr = data_ch.GetLoadAddress()
    if addr is not None and addr != lldb.LLDB_INVALID_ADDRESS and addr >= 0x1000:
        text = read_c_string(process, addr, length)
        if text is not None:
            return json.dumps(text)
    chars = []
    for i in range(length):
        c = data_ch.GetChildAtIndex(i)
        if c is None or not c.IsValid():
            break
        b = c.GetValueAsUnsigned(0) & 0xFF
        if b == 0:
            break
        chars.append(b)
    return json.dumps(bytes(chars).decode("utf-8", errors="replace"))


def _extract_libstdcxx_string(raw_val, process):
    dp = _child_by_name(raw_val, "_M_dataplus")
    len_ch = _child_by_name(raw_val, "_M_string_length")
    if dp is None or len_ch is None:
        return None
    ptr = _child_by_name(dp, "_M_p")
    if ptr is None:
        return None
    addr = ptr.GetValueAsUnsigned(0)
    raw_len = int(len_ch.GetValueAsUnsigned(0))
    if addr < 0x1000 or not (0 <= raw_len <= 10_000_000):
        return None
    if raw_len == 0:
        return json.dumps("")
    text = read_c_string(process, addr, min(raw_len, 48))
    return json.dumps(text) if text is not None else None


def extract_stl_string(val, process):
    # Prefer LLDB's built-in libc++ / libstdc++ string summary when available.
    try:
        summary = val.GetSummary()
        if summary:
            s = summary.strip()
            if s.startswith("u8\""):
                s = s[2:]
            if len(s) >= 2 and s[0] == '"' and s[-1] == '"':
                decoded = ast.literal_eval(s)
                if isinstance(decoded, str):
                    return json.dumps(decoded[:48])
    except Exception:
        pass

    raw = _get_non_synthetic(val)
    libcxx = _extract_libcxx_string(raw, process)
    if libcxx is not None:
        return libcxx
    libstd = _extract_libstdcxx_string(raw, process)
    if libstd is not None:
        return libstd
    try:
        s = val.GetValue() or val.GetSummary() or "?"
        if len(s) > 64:
            s = s[:61] + "..."
        return s
    except Exception:
        return "?"


def format_scalar_value(val, elem_t):
    if _is_float_type(elem_t):
        try:
            err = lldb.SBError()
            raw = val.GetValue()
            if raw is not None:
                return round(float(raw), 4)
            return round(float(val.GetValueAsSigned(err, 0)), 4)
        except Exception:
            return 0.0
    if _is_bool_type(elem_t):
        return bool(val.GetValueAsUnsigned(0))
    if is_char_type(elem_t):
        iv = int(val.GetValueAsSigned(0))
        return chr(iv) if 32 <= iv <= 126 else iv
    return int(val.GetValueAsSigned(0))


def extract_primitive_array(val):
    try:
        t = strip_type(val.type) if hasattr(val, "type") else strip_type(val.GetType())
        if t is None or not t.IsValid() or t.GetTypeClass() != lldb.eTypeClassArray:
            return None
        elem_t = strip_type(t.GetArrayElementType())
        if not is_primitive_scalar_type(elem_t):
            return None
        length = int(val.GetNumChildren())
        if length <= 0 or length > MAX_ARRAY_LEN:
            return None
        return [format_scalar_value(val.GetChildAtIndex(i), elem_t) for i in range(length)]
    except Exception:
        return None


def extract_struct_element_fields(elem_val, process=None, target=None):
    st = strip_type(elem_val.GetType())
    fields = {}
    if st is None or not st.IsValid() or st.GetTypeClass() not in (lldb.eTypeClassStruct, lldb.eTypeClassClass):
        return fields
    for i in range(elem_val.GetNumChildren()):
        ch = elem_val.GetChildAtIndex(i)
        if ch is None or not ch.IsValid():
            continue
        fname = ch.GetName()
        if not fname:
            continue
        fields[fname] = format_scalar(ch, process, target)
    return fields


def _vector_bounds_from_ptrs(start_ptr, finish_ptr):
    if start_ptr is None or finish_ptr is None:
        return None, None
    pt = strip_type(start_ptr.GetType())
    ft = strip_type(finish_ptr.GetType())
    if pt is None or ft is None or pt.GetTypeClass() != lldb.eTypeClassPointer or ft.GetTypeClass() != lldb.eTypeClassPointer:
        return None, None
    s_addr = int(start_ptr.GetValueAsUnsigned(0))
    f_addr = int(finish_ptr.GetValueAsUnsigned(0))
    if s_addr < 0x1000 or f_addr < s_addr:
        return start_ptr, 0
    elem_t = strip_type(pt.GetPointeeType())
    elem_sz = max(1, int(elem_t.GetByteSize())) if elem_t and elem_t.IsValid() else 1
    return start_ptr, (f_addr - s_addr) // elem_sz


def _vector_bounds_from_size(start_ptr, size_val):
    if start_ptr is None or size_val is None:
        return None, None
    pt = strip_type(start_ptr.GetType())
    st = strip_type(size_val.GetType())
    if pt is None or st is None or pt.GetTypeClass() != lldb.eTypeClassPointer:
        return None, None
    if st.GetTypeClass() != lldb.eTypeClassBuiltin or _is_float_type(st):
        return None, None
    s_addr = int(start_ptr.GetValueAsUnsigned(0))
    raw_sz = int(size_val.GetValueAsUnsigned(0))
    if s_addr < 0x1000 or raw_sz <= 0:
        return start_ptr, 0
    return start_ptr, raw_sz


def _resolve_raw_vector_storage(val, depth=0):
    if val is None or not val.IsValid() or depth > 4:
        return None, None

    for sk, ek in (("_M_start", "_M_finish"), ("__begin_", "__end_"), ("_Myfirst", "_Mylast")):
        sp, cnt = _vector_bounds_from_ptrs(_child_by_name(val, sk), _child_by_name(val, ek))
        if sp is not None:
            return sp, cnt

    for sk, zk in (("__begin_", "__size_"), ("__data_", "__size_")):
        sp, cnt = _vector_bounds_from_size(_child_by_name(val, sk), _child_by_name(val, zk))
        if sp is not None:
            return sp, cnt

    for wk in ("_M_impl", "__layout_", "__rep_", "_Mypair"):
        sub = _child_by_name(val, wk)
        if sub is not None:
            sp, cnt = _resolve_raw_vector_storage(sub, depth + 1)
            if sp is not None:
                return sp, cnt

    for i in range(val.GetNumChildren()):
        ch = val.GetChildAtIndex(i)
        if ch is None or not ch.IsValid():
            continue
        ct = strip_type(ch.GetType())
        if ct and ct.IsValid() and ct.GetTypeClass() in (lldb.eTypeClassStruct, lldb.eTypeClassClass, lldb.eTypeClassUnion):
            sp, cnt = _resolve_raw_vector_storage(ch, depth + 1)
            if sp is not None:
                return sp, cnt

    return None, None


def _template_arg0(val):
    try:
        t = strip_type(val.GetType())
        if t and t.IsValid() and t.GetNumberOfTemplateArguments() >= 1:
            arg = strip_type(t.GetTemplateArgumentType(0))
            if arg and arg.IsValid():
                return arg
    except Exception:
        pass
    return None


def _valid_child_probe(ch):
    if ch is None or not ch.IsValid():
        return False
    try:
        if not ch.GetError().Success():
            return False
        la = ch.GetLoadAddress()
        if la == lldb.LLDB_INVALID_ADDRESS:
            return False
    except Exception:
        return False
    return True


def extract_stl_vector(val, process=None, target=None):
    # 1. Prefer LLDB's built-in synthetic children for libc++/libstdc++ vectors.
    try:
        if val.IsSynthetic():
            n = int(val.GetNumChildren())
            elem_t = _template_arg0(val)
            if n <= 0 or n > 10_000_000:
                return [], elem_t
            first = val.GetChildAtIndex(0)
            if elem_t is None and first is not None and first.IsValid():
                elem_t = strip_type(first.GetType())
            if elem_t is None or not elem_t.IsValid():
                return None, None
            cap_lim = MAX_STRUCT_ARRAY_LEN if elem_t.GetTypeClass() in (lldb.eTypeClassStruct, lldb.eTypeClassClass) else MAX_ARRAY_LEN
            count = min(n, cap_lim)
            last = val.GetChildAtIndex(count - 1)
            if not _valid_child_probe(first) or not _valid_child_probe(last):
                return [], elem_t
            if is_primitive_scalar_type(elem_t):
                return [format_scalar_value(val.GetChildAtIndex(i), elem_t) for i in range(count)], elem_t
            if is_struct_ptr_type(elem_t):
                return [(i, val.GetChildAtIndex(i)) for i in range(count)], elem_t
            if elem_t.GetTypeClass() in (lldb.eTypeClassStruct, lldb.eTypeClassClass) and not is_stl_type(elem_t):
                return [extract_struct_element_fields(val.GetChildAtIndex(i), process, target) for i in range(count)], elem_t
    except Exception:
        pass

    # 2. Fallback: raw storage walk (pointer-pair & size-based libc++ / libstdc++ layouts).
    try:
        raw = _get_non_synthetic(val)
        start_ptr, count = _resolve_raw_vector_storage(raw)
        if start_ptr is None or count is None:
            return None, None
        elem_t = strip_type(start_ptr.GetType().GetPointeeType())
        if elem_t is None or not elem_t.IsValid():
            return None, None
        if count <= 0 or count > 10_000_000:
            return [], elem_t
        cap_lim = MAX_STRUCT_ARRAY_LEN if elem_t.GetTypeClass() in (lldb.eTypeClassStruct, lldb.eTypeClassClass) else MAX_ARRAY_LEN
        count = min(count, cap_lim)
        base_addr = int(start_ptr.GetValueAsUnsigned(0))
        elem_sz = max(1, int(elem_t.GetByteSize()))
        if target is None or not target.IsValid():
            return None, None
        first_el = target.CreateValueFromAddress("_e0", lldb.SBAddress(base_addr, target), elem_t)
        last_el = target.CreateValueFromAddress("_en", lldb.SBAddress(base_addr + (count - 1) * elem_sz, target), elem_t)
        if not first_el.GetError().Success() or not last_el.GetError().Success():
            return [], elem_t

        elems = [
            target.CreateValueFromAddress(f"_e{i}", lldb.SBAddress(base_addr + i * elem_sz, target), elem_t)
            for i in range(count)
        ]
        if is_primitive_scalar_type(elem_t):
            return [format_scalar_value(e, elem_t) for e in elems], elem_t
        if is_struct_ptr_type(elem_t):
            return [(i, elems[i]) for i in range(count)], elem_t
        if elem_t.GetTypeClass() in (lldb.eTypeClassStruct, lldb.eTypeClassClass) and not is_stl_type(elem_t):
            return [extract_struct_element_fields(e, process, target) for e in elems], elem_t
    except Exception:
        pass
    return None, None


def extract_stl_array(val):
    raw = _get_non_synthetic(val)
    for key in ("__elems_", "_M_elems"):
        ch = _child_by_name(raw, key)
        if ch is not None:
            arr = extract_primitive_array(ch)
            if arr is not None:
                return arr
    try:
        if val.IsSynthetic():
            n = int(val.GetNumChildren())
            if 0 < n <= MAX_ARRAY_LEN:
                first = val.GetChildAtIndex(0)
                if first and first.IsValid():
                    et = strip_type(first.GetType())
                    if is_primitive_scalar_type(et):
                        return [format_scalar_value(val.GetChildAtIndex(i), et) for i in range(n)]
    except Exception:
        pass
    return None


def unwrap_stl_smart_ptr(val, depth=0):
    if val is None or not val.IsValid() or depth > 8:
        return None
    try:
        if is_struct_ptr_type(val.GetType()):
            return val
        if depth == 0 and val.IsSynthetic():
            for name in ("__ptr_", "pointer"):
                ch = _child_by_name(val, name)
                if ch is not None and is_struct_ptr_type(ch.GetType()):
                    return ch
            if val.GetNumChildren() > 0:
                ch0 = val.GetChildAtIndex(0)
                if ch0 is not None and ch0.IsValid() and is_struct_ptr_type(ch0.GetType()):
                    return ch0
        raw = _get_non_synthetic(val)
        st = strip_type(raw.GetType())
        if st is None or not st.IsValid() or st.GetTypeClass() not in (lldb.eTypeClassStruct, lldb.eTypeClassClass, lldb.eTypeClassUnion):
            return None
        for direct in ("__ptr_", "_M_ptr"):
            p = _child_by_name(raw, direct)
            if p is not None and is_struct_ptr_type(p.GetType()):
                return p
        for i in range(raw.GetNumChildren()):
            sub = raw.GetChildAtIndex(i)
            if sub is None or not sub.IsValid():
                continue
            found = unwrap_stl_smart_ptr(sub, depth + 1)
            if found is not None:
                return found
    except Exception:
        pass
    return None


def format_scalar(val, process=None, target=None):
    try:
        if val is None or not val.IsValid():
            return "?"
        if is_stl_string(val.GetType()):
            return extract_stl_string(val, process)

        t = strip_type(val.GetType())
        if t is None or not t.IsValid():
            return "?"
        tc = t.GetTypeClass()

        if tc == lldb.eTypeClassPointer:
            addr = int(val.GetValueAsUnsigned(0))
            if addr == 0:
                return "NULL"
            pt = strip_type(t.GetPointeeType())
            if is_char_type(pt):
                s = read_c_string(process, addr, 48)
                if s is not None:
                    return json.dumps(s)
            return hex(addr)

        if tc == lldb.eTypeClassEnumeration:
            v = val.GetValue()
            return str(v) if v is not None else str(val.GetValueAsSigned(0))

        if tc == lldb.eTypeClassBuiltin:
            if _is_bool_type(t):
                return "true" if val.GetValueAsUnsigned(0) != 0 else "false"
            if _is_float_type(t):
                fv = float(val.GetValue() or 0.0)
                if fv == int(fv) and abs(fv) < 1e9:
                    return f"{fv:.1f}"
                return f"{fv:.4g}"
            iv = int(val.GetValueAsSigned(0))
            if is_char_type(val.GetType()):
                if 32 <= iv <= 126:
                    return f"'{chr(iv)}'"
                return str(iv)
            return str(iv)

        if tc == lldb.eTypeClassArray:
            elem_t = strip_type(t.GetArrayElementType())
            length = int(val.GetNumChildren())
            if is_char_type(elem_t):
                addr = val.GetLoadAddress()
                if addr is not None and addr != lldb.LLDB_INVALID_ADDRESS and addr >= 0x1000:
                    s = read_c_string(process, addr, min(length, 48))
                    if s is not None:
                        return json.dumps(s)
            if is_primitive_scalar_type(elem_t):
                cap = min(length, 16)
                items = [format_scalar(val.GetChildAtIndex(i), process, target) for i in range(cap)]
                suffix = ", ..." if length > cap else ""
                return "[" + ", ".join(items) + suffix + "]"
            return f"[{length}]"

        if tc in (lldb.eTypeClassStruct, lldb.eTypeClassClass):
            if is_stl_vector(val.GetType()):
                arr, _ = extract_stl_vector(val, process, target)
                if isinstance(arr, list):
                    return f"vector[{len(arr)}]"
                return "std::vector"
            if is_stl_array(val.GetType()):
                arr = extract_stl_array(val)
                if isinstance(arr, list):
                    return f"array[{len(arr)}]"
                return "std::array"
            if is_stl_smart_ptr(val.GetType()):
                inner = unwrap_stl_smart_ptr(val)
                if inner is not None:
                    addr = int(inner.GetValueAsUnsigned(0))
                    return "NULL" if addr == 0 else hex(addr)
            return f"struct {struct_display_name(t)}"

        return str(val.GetValue() or val.GetSummary() or "?")
    except Exception:
        return "?"


__all__ = [
    "MAX_ARRAY_LEN",
    "MAX_GRID_DIM",
    "MAX_STRUCT_ARRAY_LEN",
    "extract_primitive_array",
    "extract_stl_array",
    "extract_stl_string",
    "extract_stl_vector",
    "extract_struct_element_fields",
    "format_scalar",
    "format_scalar_value",
    "is_char_type",
    "is_primitive_scalar_type",
    "is_stl_array",
    "is_stl_smart_ptr",
    "is_stl_type",
    "is_stl_vector",
    "is_struct_ptr_type",
    "norm_hex",
    "read_c_string",
    "strip_type",
    "struct_display_name",
    "type_full_name",
    "unwrap_stl_smart_ptr",
]
