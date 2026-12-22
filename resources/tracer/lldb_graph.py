"""Frame/global symbol collection, array/grid extraction, and BFS pointer-graph discovery for LLDB."""

import os

import lldb

from lldb_types import (
    MAX_ARRAY_LEN,
    MAX_GRID_DIM,
    MAX_STRUCT_ARRAY_LEN,
    extract_primitive_array,
    extract_stl_array,
    extract_stl_vector,
    extract_struct_element_fields,
    format_scalar,
    format_scalar_value,
    is_char_type,
    is_primitive_scalar_type,
    is_stl_array,
    is_stl_smart_ptr,
    is_stl_type,
    is_stl_vector,
    is_struct_ptr_type,
    norm_hex,
    strip_type,
    struct_display_name,
    unwrap_stl_smart_ptr,
)
from lldb_xray import record_struct_layout
from tracer_common import SIBLING_LEN_FIELDS


def extract_primitive_grid(val):
    try:
        t = strip_type(val.GetType())
        if t is None or not t.IsValid() or t.GetTypeClass() != lldb.eTypeClassArray:
            return None
        row_t = strip_type(t.GetArrayElementType())
        if row_t is None or not row_t.IsValid() or row_t.GetTypeClass() != lldb.eTypeClassArray:
            return None
        elem_t = strip_type(row_t.GetArrayElementType())
        if not is_primitive_scalar_type(elem_t):
            return None
        rows = int(val.GetNumChildren())
        if rows <= 0 or rows > MAX_GRID_DIM:
            return None
        first_row = val.GetChildAtIndex(0)
        cols = int(first_row.GetNumChildren()) if first_row and first_row.IsValid() else 0
        if cols <= 0 or cols > MAX_GRID_DIM:
            return None
        values = []
        for r in range(rows):
            rv = val.GetChildAtIndex(r)
            values.append([str(format_scalar_value(rv.GetChildAtIndex(c), elem_t)) for c in range(cols)])
        return rows, cols, values
    except Exception:
        return None


def _is_int_type(t):
    if t is None or not t.IsValid():
        return False
    tc = t.GetTypeClass()
    if tc != lldb.eTypeClassBuiltin:
        return False
    return t.GetBasicType() not in (
        lldb.eBasicTypeVoid,
        lldb.eBasicTypeNullPtr,
        lldb.eBasicTypeFloat,
        lldb.eBasicTypeDouble,
        lldb.eBasicTypeLongDouble,
        lldb.eBasicTypeHalf,
        lldb.eBasicTypeInvalid,
    )


def extract_sibling_ptr_arrays(struct_val, prefix_name, process, target):
    """Safely read dynamic primitive & struct arrays inside wrapper structs (Stack, SlotMap, etc.)."""
    prim_out = []
    struct_out = []
    try:
        st = strip_type(struct_val.GetType())
        if st is None or not st.IsValid() or st.GetTypeClass() not in (lldb.eTypeClassStruct, lldb.eTypeClassClass) or is_stl_type(st):
            return prim_out, struct_out

        int_fields = {}
        prim_ptrs = []
        struct_ptrs = []
        for i in range(struct_val.GetNumChildren()):
            ch = struct_val.GetChildAtIndex(i)
            if ch is None or not ch.IsValid():
                continue
            fname = ch.GetName()
            if not fname:
                continue
            ft = strip_type(ch.GetType())
            if _is_int_type(ft):
                int_fields[fname.lower()] = int(ch.GetValueAsSigned(0))
            elif ft.GetTypeClass() == lldb.eTypeClassPointer:
                elem_t = strip_type(ft.GetPointeeType())
                if is_primitive_scalar_type(elem_t) and not is_char_type(elem_t):
                    prim_ptrs.append((fname, ch, elem_t))
                elif elem_t.GetTypeClass() in (lldb.eTypeClassStruct, lldb.eTypeClassClass) and not is_stl_type(elem_t):
                    struct_ptrs.append((fname, ch, elem_t))

        if not prim_ptrs and not struct_ptrs:
            return prim_out, struct_out

        chosen_len = None
        for key in SIBLING_LEN_FIELDS:
            if key in int_fields:
                v = int_fields[key]
                if 0 < v <= MAX_ARRAY_LEN:
                    chosen_len = v
                    break
        if chosen_len is None and "top" in int_fields:
            v = int_fields["top"] + 1
            if 0 < v <= MAX_ARRAY_LEN:
                chosen_len = v
        if chosen_len is None or target is None or not target.IsValid():
            return prim_out, struct_out

        for pname, pval, elem_t in prim_ptrs:
            addr = int(pval.GetValueAsUnsigned(0))
            if addr < 0x1000:
                continue
            elem_sz = max(1, int(elem_t.GetByteSize()))
            if process is not None:
                err = lldb.SBError()
                process.ReadMemory(addr, chosen_len * elem_sz, err)
                if not err.Success():
                    continue
            vals = [
                format_scalar_value(
                    target.CreateValueFromAddress(f"_p{i}", lldb.SBAddress(addr + i * elem_sz, target), elem_t),
                    elem_t,
                )
                for i in range(chosen_len)
            ]
            prim_out.append((f"{prefix_name}{pname}", vals))

        struct_len = min(chosen_len, MAX_STRUCT_ARRAY_LEN)
        for pname, pval, elem_t in struct_ptrs:
            addr = int(pval.GetValueAsUnsigned(0))
            if addr < 0x1000:
                continue
            elem_sz = max(1, int(elem_t.GetByteSize()))
            if process is not None:
                err = lldb.SBError()
                process.ReadMemory(addr, struct_len * elem_sz, err)
                if not err.Success():
                    continue
            elems = [
                extract_struct_element_fields(
                    target.CreateValueFromAddress(f"_s{i}", lldb.SBAddress(addr + i * elem_sz, target), elem_t),
                    process,
                    target,
                )
                for i in range(struct_len)
            ]
            struct_out.append((f"{prefix_name}{pname}", struct_display_name(elem_t), elems))
    except Exception:
        pass
    return prim_out, struct_out


def can_deref_struct(ptr_val, process):
    try:
        if ptr_val is None or not ptr_val.IsValid():
            return None
        addr = int(ptr_val.GetValueAsUnsigned(0))
        if addr < 0x1000:
            return None
        t = strip_type(ptr_val.GetType())
        if t.GetTypeClass() == lldb.eTypeClassPointer and is_stl_type(t.GetPointeeType()):
            return None
        # Probe 1 byte so dangling/unmapped pointers never emit bogus graph nodes.
        if process is not None:
            err = lldb.SBError()
            data = process.ReadMemory(addr, 1, err)
            if not err.Success() or not data:
                return None
        deref = ptr_val.Dereference()
        if deref is None or not deref.IsValid() or not deref.GetError().Success():
            return None
        return deref
    except Exception:
        return None


def _sbval_file_path(val):
    try:
        decl = val.GetDeclaration()
        if decl and decl.IsValid():
            fs = decl.GetFileSpec()
            if fs and fs.IsValid() and fs.GetFilename():
                return os.path.join(fs.GetDirectory() or "", fs.GetFilename())
    except Exception:
        pass
    return ""


def collect_frame_symbols(frame, process, target, struct_layouts):
    args = {}
    locals_map = {}
    arg_addrs = {}
    local_addrs = {}
    struct_ptrs = []
    arrays = []
    grids = []
    struct_arrays = []
    seen = set()

    if frame is None or not frame.IsValid():
        return args, locals_map, arg_addrs, local_addrs, struct_ptrs, arrays, grids, struct_arrays

    try:
        val_list = frame.GetVariables(True, True, False, True)
    except Exception:
        return args, locals_map, arg_addrs, local_addrs, struct_ptrs, arrays, grids, struct_arrays

    for i in range(val_list.GetSize()):
        val = val_list.GetValueAtIndex(i)
        if val is None or not val.IsValid():
            continue
        name = val.GetName()
        if not name or name.startswith("__") or name in seen:
            continue
        seen.add(name)

        formatted = format_scalar(val, process, target)
        addr_str = ""
        try:
            la = val.GetLoadAddress()
            if la is not None and la != lldb.LLDB_INVALID_ADDRESS and la != 0:
                addr_str = norm_hex(la)
        except Exception:
            addr_str = ""

        is_arg = val.GetValueType() == lldb.eValueTypeVariableArgument
        if is_arg:
            args[name] = formatted
            if addr_str:
                arg_addrs[name] = addr_str
        else:
            locals_map[name] = formatted
            if addr_str:
                local_addrs[name] = addr_str

        st = strip_type(val.GetType())
        if st is None or not st.IsValid():
            continue
        tc = st.GetTypeClass()
        if tc == lldb.eTypeClassPointer:
            record_struct_layout(strip_type(st.GetPointeeType()), struct_layouts)
        elif tc in (lldb.eTypeClassStruct, lldb.eTypeClassClass):
            record_struct_layout(st, struct_layouts)
        elif tc == lldb.eTypeClassArray:
            record_struct_layout(strip_type(st.GetArrayElementType()), struct_layouts)

        if is_struct_ptr_type(st):
            addr = int(val.GetValueAsUnsigned(0))
            if addr >= 0x1000:
                struct_ptrs.append((name, val))
                deref = can_deref_struct(val, process)
                if deref is not None:
                    dst = strip_type(deref.GetType())
                    dst_name = struct_display_name(dst)
                    has_self_ptr = False
                    has_child_ptr = False
                    for fi in range(deref.GetNumChildren()):
                        fld = deref.GetChildAtIndex(fi)
                        if fld is None or not fld.IsValid() or not fld.GetName():
                            continue
                        if is_struct_ptr_type(fld.GetType()):
                            has_child_ptr = True
                            if struct_display_name(strip_type(fld.GetType()).GetPointeeType()) == dst_name:
                                has_self_ptr = True
                    if not has_child_ptr:
                        for fi in range(deref.GetNumChildren()):
                            fld = deref.GetChildAtIndex(fi)
                            if fld is None or not fld.IsValid() or not fld.GetName():
                                continue
                            arr_vals = extract_primitive_array(fld)
                            if arr_vals is not None:
                                arrays.append((f"{name}->{fld.GetName()}", arr_vals))
                            g_res = extract_primitive_grid(fld)
                            if g_res is not None:
                                grids.append((f"{name}->{fld.GetName()}", g_res))
                    if not has_self_ptr:
                        p_arrs, s_arrs = extract_sibling_ptr_arrays(deref, f"{name}->", process, target)
                        arrays.extend(p_arrs)
                        struct_arrays.extend(s_arrs)
        elif tc in (lldb.eTypeClassStruct, lldb.eTypeClassClass):
            if is_stl_smart_ptr(val.GetType()):
                inner = unwrap_stl_smart_ptr(val)
                if inner is not None and int(inner.GetValueAsUnsigned(0)) >= 0x1000:
                    struct_ptrs.append((name, inner))
            elif is_stl_vector(val.GetType()):
                v_data, elem_t = extract_stl_vector(val, process, target)
                if isinstance(v_data, list):
                    if elem_t is not None and is_struct_ptr_type(elem_t):
                        for idx, pv in v_data:
                            if int(pv.GetValueAsUnsigned(0)) >= 0x1000:
                                struct_ptrs.append((f"{name}[{idx}]", pv))
                    elif elem_t is not None and elem_t.GetTypeClass() in (lldb.eTypeClassStruct, lldb.eTypeClassClass) and not is_stl_type(elem_t):
                        if len(v_data) > 0:
                            struct_arrays.append((name, struct_display_name(elem_t), v_data))
                    elif len(v_data) > 0:
                        arrays.append((name, v_data))
            elif is_stl_array(val.GetType()):
                arr_vals = extract_stl_array(val)
                if arr_vals is not None:
                    arrays.append((name, arr_vals))
            elif not is_stl_type(st):
                for fi in range(val.GetNumChildren()):
                    fld = val.GetChildAtIndex(fi)
                    if fld is None or not fld.IsValid() or not fld.GetName():
                        continue
                    ft = strip_type(fld.GetType())
                    if is_struct_ptr_type(ft):
                        if int(fld.GetValueAsUnsigned(0)) >= 0x1000:
                            struct_ptrs.append((f"{name}.{fld.GetName()}", fld))
                    elif ft.GetTypeClass() == lldb.eTypeClassArray:
                        arr_vals = extract_primitive_array(fld)
                        if arr_vals is not None:
                            arrays.append((f"{name}.{fld.GetName()}", arr_vals))
                        else:
                            g_res = extract_primitive_grid(fld)
                            if g_res is not None:
                                grids.append((f"{name}.{fld.GetName()}", g_res))
                            else:
                                et = strip_type(ft.GetArrayElementType())
                                if et.GetTypeClass() in (lldb.eTypeClassStruct, lldb.eTypeClassClass) and not is_stl_type(et):
                                    cnt = min(int(fld.GetNumChildren()), MAX_STRUCT_ARRAY_LEN)
                                    elems = [extract_struct_element_fields(fld.GetChildAtIndex(k), process, target) for k in range(cnt)]
                                    struct_arrays.append((f"{name}.{fld.GetName()}", struct_display_name(et), elems))
                p_arrs, s_arrs = extract_sibling_ptr_arrays(val, f"{name}.", process, target)
                arrays.extend(p_arrs)
                struct_arrays.extend(s_arrs)
        elif tc == lldb.eTypeClassArray:
            elem_t = strip_type(st.GetArrayElementType())
            if is_struct_ptr_type(elem_t):
                cap = min(int(val.GetNumChildren()), MAX_ARRAY_LEN)
                for k in range(cap):
                    ev = val.GetChildAtIndex(k)
                    if ev and ev.IsValid() and int(ev.GetValueAsUnsigned(0)) >= 0x1000:
                        struct_ptrs.append((f"{name}[{k}]", ev))
            elif elem_t.GetTypeClass() in (lldb.eTypeClassStruct, lldb.eTypeClassClass) and not is_stl_type(elem_t):
                cnt = min(int(val.GetNumChildren()), MAX_STRUCT_ARRAY_LEN)
                elems = [extract_struct_element_fields(val.GetChildAtIndex(k), process, target) for k in range(cnt)]
                struct_arrays.append((name, struct_display_name(elem_t), elems))
            else:
                arr_vals = extract_primitive_array(val)
                if arr_vals is not None:
                    arrays.append((name, arr_vals))
                else:
                    g_res = extract_primitive_grid(val)
                    if g_res is not None:
                        grids.append((name, g_res))

    return args, locals_map, arg_addrs, local_addrs, struct_ptrs, arrays, grids, struct_arrays


def collect_global_seeds(frame, target, process, is_user_file_fn):
    struct_ptrs = []
    arrays = []
    grids = []
    struct_arrays = []
    seen = set()
    if frame is None or not frame.IsValid():
        return struct_ptrs, arrays, grids, struct_arrays
    try:
        globals_list = frame.GetVariables(False, False, True, False)
    except Exception:
        return struct_ptrs, arrays, grids, struct_arrays

    for i in range(globals_list.GetSize()):
        val = globals_list.GetValueAtIndex(i)
        if val is None or not val.IsValid():
            continue
        name = val.GetName()
        if not name or name.startswith("_") or name in seen:
            continue
        fpath = _sbval_file_path(val)
        if fpath and not is_user_file_fn(fpath):
            continue
        seen.add(name)
        st = strip_type(val.GetType())
        if st is None or not st.IsValid():
            continue
        if is_struct_ptr_type(st):
            if int(val.GetValueAsUnsigned(0)) >= 0x1000:
                struct_ptrs.append((f"global.{name}", val))
        elif st.GetTypeClass() == lldb.eTypeClassArray:
            elem_t = strip_type(st.GetArrayElementType())
            if is_struct_ptr_type(elem_t):
                cap = min(int(val.GetNumChildren()), MAX_ARRAY_LEN)
                for k in range(cap):
                    ev = val.GetChildAtIndex(k)
                    if ev and ev.IsValid() and int(ev.GetValueAsUnsigned(0)) >= 0x1000:
                        struct_ptrs.append((f"global.{name}[{k}]", ev))
            elif elem_t.GetTypeClass() in (lldb.eTypeClassStruct, lldb.eTypeClassClass) and not is_stl_type(elem_t):
                cnt = min(int(val.GetNumChildren()), MAX_STRUCT_ARRAY_LEN)
                elems = [extract_struct_element_fields(val.GetChildAtIndex(k), process, target) for k in range(cnt)]
                struct_arrays.append({
                    "name": name,
                    "scope": "global",
                    "elementType": struct_display_name(elem_t),
                    "elements": elems,
                })
            else:
                arr_vals = extract_primitive_array(val)
                if arr_vals is not None:
                    arrays.append({"name": name, "scope": "global", "values": arr_vals})
                else:
                    g_res = extract_primitive_grid(val)
                    if g_res is not None:
                        r_cnt, c_cnt, g_vals = g_res
                        grids.append({"name": name, "scope": "global", "rows": r_cnt, "cols": c_cnt, "values": g_vals})
    return struct_ptrs, arrays, grids, struct_arrays


def discover_graph(seed_entries, max_nodes, process, target, struct_layouts):
    pointers = {}
    roots = []
    nodes = {}
    raw_edges = []
    visited = set()
    queue = []

    for label, ptr_val in seed_entries:
        deref = can_deref_struct(ptr_val, process)
        if deref is None:
            continue
        addr_hex = hex(int(ptr_val.GetValueAsUnsigned(0)))
        if addr_hex not in pointers:
            pointers[addr_hex] = []
        if label not in pointers[addr_hex]:
            pointers[addr_hex].append(label)
        if addr_hex not in roots:
            roots.append(addr_hex)
        if addr_hex not in visited:
            visited.add(addr_hex)
            queue.append((addr_hex, ptr_val, deref))

    idx = 0
    while idx < len(queue) and len(nodes) < max_nodes:
        addr_hex, _, deref = queue[idx]
        idx += 1

        st = strip_type(deref.GetType())
        record_struct_layout(st, struct_layouts)
        node_type = struct_display_name(st)
        fields_dict = {}
        null_edges = []

        for fi in range(deref.GetNumChildren()):
            fval = deref.GetChildAtIndex(fi)
            if fval is None or not fval.IsValid():
                continue
            fname = fval.GetName()
            if not fname:
                continue
            ft = strip_type(fval.GetType())

            if is_struct_ptr_type(ft):
                target_addr = int(fval.GetValueAsUnsigned(0))
                if target_addr == 0:
                    null_edges.append(fname)
                else:
                    target_deref = can_deref_struct(fval, process)
                    if target_deref is not None:
                        target_hex = hex(target_addr)
                        raw_edges.append({"from": addr_hex, "to": target_hex, "label": fname})
                        if target_hex not in visited and len(visited) < max_nodes:
                            visited.add(target_hex)
                            queue.append((target_hex, fval, target_deref))
                continue

            if is_stl_smart_ptr(fval.GetType()):
                inner = unwrap_stl_smart_ptr(fval)
                if inner is not None:
                    target_addr = int(inner.GetValueAsUnsigned(0))
                    if target_addr == 0:
                        null_edges.append(fname)
                    else:
                        target_deref = can_deref_struct(inner, process)
                        if target_deref is not None:
                            target_hex = hex(target_addr)
                            raw_edges.append({"from": addr_hex, "to": target_hex, "label": fname})
                            if target_hex not in visited and len(visited) < max_nodes:
                                visited.add(target_hex)
                                queue.append((target_hex, inner, target_deref))
                continue

            if ft.GetTypeClass() == lldb.eTypeClassArray:
                elem_t = strip_type(ft.GetArrayElementType())
                if is_struct_ptr_type(elem_t):
                    cap = min(int(fval.GetNumChildren()), MAX_ARRAY_LEN)
                    for k in range(cap):
                        ev = fval.GetChildAtIndex(k)
                        target_addr = int(ev.GetValueAsUnsigned(0))
                        if target_addr != 0:
                            target_deref = can_deref_struct(ev, process)
                            if target_deref is not None:
                                target_hex = hex(target_addr)
                                raw_edges.append({"from": addr_hex, "to": target_hex, "label": f"{fname}[{k}]"})
                                if target_hex not in visited and len(visited) < max_nodes:
                                    visited.add(target_hex)
                                    queue.append((target_hex, ev, target_deref))
                    continue

            fields_dict[fname] = format_scalar(fval, process, target)

        nodes[addr_hex] = {
            "addr": addr_hex,
            "type": node_type,
            "fields": fields_dict,
            "nullEdges": null_edges,
        }

    valid_roots = [r for r in roots if r in nodes]
    valid_edges = [e for e in raw_edges if e["from"] in nodes and e["to"] in nodes]
    valid_pointers = {k: v for k, v in pointers.items() if k in nodes}

    return valid_pointers, {
        "roots": valid_roots,
        "nodes": nodes,
        "edges": valid_edges,
    }
