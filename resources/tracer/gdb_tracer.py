"""GDB Python entry point for C-Viz Studio step-by-step execution tracing."""

import gdb
import json
import os
import sys
import tempfile

sys.dont_write_bytecode = True
_THIS_DIR = os.path.dirname(os.path.abspath(__file__))
if _THIS_DIR not in sys.path:
    sys.path.insert(0, _THIS_DIR)

from tracer_graph import collect_frame_symbols, collect_global_seeds, discover_graph
from tracer_xray import MemLogTracker, capture_registers, detect_abi, detect_arch, read_frame_sp_bp


def _norm_path(path):
    """Normalize slash direction and Windows drive/path casing for reliable comparisons."""
    return os.path.normcase(os.path.normpath(os.path.abspath(path)))


_TMP_DIR = tempfile.gettempdir()
SRC_PATH = os.path.abspath(os.environ.get("CVIZ_SRC", "")) if os.environ.get("CVIZ_SRC") else ""
PROJECT_DIR = os.path.abspath(os.environ.get("CVIZ_PROJECT_DIR", "")) if os.environ.get("CVIZ_PROJECT_DIR") else ""
OUT_PATH = os.environ.get("CVIZ_OUT", os.path.join(_TMP_DIR, "cviz_trace.json"))
STDOUT_PATH = os.environ.get("CVIZ_STDOUT", os.path.join(_TMP_DIR, "cviz_stdout.txt"))
MEMLOG_PATH = os.environ.get("CVIZ_MEMLOG", "")
MAX_STEPS = int(os.environ.get("CVIZ_MAX_STEPS", "400"))
MAX_NODES = int(os.environ.get("CVIZ_MAX_NODES", "80"))
MAX_STACK_DEPTH = 64
SRC_BASENAME = os.path.basename(SRC_PATH) if SRC_PATH else ""
_SRC_NORM = _norm_path(SRC_PATH) if SRC_PATH else ""
_PROJECT_NORM = _norm_path(PROJECT_DIR) if PROJECT_DIR else ""
_PROJECT_PREFIX = (_PROJECT_NORM.rstrip(os.sep) + os.sep) if _PROJECT_NORM else ""
_SRC_BASE_NORM = os.path.normcase(SRC_BASENAME) if SRC_BASENAME else ""

stop_signal = None
exited = False
exit_code = 0
struct_layouts = {}
memlog = MemLogTracker(MEMLOG_PATH)


def _on_stop(event):
    global stop_signal
    if isinstance(event, gdb.SignalEvent):
        stop_signal = event.stop_signal


def _on_exited(event):
    global exited, exit_code
    exited = True
    exit_code = getattr(event, "exit_code", 0)


gdb.events.stop.connect(_on_stop)
gdb.events.exited.connect(_on_exited)


def _read_stdout():
    try:
        with open(STDOUT_PATH, "r", encoding="utf-8", errors="replace") as f:
            return f.read()
    except OSError:
        return ""


def _is_user_file(filename):
    if not filename:
        return False
    try:
        norm_f = _norm_path(filename)
        if _SRC_NORM and norm_f == _SRC_NORM:
            return True
        if _PROJECT_NORM and (norm_f == _PROJECT_NORM or norm_f.startswith(_PROJECT_PREFIX)):
            return True
    except OSError:
        pass
    return bool(_SRC_BASE_NORM) and os.path.normcase(os.path.basename(filename)) == _SRC_BASE_NORM


def _frame_source_info(frame):
    try:
        sal = frame.find_sal()
        if sal and sal.symtab:
            fname = sal.symtab.fullname() or sal.symtab.filename
            return fname, sal.line
    except gdb.error:
        pass
    return None, 0


def _capture_snapshot(step_idx, event="step", error_msg=None):
    stack = []
    arrays = []
    grids = []
    struct_arrays = []
    frame_seeds = []

    try:
        frame = gdb.newest_frame()
    except gdb.error:
        frame = None

    top_line = 0
    top_file = ""
    top_func = ""
    depth = 0
    user_frame_for_globals = None

    while frame is not None and depth < MAX_STACK_DEPTH:
        fname, line = _frame_source_info(frame)
        func_name = frame.name() or "?"

        if _is_user_file(fname):
            abs_fname = os.path.abspath(fname) if fname else ""
            if user_frame_for_globals is None:
                user_frame_for_globals = frame
            if not top_func:
                top_func = func_name
                top_line = line
                top_file = abs_fname
            fr_rsp, fr_rbp = read_frame_sp_bp(frame)
            args, locals_map, arg_addrs, local_addrs, sptrs, farrays, fgrids, fsarrays = collect_frame_symbols(
                frame, struct_layouts
            )
            stack.append({
                "func": func_name,
                "file": abs_fname,
                "line": line,
                "rsp": fr_rsp,
                "rbp": fr_rbp,
                "args": args,
                "locals": locals_map,
                "argAddrs": arg_addrs,
                "localAddrs": local_addrs,
            })
            frame_seeds.append((func_name, sptrs))
            for aname, avals in farrays:
                arrays.append({"name": aname, "scope": func_name, "values": avals})
            for gname, (r_cnt, c_cnt, g_vals) in fgrids:
                grids.append({"name": gname, "scope": func_name, "rows": r_cnt, "cols": c_cnt, "values": g_vals})
            for sname, stype, selems in fsarrays:
                struct_arrays.append({"name": sname, "scope": func_name, "elementType": stype, "elements": selems})
            if func_name == "main":
                break
        elif event == "sigsegv" and depth == 0:
            stack.append({
                "func": func_name,
                "file": fname or "",
                "line": line,
                "args": {},
                "locals": {},
            })

        frame = frame.older()
        depth += 1

    ordered_seeds = []
    if user_frame_for_globals is not None:
        g_ptrs, g_arrays, g_grids, g_sarrays = collect_global_seeds(user_frame_for_globals, _is_user_file)
        ordered_seeds.extend(g_ptrs)
        arrays.extend(g_arrays)
        grids.extend(g_grids)
        struct_arrays.extend(g_sarrays)

    for func_name, sptrs in reversed(frame_seeds):
        for var_name, ptr_val in sptrs:
            ordered_seeds.append((f"{func_name}.{var_name}", ptr_val))

    pointers, graph = discover_graph(ordered_seeds, MAX_NODES, struct_layouts)
    regs = capture_registers(user_frame_for_globals)
    mem_stats = memlog.drain(step_idx, top_file or SRC_PATH, top_line)

    return {
        "step": step_idx,
        "line": top_line,
        "file": top_file or SRC_PATH,
        "func": top_func or "main",
        "event": event,
        "errorMsg": error_msg,
        "stdout": _read_stdout(),
        "stack": stack,
        "pointers": pointers,
        "arrays": arrays,
        "grids": grids,
        "structArrays": struct_arrays,
        "graph": graph,
        "registers": regs,
        "memory": mem_stats,
    }


def _describe_signal(sig_name):
    desc = {
        "SIGSEGV": "Segmentation Fault (SIGSEGV): Invalid memory access (likely NULL or dangling pointer dereference).",
        "SIGABRT": "Program Aborted (SIGABRT): Assertion failed or heap corruption detected.",
        "SIGFPE": "Arithmetic Exception (SIGFPE): Division by zero or floating-point error.",
        "SIGBUS": "Bus Error (SIGBUS): Misaligned or invalid memory access.",
    }
    base = desc.get(sig_name, f"Program stopped with signal {sig_name}.")
    try:
        si_addr = gdb.parse_and_eval("$_siginfo._sifields._sigfault.si_addr")
        addr_int = int(si_addr)
        if sig_name == "SIGSEGV":
            if addr_int == 0:
                return "Segmentation Fault (SIGSEGV): Dereferenced NULL pointer (0x0)."
            if addr_int < 0x1000:
                return f"Segmentation Fault (SIGSEGV): Dereferenced NULL struct pointer (fault address {hex(addr_int)})."
            return f"Segmentation Fault (SIGSEGV): Invalid memory access at {hex(addr_int)}."
    except (gdb.error, ValueError, TypeError):
        pass
    return base


def _read_source_line(filename, line_no):
    if not filename or line_no <= 0:
        return ""
    try:
        with open(filename, "r", encoding="utf-8", errors="replace") as f:
            for idx, ln in enumerate(f, start=1):
                if idx == line_no:
                    return ln.strip()
    except OSError:
        pass
    return ""


def _in_user_code():
    try:
        frame = gdb.newest_frame()
        fname, line = _frame_source_info(frame)
        return _is_user_file(fname) and line > 0
    except gdb.error:
        return False


def _has_user_frame_in_stack():
    try:
        frame = gdb.newest_frame()
        depth = 0
        while frame is not None and depth < MAX_STACK_DEPTH:
            fname, _ = _frame_source_info(frame)
            if _is_user_file(fname):
                return True
            frame = frame.older()
            depth += 1
    except gdb.error:
        pass
    return False


def main():
    global stop_signal, exited
    steps = []
    truncated = False

    try:
        with open(STDOUT_PATH, "w", encoding="utf-8"):
            pass
    except OSError:
        pass
    memlog.reset_file()

    try:
        gdb.execute("set pagination off", to_string=True)
        gdb.execute("set confirm off", to_string=True)
        gdb.execute("set print elements 64", to_string=True)
        gdb.execute("set print null-stop on", to_string=True)
        gdb.execute("skip -gfi /usr/*", to_string=True)
        gdb.execute("skip -gfi /lib*", to_string=True)
        for skip_pat in (
            "*/ucrt64/include/*",
            "*ucrt64*include*",
            "*/mingw*/include/*",
            "*mingw*include*",
            "*/clang64/include/*",
            "*/clangarm64/include/*",
            "*clangarm64*include*",
            "*/include/c++/*",
            "*include*c++*",
            "*/lib/gcc/*",
            "*/lib/clang/*",
            '"*/Windows Kits/*"',
        ):
            try:
                gdb.execute(f"skip -gfi {skip_pat}", to_string=True)
            except gdb.error:
                pass
        gdb.execute("skip -gfi *unbuf.h", to_string=True)
        gdb.execute("skip -gfi *cviz_cpp_memhook.cpp", to_string=True)
        gdb.execute("tbreak main", to_string=True)
        # Native MinGW GDB has no /bin/sh for redirection; unbuf.h redirects stdio on _WIN32.
        if os.name == "nt":
            gdb.execute("run", to_string=True)
        else:
            gdb.execute(f'run > "{STDOUT_PATH}" 2>&1', to_string=True)
        memlog.skip_pre_main()
    except gdb.error as exc:
        steps.append({
            "step": 0,
            "line": 1,
            "file": SRC_PATH,
            "func": "main",
            "event": "sigsegv",
            "errorMsg": f"Failed to start program: {exc}",
            "stdout": _read_stdout(),
            "stack": [],
            "pointers": {},
            "arrays": [],
            "grids": [],
            "structArrays": [],
            "graph": {"roots": [], "nodes": {}, "edges": []},
        })
        with open(OUT_PATH, "w", encoding="utf-8") as f:
            json.dump({"steps": steps, "truncated": False, "structLayouts": struct_layouts}, f)
        return

    detected_arch = detect_arch()
    detected_abi = detect_abi()
    try:
        cur_frame = gdb.newest_frame()
        detected_arch = detect_arch(cur_frame)
        detected_abi = detect_abi(cur_frame)
    except gdb.error:
        pass

    last_valid_snap = None
    non_user_hops = 0
    main_saw_return = False

    while not exited:
        if stop_signal is not None:
            sig = stop_signal
            stop_signal = None
            if sig in ("SIGSEGV", "SIGABRT", "SIGFPE", "SIGBUS"):
                err_msg = _describe_signal(sig)
                snap = _capture_snapshot(len(steps), event="sigsegv", error_msg=err_msg)
                if not snap["graph"]["nodes"] and last_valid_snap is not None:
                    snap["graph"] = last_valid_snap["graph"]
                    snap["pointers"] = last_valid_snap["pointers"]
                steps.append(snap)
                break

        if not _in_user_code():
            if not _has_user_frame_in_stack():
                try:
                    gdb.execute("continue", to_string=True)
                except gdb.error:
                    exited = True
                break
            non_user_hops += 1
            if non_user_hops > 25:
                try:
                    gdb.execute("continue", to_string=True)
                except gdb.error:
                    exited = True
                break
            try:
                gdb.execute("finish", to_string=True)
            except gdb.error:
                try:
                    gdb.execute("step", to_string=True)
                except gdb.error:
                    exited = True
                    break
            continue

        non_user_hops = 0

        try:
            cur_frame = gdb.newest_frame()
            cur_func = cur_frame.name() or ""
            cur_fname, cur_line = _frame_source_info(cur_frame)
            if cur_func == "main":
                line_txt = _read_source_line(cur_fname, cur_line)
                if main_saw_return and line_txt == "}":
                    try:
                        gdb.execute("continue", to_string=True)
                    except gdb.error:
                        exited = True
                    break
                if line_txt.startswith("return ") or line_txt == "return;":
                    main_saw_return = True
        except gdb.error:
            pass

        if len(steps) >= MAX_STEPS:
            truncated = True
            snap = _capture_snapshot(
                len(steps),
                event="max_steps",
                error_msg=f"Execution paused at maxSteps limit ({MAX_STEPS}).",
            )
            steps.append(snap)
            break

        snap = _capture_snapshot(len(steps), event="step")
        last_valid_snap = snap
        steps.append(snap)

        try:
            gdb.execute("step", to_string=True)
        except gdb.error:
            break

    if exited and not truncated and (not steps or steps[-1]["event"] != "sigsegv"):
        if last_valid_snap is not None:
            exit_mem = memlog.drain(len(steps), last_valid_snap.get("file", SRC_PATH), last_valid_snap["line"])
            steps.append({
                "step": len(steps),
                "line": last_valid_snap["line"],
                "file": last_valid_snap.get("file", SRC_PATH),
                "func": last_valid_snap["func"],
                "event": "exit",
                "errorMsg": None,
                "stdout": _read_stdout(),
                "stack": [],
                "pointers": last_valid_snap["pointers"],
                "arrays": last_valid_snap["arrays"],
                "grids": last_valid_snap["grids"],
                "structArrays": last_valid_snap["structArrays"],
                "graph": last_valid_snap["graph"],
                "registers": {},
                "memory": exit_mem,
            })

    with open(OUT_PATH, "w", encoding="utf-8") as f:
        json.dump({
            "arch": detected_arch,
            "abi": detected_abi,
            "steps": steps,
            "truncated": truncated,
            "structLayouts": struct_layouts,
        }, f)


try:
    main()
except Exception:
    with open(OUT_PATH, "w", encoding="utf-8") as f:
        json.dump({
            "steps": [{
                "step": 0,
                "line": 1,
                "file": SRC_PATH,
                "func": "main",
                "event": "sigsegv",
                "errorMsg": "GDB tracer internal error.",
                "stdout": _read_stdout(),
                "stack": [],
                "pointers": {},
                "arrays": [],
                "grids": [],
                "structArrays": [],
                "graph": {"roots": [], "nodes": {}, "edges": []},
            }],
            "truncated": False,
        }, f)
