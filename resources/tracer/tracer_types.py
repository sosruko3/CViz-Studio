"""Type inspection, scalar formatting, and C++ STL extraction helpers for gdb_tracer."""

import gdb
import json

MAX_ARRAY_LEN = 64
MAX_STRUCT_ARRAY_LEN = 32
MAX_GRID_DIM = 16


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


def strip_type(t):
    try:
        return t.strip_typedefs()
    except gdb.error:
        return t


def type_full_name(t):
    try:
        return (t.name or t.tag or "").strip()
    except gdb.error:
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
    name = st.tag or st.name or "struct"
    if name.startswith("struct "):
        name = name[7:]
    elif name.startswith("class "):
        name = name[6:]
    return name


def is_struct_ptr_type(t):
    st = strip_type(t)
    if st.code == gdb.TYPE_CODE_PTR:
        target = strip_type(st.target())
        if target.code == gdb.TYPE_CODE_STRUCT and not is_stl_type(target):
            return True
    return False


def is_char_type(t):
    st = strip_type(t)
    return st.code == gdb.TYPE_CODE_INT and st.sizeof == 1 and (st.name == "char" or (t.name == "char"))


def is_primitive_scalar_type(t):
    st = strip_type(t)
    return st.code in (
        gdb.TYPE_CODE_INT,
        gdb.TYPE_CODE_FLT,
        gdb.TYPE_CODE_BOOL,
        gdb.TYPE_CODE_ENUM,
    )


def extract_stl_string(val):
    try:
        impl = val["_M_dataplus"]["_M_p"]
        return json.dumps(impl.string(encoding="utf-8", errors="replace", length=48))
    except Exception:
        pass
    try:
        s = str(val)
        if len(s) > 64:
            s = s[:61] + "..."
        return s
    except Exception:
        return "?"


def format_scalar_value(val, elem_t):
    if elem_t.code == gdb.TYPE_CODE_FLT:
        return round(float(val), 4)
    if elem_t.code == gdb.TYPE_CODE_BOOL:
        return bool(int(val))
    if is_char_type(elem_t):
        iv = int(val)
        return chr(iv) if 32 <= iv <= 126 else iv
    return int(val)


def extract_primitive_array(val):
    try:
        t = strip_type(val.type)
        if t.code != gdb.TYPE_CODE_ARRAY:
            return None
        elem_t = strip_type(t.target())
        if not is_primitive_scalar_type(elem_t):
            return None
        low, high = t.range()
        length = max(0, high - low + 1)
        if length == 0 or length > MAX_ARRAY_LEN:
            return None
        return [format_scalar_value(val[low + i], elem_t) for i in range(length)]
    except Exception:
        return None


def extract_struct_element_fields(elem_val):
    st = strip_type(elem_val.type)
    fields = {}
    if st.code != gdb.TYPE_CODE_STRUCT:
        return fields
    for fld in st.fields():
        if not fld.name or getattr(fld, "artificial", False):
            continue
        try:
            fields[fld.name] = format_scalar(elem_val[fld])
        except (gdb.MemoryError, gdb.error):
            continue
    return fields


def extract_stl_vector(val):
    try:
        impl = val["_M_impl"]
        start_ptr = impl["_M_start"]
        finish_ptr = impl["_M_finish"]
        s_addr = int(start_ptr)
        f_addr = int(finish_ptr)
        if s_addr < 0x1000 or f_addr < s_addr:
            return [], None
        ptr_t = strip_type(start_ptr.type)
        elem_t = strip_type(ptr_t.target())
        elem_sz = max(1, elem_t.sizeof)
        count = (f_addr - s_addr) // elem_sz
        cap_lim = MAX_STRUCT_ARRAY_LEN if elem_t.code == gdb.TYPE_CODE_STRUCT else MAX_ARRAY_LEN
        count = min(max(0, count), cap_lim)
        if count == 0:
            return [], elem_t

        (start_ptr + 0).dereference().fetch_lazy()
        (start_ptr + (count - 1)).dereference().fetch_lazy()

        if is_primitive_scalar_type(elem_t):
            return [format_scalar_value((start_ptr + i).dereference(), elem_t) for i in range(count)], elem_t
        if is_struct_ptr_type(elem_t):
            return [(i, start_ptr + i) for i in range(count)], elem_t
        if elem_t.code == gdb.TYPE_CODE_STRUCT and not is_stl_type(elem_t):
            elems = [extract_struct_element_fields((start_ptr + i).dereference()) for i in range(count)]
            return elems, elem_t
    except Exception:
        pass
    return None, None


def extract_stl_array(val):
    try:
        return extract_primitive_array(val["_M_elems"])
    except Exception:
        pass
    try:
        return extract_primitive_array(val["__elems_"])
    except Exception:
        return None


def unwrap_stl_smart_ptr(val, depth=0):
    if depth > 8:
        return None
    try:
        if is_struct_ptr_type(val.type):
            return val
        st = strip_type(val.type)
        if st.code != gdb.TYPE_CODE_STRUCT:
            return None
        for direct in ("_M_ptr", "__ptr_"):
            try:
                p = val[direct]
                if is_struct_ptr_type(p.type):
                    return p
            except Exception:
                pass
        for fld in st.fields():
            if not getattr(fld, "is_base_class", False) and (not fld.name or getattr(fld, "artificial", False)):
                continue
            try:
                sub = val[fld]
            except Exception:
                continue
            found = unwrap_stl_smart_ptr(sub, depth + 1)
            if found is not None:
                return found
    except Exception:
        pass
    return None


def format_scalar(val):
    try:
        if is_stl_string(val.type):
            return extract_stl_string(val)

        t = strip_type(val.type)
        code = t.code

        if code == gdb.TYPE_CODE_PTR:
            addr = int(val)
            if addr == 0:
                return "NULL"
            target = strip_type(t.target())
            if is_char_type(target):
                try:
                    s = val.string(encoding="utf-8", errors="replace", length=48)
                    return json.dumps(s)
                except gdb.error:
                    return hex(addr)
            return hex(addr)

        if code == gdb.TYPE_CODE_BOOL:
            return "true" if int(val) != 0 else "false"

        if code == gdb.TYPE_CODE_ENUM:
            return str(val)

        if code == gdb.TYPE_CODE_INT:
            iv = int(val)
            if is_char_type(val.type):
                if 32 <= iv <= 126:
                    return f"'{chr(iv)}'"
                return str(iv)
            return str(iv)

        if code == gdb.TYPE_CODE_FLT:
            fv = float(val)
            if fv == int(fv) and abs(fv) < 1e9:
                return f"{fv:.1f}"
            return f"{fv:.4g}"

        if code == gdb.TYPE_CODE_ARRAY:
            elem_t = strip_type(t.target())
            low, high = t.range()
            length = max(0, high - low + 1)
            if is_char_type(elem_t):
                try:
                    s = val.string(encoding="utf-8", errors="replace", length=min(length, 48))
                    return json.dumps(s)
                except gdb.error:
                    pass
            if is_primitive_scalar_type(elem_t):
                items = []
                cap = min(length, 16)
                for i in range(cap):
                    items.append(format_scalar(val[low + i]))
                suffix = ", ..." if length > cap else ""
                return "[" + ", ".join(items) + suffix + "]"
            return f"[{length}]"

        if code == gdb.TYPE_CODE_STRUCT:
            if is_stl_vector(val.type):
                arr, _ = extract_stl_vector(val)
                if isinstance(arr, list):
                    return f"vector[{len(arr)}]"
                return "std::vector"
            if is_stl_array(val.type):
                arr = extract_stl_array(val)
                if isinstance(arr, list):
                    return f"array[{len(arr)}]"
                return "std::array"
            if is_stl_smart_ptr(val.type):
                inner = unwrap_stl_smart_ptr(val)
                if inner is not None:
                    addr = int(inner)
                    return "NULL" if addr == 0 else hex(addr)
            return f"struct {struct_display_name(t)}"

        return str(val)
    except Exception:
        return "?"
