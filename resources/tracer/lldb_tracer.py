"""LLDB Python entry point for C-Viz Studio step-by-step execution tracing on macOS."""

import json
import os
import signal
import sys
import tempfile

import lldb

sys.dont_write_bytecode = True
_THIS_DIR = os.path.dirname(os.path.abspath(__file__))
if _THIS_DIR not in sys.path:
    sys.path.insert(0, _THIS_DIR)

from lldb_graph import collect_frame_symbols, collect_global_seeds, discover_graph
from lldb_xray import MemLogTracker, capture_registers, detect_abi, detect_arch, read_frame_sp_bp


def _norm_path(path):
    # Resolve symlinks so macOS /tmp -> /private/tmp and /var -> /private/var match DWARF paths.
    return os.path.normcase(os.path.realpath(os.path.abspath(path)))


_TMP_DIR = tempfile.gettempdir()
BIN_PATH = os.path.abspath(os.environ.get("CVIZ_BIN", "")) if os.environ.get("CVIZ_BIN") else ""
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

struct_layouts = {}
memlog = MemLogTracker(MEMLOG_PATH)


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
        le = frame.GetLineEntry()
        if le and le.IsValid():
            fs = le.GetFileSpec()
            if fs and fs.IsValid() and fs.GetFilename():
                fname = os.path.join(fs.GetDirectory() or "", fs.GetFilename())
                return fname, int(le.GetLine())
    except Exception:
        pass
    return None, 0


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


def _in_user_code(thread):
    frame = thread.GetSelectedFrame()
    if frame is None or not frame.IsValid():
        return False
    fname, line = _frame_source_info(frame)
    return _is_user_file(fname) and line > 0


def _has_user_frame_in_stack(thread):
    limit = min(int(thread.GetNumFrames()), MAX_STACK_DEPTH)
    for i in range(limit):
        fr = thread.GetFrameAtIndex(i)
        fname, _ = _frame_source_info(fr)
        if _is_user_file(fname):
            return True
    return False


def _stop_crash_message(thread):
    """Map LLDB stop reason (POSIX signals + macOS Mach exceptions) to a friendly error message."""
    reason = thread.GetStopReason()
    if reason == lldb.eStopReasonSignal:
        sig_num = thread.GetStopReasonDataAtIndex(0) if thread.GetStopReasonDataCount() > 0 else 0
        if sig_num == signal.SIGSEGV:
            return "Segmentation Fault (SIGSEGV): Invalid memory access (likely NULL or dangling pointer dereference)."
        if sig_num == signal.SIGABRT:
            return "Program Aborted (SIGABRT): Assertion failed or heap corruption detected."
        if sig_num == signal.SIGFPE:
            return "Arithmetic Exception (SIGFPE): Division by zero or floating-point error."
        if sig_num == signal.SIGBUS:
            return "Bus Error (SIGBUS): Misaligned or invalid memory access."
        return None
    if reason == lldb.eStopReasonException:
        desc = (thread.GetStopDescription(256) or "").upper()
        if "EXC_BREAKPOINT" in desc or "EXC_MASK_BREAKPOINT" in desc:
            return None
        if "EXC_BAD_ACCESS" in desc:
            addr = thread.GetStopReasonDataAtIndex(1) if thread.GetStopReasonDataCount() > 1 else 0
            if addr == 0:
                return "Segmentation Fault (SIGSEGV): Dereferenced NULL pointer (0x0)."
            if 0 < addr < 0x1000:
                return f"Segmentation Fault (SIGSEGV): Dereferenced NULL struct pointer (fault address {hex(addr)})."
            return f"Segmentation Fault (SIGSEGV): Invalid memory access ({thread.GetStopDescription(128)})."
        if "EXC_ARITHMETIC" in desc:
            return "Arithmetic Exception (SIGFPE): Division by zero or floating-point error."
        if "EXC_CRASH" in desc:
            return f"Program Aborted (SIGABRT): {thread.GetStopDescription(128)}"
        if desc:
            return f"Program stopped with exception: {thread.GetStopDescription(128)}"
    return None


def _capture_snapshot(thread, process, target, step_idx, event="step", error_msg=None):
    stack = []
    arrays = []
    grids = []
    struct_arrays = []
    frame_seeds = []

    top_line = 0
    top_file = ""
    top_func = ""
    user_frame_for_globals = None
    limit = min(int(thread.GetNumFrames()), MAX_STACK_DEPTH)

    for depth in range(limit):
        frame = thread.GetFrameAtIndex(depth)
        if frame is None or not frame.IsValid():
            continue
        fname, line = _frame_source_info(frame)
        func_name = frame.GetFunctionName() or frame.GetDisplayFunctionName() or "?"
        # Normalize C++ names like "main()" if LLDB includes empty parens on plain C/C++ entry.
        if func_name == "main()":
            func_name = "main"

        if _is_user_file(fname):
            abs_fname = os.path.abspath(fname) if fname else ""
            if user_frame_for_globals is None:
                user_frame_for_globals = frame
            if not top_func:
                top_func = func_name
                top_line = line
                top_file = abs_fname
            fr_rsp, fr_rbp = read_frame_sp_bp(frame, target)
            args, locals_map, arg_addrs, local_addrs, sptrs, farrays, fgrids, fsarrays = collect_frame_symbols(
                frame, process, target, struct_layouts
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

    ordered_seeds = []
    if user_frame_for_globals is not None:
        g_ptrs, g_arrays, g_grids, g_sarrays = collect_global_seeds(
            user_frame_for_globals, target, process, _is_user_file
        )
        ordered_seeds.extend(g_ptrs)
        arrays.extend(g_arrays)
        grids.extend(g_grids)
        struct_arrays.extend(g_sarrays)

    for func_name, sptrs in reversed(frame_seeds):
        for var_name, ptr_val in sptrs:
            ordered_seeds.append((f"{func_name}.{var_name}", ptr_val))

    pointers, graph = discover_graph(ordered_seeds, MAX_NODES, process, target, struct_layouts)
    regs = capture_registers(user_frame_for_globals, target)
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


def _write_json(payload):
    with open(OUT_PATH, "w", encoding="utf-8") as f:
        json.dump(payload, f)


def _fail_payload(msg):
    return {
        "steps": [{
            "step": 0,
            "line": 1,
            "file": SRC_PATH,
            "func": "main",
            "event": "sigsegv",
            "errorMsg": msg,
            "stdout": _read_stdout(),
            "stack": [],
            "pointers": {},
            "arrays": [],
            "grids": [],
            "structArrays": [],
            "graph": {"roots": [], "nodes": {}, "edges": []},
        }],
        "truncated": False,
        "structLayouts": struct_layouts,
    }


def main():
    steps = []
    truncated = False

    try:
        with open(STDOUT_PATH, "w", encoding="utf-8"):
            pass
    except OSError:
        pass
    memlog.reset_file()

    if not BIN_PATH or not os.path.exists(BIN_PATH):
        _write_json(_fail_payload("Compiled binary missing for LLDB trace."))
        return

    dbg = getattr(lldb, "debugger", None)
    if dbg is None or not dbg.IsValid():
        dbg = lldb.SBDebugger.Create()
    dbg.SetAsync(False)

    dbg.HandleCommand("settings set target.process.thread.step-avoid-regexp ^std::|^__1::")
    dbg.HandleCommand(
        "settings set target.process.thread.step-avoid-libraries "
        "libc++.1.dylib libc++abi.dylib libSystem.B.dylib dyld"
    )

    err = lldb.SBError()
    target = dbg.CreateTarget(BIN_PATH, None, None, True, err)
    if target is None or not target.IsValid():
        _write_json(_fail_payload(f"LLDB failed to create target: {err.GetCString() or 'unknown error'}"))
        return

    bin_name = os.path.basename(BIN_PATH)
    bp = target.BreakpointCreateByName("main", bin_name)
    if not bp.IsValid() or bp.GetNumLocations() == 0:
        bp = target.BreakpointCreateByName("main")

    launch_info = lldb.SBLaunchInfo([])
    launch_info.SetEnvironmentEntries([f"{k}={v}" for k, v in os.environ.items()], True)
    launch_info.AddOpenFileAction(1, STDOUT_PATH, False, True)
    launch_info.AddDuplicateFileAction(1, 2)

    process = target.Launch(launch_info, err)
    if process is None or not process.IsValid() or err.Fail():
        _write_json(_fail_payload(f"Failed to start program in LLDB: {err.GetCString() or 'launch error'}"))
        return

    memlog.skip_pre_main()
    detected_arch = detect_arch(target)
    detected_abi = detect_abi(target)

    last_valid_snap = None
    non_user_hops = 0
    main_saw_return = False

    while process.GetState() == lldb.eStateStopped:
        thread = process.GetSelectedThread()
        if thread is None or not thread.IsValid():
            break

        crash_msg = _stop_crash_message(thread)
        if crash_msg is not None:
            snap = _capture_snapshot(thread, process, target, len(steps), event="sigsegv", error_msg=crash_msg)
            if not snap["graph"]["nodes"] and last_valid_snap is not None:
                snap["graph"] = last_valid_snap["graph"]
                snap["pointers"] = last_valid_snap["pointers"]
            steps.append(snap)
            break

        if not _in_user_code(thread):
            if not _has_user_frame_in_stack(thread):
                process.Continue()
                break
            non_user_hops += 1
            if non_user_hops > 25:
                process.Continue()
                break
            thread.StepOut()
            continue

        non_user_hops = 0
        cur_frame = thread.GetSelectedFrame()
        cur_func = cur_frame.GetFunctionName() or ""
        cur_fname, cur_line = _frame_source_info(cur_frame)
        if cur_func in ("main", "main()"):
            line_txt = _read_source_line(cur_fname, cur_line)
            if main_saw_return and line_txt == "}":
                process.Continue()
                break
            if line_txt.startswith("return ") or line_txt == "return;":
                main_saw_return = True

        if len(steps) >= MAX_STEPS:
            truncated = True
            steps.append(_capture_snapshot(
                thread,
                process,
                target,
                len(steps),
                event="max_steps",
                error_msg=f"Execution paused at maxSteps limit ({MAX_STEPS}).",
            ))
            break

        snap = _capture_snapshot(thread, process, target, len(steps), event="step")
        last_valid_snap = snap
        steps.append(snap)

        thread.StepInto()

    exited = process.GetState() in (lldb.eStateExited, lldb.eStateDetached, lldb.eStateInvalid)
    if process.GetState() == lldb.eStateStopped and not truncated and (not steps or steps[-1]["event"] != "sigsegv"):
        process.Kill()
        exited = True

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

    _write_json({
        "arch": detected_arch,
        "abi": detected_abi,
        "steps": steps,
        "truncated": truncated,
        "structLayouts": struct_layouts,
    })


try:
    main()
except Exception as exc:
    _write_json(_fail_payload(f"LLDB tracer internal error: {exc}"))
