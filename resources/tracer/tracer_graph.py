"""Frame/global symbol collection, array/grid extraction, and BFS pointer-graph discovery."""

import gdb

from tracer_types import (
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
from tracer_xray import record_struct_layout

SIBLING_LEN_FIELDS = ("capacity", "cap", "size", "len", "length", "count", "n")


def extract_primitive_grid(val):
    try:
        t = strip_type(val.type)
        if t.code != gdb.TYPE_CODE_ARRAY:
            return None
        row_t = strip_type(t.target())
        if row_t.code != gdb.TYPE_CODE_ARRAY:
            return None
        elem_t = strip_type(row_t.target())
        if not is_primitive_scalar_type(elem_t):
            return None

        r_low, r_high = t.range()
        c_low, c_high = row_t.range()
        rows = max(0, r_high - r_low + 1)
        cols = max(0, c_high - c_low + 1)
        if rows <= 0 or cols <= 0 or rows > MAX_GRID_DIM or cols > MAX_GRID_DIM:
            return None

        values = []
        for r in range(rows):
            row_val = val[r_low + r]
            values.append([str(format_scalar_value(row_val[c_low + c], elem_t)) for c in range(cols)])
        return rows, cols, values
    except Exception:
        return None


def extract_sibling_ptr_arrays(struct_val, prefix_name):
    """Safely read dynamic primitive & struct arrays inside wrapper structs (Stack, SlotMap, etc.)."""
    prim_out = []
    struct_out = []
    try:
        st = strip_type(struct_val.type)
        if st.code != gdb.TYPE_CODE_STRUCT or is_stl_type(st):
            return prim_out, struct_out

        int_fields = {}
        prim_ptrs = []
        struct_ptrs = []
        for fld in st.fields():
            if not fld.name or getattr(fld, "artificial", False):
                continue
            ft = strip_type(fld.type)
            if ft.code == gdb.TYPE_CODE_INT:
                try:
                    int_fields[fld.name.lower()] = int(struct_val[fld])
                except (gdb.error, ValueError):
                    pass
            elif ft.code == gdb.TYPE_CODE_PTR:
                elem_t = strip_type(ft.target())
                if is_primitive_scalar_type(elem_t) and not is_char_type(elem_t):
                    prim_ptrs.append((fld.name, struct_val[fld], elem_t))
                elif elem_t.code == gdb.TYPE_CODE_STRUCT and not is_stl_type(elem_t):
                    struct_ptrs.append((fld.name, struct_val[fld], elem_t))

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

        if chosen_len is None:
            return prim_out, struct_out

        for pname, pval, elem_t in prim_ptrs:
            try:
                addr = int(pval)
                if addr < 0x1000:
                    continue
                (pval + 0).dereference().fetch_lazy()
                (pval + (chosen_len - 1)).dereference().fetch_lazy()
                vals = [format_scalar_value((pval + i).dereference(), elem_t) for i in range(chosen_len)]
                prim_out.append((f"{prefix_name}{pname}", vals))
            except (gdb.MemoryError, gdb.error, ValueError):
                continue

        struct_len = min(chosen_len, MAX_STRUCT_ARRAY_LEN)
        for pname, pval, elem_t in struct_ptrs:
            try:
                addr = int(pval)
                if addr < 0x1000:
                    continue
                (pval + 0).dereference().fetch_lazy()
                (pval + (struct_len - 1)).dereference().fetch_lazy()
                elems = [extract_struct_element_fields((pval + i).dereference()) for i in range(struct_len)]
                struct_out.append((f"{prefix_name}{pname}", struct_display_name(elem_t), elems))
            except (gdb.MemoryError, gdb.error, ValueError):
                continue
    except Exception:
        pass
    return prim_out, struct_out


def can_deref_struct(ptr_val):
    try:
        addr = int(ptr_val)
        if addr < 0x1000:
            return None
        t = strip_type(ptr_val.type)
        if t.code == gdb.TYPE_CODE_PTR and is_stl_type(t.target()):
            return None
        deref = ptr_val.dereference()
        deref.fetch_lazy()
        return deref
    except (gdb.MemoryError, gdb.error, ValueError):
        return None


def collect_frame_symbols(frame, struct_layouts):
    args = {}
    locals_map = {}
    arg_addrs = {}
    local_addrs = {}
    struct_ptrs = []
    arrays = []
    grids = []
    struct_arrays = []
    seen = set()

    try:
        block = frame.block()
    except (gdb.error, RuntimeError):
        return args, locals_map, arg_addrs, local_addrs, struct_ptrs, arrays, grids, struct_arrays

    while block is not None and not block.is_global and not block.is_static:
        for sym in block:
            if not (sym.is_argument or sym.is_variable):
                continue
            name = sym.name
            if not name or name.startswith("__") or name in seen:
                continue
            seen.add(name)
            try:
                val = sym.value(frame)
            except (gdb.error, RuntimeError):
                continue

            formatted = format_scalar(val)
            addr_str = ""
            try:
                if val.address is not None:
                    addr_str = norm_hex(int(val.address))
            except (gdb.error, ValueError):
                addr_str = ""

            if sym.is_argument:
                args[name] = formatted
                if addr_str:
                    arg_addrs[name] = addr_str
            else:
                locals_map[name] = formatted
                if addr_str:
                    local_addrs[name] = addr_str

            st = strip_type(val.type)
            if st.code == gdb.TYPE_CODE_PTR:
                record_struct_layout(strip_type(st.target()), struct_layouts)
            elif st.code == gdb.TYPE_CODE_STRUCT:
                record_struct_layout(st, struct_layouts)
            elif st.code == gdb.TYPE_CODE_ARRAY:
                record_struct_layout(strip_type(st.target()), struct_layouts)

            if is_struct_ptr_type(st):
                try:
                    addr = int(val)
                    if addr >= 0x1000:
                        struct_ptrs.append((name, val))
                        deref = can_deref_struct(val)
                        if deref is not None:
                            dst = strip_type(deref.type)
                            dst_name = struct_display_name(dst)
                            has_self_ptr = any(
                                is_struct_ptr_type(f.type) and struct_display_name(strip_type(f.type).target()) == dst_name
                                for f in dst.fields() if f.name
                            )
                            has_child_ptr = any(
                                is_struct_ptr_type(f.type) for f in dst.fields() if f.name
                            )
                            if not has_child_ptr:
                                for fld in dst.fields():
                                    if not fld.name or getattr(fld, "artificial", False):
                                        continue
                                    arr_vals = extract_primitive_array(deref[fld])
                                    if arr_vals is not None:
                                        arrays.append((f"{name}->{fld.name}", arr_vals))
                                    g_res = extract_primitive_grid(deref[fld])
                                    if g_res is not None:
                                        grids.append((f"{name}->{fld.name}", g_res))
                            if not has_self_ptr:
                                p_arrs, s_arrs = extract_sibling_ptr_arrays(deref, f"{name}->")
                                arrays.extend(p_arrs)
                                struct_arrays.extend(s_arrs)
                except (gdb.error, ValueError):
                    pass
            elif st.code == gdb.TYPE_CODE_STRUCT:
                if is_stl_smart_ptr(val.type):
                    inner = unwrap_stl_smart_ptr(val)
                    if inner is not None:
                        try:
                            if int(inner) >= 0x1000:
                                struct_ptrs.append((name, inner))
                        except (gdb.error, ValueError):
                            pass
                elif is_stl_vector(val.type):
                    v_data, elem_t = extract_stl_vector(val)
                    if isinstance(v_data, list):
                        if elem_t is not None and is_struct_ptr_type(elem_t):
                            for idx, pv in v_data:
                                try:
                                    p_deref = pv.dereference()
                                    if int(p_deref) >= 0x1000:
                                        struct_ptrs.append((f"{name}[{idx}]", p_deref))
                                except (gdb.error, ValueError):
                                    pass
                        elif elem_t is not None and elem_t.code == gdb.TYPE_CODE_STRUCT and not is_stl_type(elem_t):
                            if len(v_data) > 0:
                                struct_arrays.append((name, struct_display_name(elem_t), v_data))
                        elif len(v_data) > 0:
                            arrays.append((name, v_data))
                elif is_stl_array(val.type):
                    arr_vals = extract_stl_array(val)
                    if arr_vals is not None:
                        arrays.append((name, arr_vals))
                elif not is_stl_type(st):
                    try:
                        for fld in st.fields():
                            if not fld.name or getattr(fld, "artificial", False):
                                continue
                            ft = strip_type(fld.type)
                            if is_struct_ptr_type(ft):
                                fval = val[fld]
                                if int(fval) >= 0x1000:
                                    struct_ptrs.append((f"{name}.{fld.name}", fval))
                            elif ft.code == gdb.TYPE_CODE_ARRAY:
                                arr_vals = extract_primitive_array(val[fld])
                                if arr_vals is not None:
                                    arrays.append((f"{name}.{fld.name}", arr_vals))
                                else:
                                    g_res = extract_primitive_grid(val[fld])
                                    if g_res is not None:
                                        grids.append((f"{name}.{fld.name}", g_res))
                                    elif strip_type(ft.target()).code == gdb.TYPE_CODE_STRUCT and not is_stl_type(ft.target()):
                                        try:
                                            low, high = ft.range()
                                            cnt = min(max(0, high - low + 1), MAX_STRUCT_ARRAY_LEN)
                                            elems = [extract_struct_element_fields(val[fld][low + i]) for i in range(cnt)]
                                            struct_arrays.append((f"{name}.{fld.name}", struct_display_name(ft.target()), elems))
                                        except Exception:
                                            pass
                        p_arrs, s_arrs = extract_sibling_ptr_arrays(val, f"{name}.")
                        arrays.extend(p_arrs)
                        struct_arrays.extend(s_arrs)
                    except (gdb.error, ValueError):
                        pass
            elif st.code == gdb.TYPE_CODE_ARRAY:
                elem_t = strip_type(st.target())
                if is_struct_ptr_type(elem_t):
                    try:
                        low, high = st.range()
                        cap = min(high - low + 1, MAX_ARRAY_LEN)
                        for i in range(cap):
                            ev = val[low + i]
                            if int(ev) >= 0x1000:
                                struct_ptrs.append((f"{name}[{i}]", ev))
                    except (gdb.error, ValueError):
                        pass
                elif elem_t.code == gdb.TYPE_CODE_STRUCT and not is_stl_type(elem_t):
                    try:
                        low, high = st.range()
                        cnt = min(max(0, high - low + 1), MAX_STRUCT_ARRAY_LEN)
                        elems = [extract_struct_element_fields(val[low + i]) for i in range(cnt)]
                        struct_arrays.append((name, struct_display_name(elem_t), elems))
                    except Exception:
                        pass
                else:
                    arr_vals = extract_primitive_array(val)
                    if arr_vals is not None:
                        arrays.append((name, arr_vals))
                    else:
                        g_res = extract_primitive_grid(val)
                        if g_res is not None:
                            grids.append((name, g_res))

        block = block.superblock

    return args, locals_map, arg_addrs, local_addrs, struct_ptrs, arrays, grids, struct_arrays


def collect_global_seeds(frame, is_user_file_fn):
    struct_ptrs = []
    arrays = []
    grids = []
    struct_arrays = []
    seen = set()
    try:
        block = frame.block()
        while block is not None and not block.is_static and not block.is_global:
            block = block.superblock
        while block is not None:
            for sym in block:
                if not sym.is_variable:
                    continue
                if sym.symtab and not is_user_file_fn(sym.symtab.fullname() or sym.symtab.filename):
                    continue
                name = sym.name
                if not name or name.startswith("_") or name in seen:
                    continue
                seen.add(name)
                try:
                    val = sym.value()
                except (gdb.error, RuntimeError):
                    continue
                st = strip_type(val.type)
                if is_struct_ptr_type(st):
                    try:
                        if int(val) >= 0x1000:
                            struct_ptrs.append((f"global.{name}", val))
                    except (gdb.error, ValueError):
                        pass
                elif st.code == gdb.TYPE_CODE_ARRAY:
                    elem_t = strip_type(st.target())
                    if is_struct_ptr_type(elem_t):
                        try:
                            low, high = st.range()
                            cap = min(high - low + 1, MAX_ARRAY_LEN)
                            for i in range(cap):
                                ev = val[low + i]
                                if int(ev) >= 0x1000:
                                    struct_ptrs.append((f"global.{name}[{i}]", ev))
                        except (gdb.error, ValueError):
                            pass
                    elif elem_t.code == gdb.TYPE_CODE_STRUCT and not is_stl_type(elem_t):
                        try:
                            low, high = st.range()
                            cnt = min(max(0, high - low + 1), MAX_STRUCT_ARRAY_LEN)
                            elems = [extract_struct_element_fields(val[low + i]) for i in range(cnt)]
                            struct_arrays.append({
                                "name": name,
                                "scope": "global",
                                "elementType": struct_display_name(elem_t),
                                "elements": elems,
                            })
                        except Exception:
                            pass
                    else:
                        arr_vals = extract_primitive_array(val)
                        if arr_vals is not None:
                            arrays.append({"name": name, "scope": "global", "values": arr_vals})
                        else:
                            g_res = extract_primitive_grid(val)
                            if g_res is not None:
                                r_cnt, c_cnt, g_vals = g_res
                                grids.append({"name": name, "scope": "global", "rows": r_cnt, "cols": c_cnt, "values": g_vals})
            block = block.superblock
    except (gdb.error, RuntimeError):
        pass
    return struct_ptrs, arrays, grids, struct_arrays


def discover_graph(seed_entries, max_nodes, struct_layouts):
    pointers = {}
    roots = []
    nodes = {}
    raw_edges = []
    visited = set()
    queue = []

    for label, ptr_val in seed_entries:
        deref = can_deref_struct(ptr_val)
        if deref is None:
            continue
        addr_hex = hex(int(ptr_val))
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
        addr_hex, ptr_val, deref = queue[idx]
        idx += 1

        st = strip_type(deref.type)
        record_struct_layout(st, struct_layouts)
        node_type = struct_display_name(st)
        fields_dict = {}
        null_edges = []

        try:
            struct_fields = st.fields()
        except gdb.error:
            struct_fields = []

        for fld in struct_fields:
            fname = fld.name
            if not fname or getattr(fld, "artificial", False):
                continue
            try:
                fval = deref[fld]
            except (gdb.MemoryError, gdb.error):
                continue

            ft = strip_type(fld.type)

            if is_struct_ptr_type(ft):
                try:
                    target_addr = int(fval)
                except (gdb.error, ValueError):
                    continue
                if target_addr == 0:
                    null_edges.append(fname)
                else:
                    target_deref = can_deref_struct(fval)
                    if target_deref is not None:
                        target_hex = hex(target_addr)
                        raw_edges.append({
                            "from": addr_hex,
                            "to": target_hex,
                            "label": fname,
                        })
                        if target_hex not in visited and len(visited) < max_nodes:
                            visited.add(target_hex)
                            queue.append((target_hex, fval, target_deref))
                continue

            if is_stl_smart_ptr(fld.type):
                inner = unwrap_stl_smart_ptr(fval)
                if inner is not None:
                    try:
                        target_addr = int(inner)
                    except (gdb.error, ValueError):
                        target_addr = 0
                    if target_addr == 0:
                        null_edges.append(fname)
                    else:
                        target_deref = can_deref_struct(inner)
                        if target_deref is not None:
                            target_hex = hex(target_addr)
                            raw_edges.append({
                                "from": addr_hex,
                                "to": target_hex,
                                "label": fname,
                            })
                            if target_hex not in visited and len(visited) < max_nodes:
                                visited.add(target_hex)
                                queue.append((target_hex, inner, target_deref))
                continue

            if ft.code == gdb.TYPE_CODE_ARRAY:
                elem_t = strip_type(ft.target())
                if is_struct_ptr_type(elem_t):
                    try:
                        low, high = ft.range()
                        cap = min(high - low + 1, MAX_ARRAY_LEN)
                        for i in range(cap):
                            ev = fval[low + i]
                            target_addr = int(ev)
                            if target_addr != 0:
                                target_deref = can_deref_struct(ev)
                                if target_deref is not None:
                                    target_hex = hex(target_addr)
                                    raw_edges.append({
                                        "from": addr_hex,
                                        "to": target_hex,
                                        "label": f"{fname}[{i}]",
                                    })
                                    if target_hex not in visited and len(visited) < max_nodes:
                                        visited.add(target_hex)
                                        queue.append((target_hex, ev, target_deref))
                    except (gdb.MemoryError, gdb.error, ValueError):
                        pass
                    continue

            fields_dict[fname] = format_scalar(fval)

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
