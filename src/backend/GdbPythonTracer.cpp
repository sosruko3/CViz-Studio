#include "backend/GdbPythonTracer.hpp"

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QProcessEnvironment>
#include <QStandardPaths>
#include <QTemporaryDir>

namespace cviz {

namespace {

QString jsonScalarToString(const QJsonValue& v) {
    if (v.isBool()) return v.toBool() ? QStringLiteral("true") : QStringLiteral("false");
    if (v.isDouble()) {
        const double d = v.toDouble();
        if (d == static_cast<double>(static_cast<long long>(d))) {
            return QString::number(static_cast<long long>(d));
        }
        return QString::number(d, 'g', 6);
    }
    if (v.isString()) return v.toString();
    return QStringLiteral("?");
}

std::vector<std::string> readLines(const QString& path) {
    std::vector<std::string> out;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return out;
    const QString text = QString::fromUtf8(f.readAll());
    QStringList lines = text.split('\n');
    if (!lines.isEmpty() && lines.last().isEmpty()) {
        lines.removeLast();
    }
    out.reserve(static_cast<size_t>(lines.size()));
    for (const QString& ln : lines) {
        QString cleaned = ln;
        if (cleaned.endsWith('\r')) cleaned.chop(1);
        out.push_back(cleaned.toStdString());
    }
    return out;
}

TraceStep parseStepObj(const QJsonObject& obj) {
    TraceStep st;
    st.step = obj.value("step").toInt();
    st.line = obj.value("line").toInt();
    st.file = obj.value("file").toString().toStdString();
    st.func = obj.value("func").toString().toStdString();
    st.event = obj.value("event").toString("step").toStdString();
    if (obj.value("errorMsg").isString()) {
        st.errorMsg = obj.value("errorMsg").toString().toStdString();
    }
    st.stdoutText = obj.value("stdout").toString().toStdString();

    for (const auto& frVal : obj.value("stack").toArray()) {
        const auto frObj = frVal.toObject();
        StackFrame fr;
        fr.func = frObj.value("func").toString().toStdString();
        fr.file = frObj.value("file").toString().toStdString();
        fr.line = frObj.value("line").toInt();
        fr.rsp = frObj.value("rsp").toString().toStdString();
        fr.rbp = frObj.value("rbp").toString().toStdString();

        const auto argsObj = frObj.value("args").toObject();
        for (auto it = argsObj.begin(); it != argsObj.end(); ++it) {
            fr.args[it.key().toStdString()] = it.value().toString().toStdString();
        }
        const auto locObj = frObj.value("locals").toObject();
        for (auto it = locObj.begin(); it != locObj.end(); ++it) {
            fr.locals[it.key().toStdString()] = it.value().toString().toStdString();
        }
        const auto aAddrObj = frObj.value("argAddrs").toObject();
        for (auto it = aAddrObj.begin(); it != aAddrObj.end(); ++it) {
            fr.argAddrs[it.key().toStdString()] = it.value().toString().toStdString();
        }
        const auto lAddrObj = frObj.value("localAddrs").toObject();
        for (auto it = lAddrObj.begin(); it != lAddrObj.end(); ++it) {
            fr.localAddrs[it.key().toStdString()] = it.value().toString().toStdString();
        }
        st.stack.push_back(std::move(fr));
    }

    const auto ptrObj = obj.value("pointers").toObject();
    for (auto it = ptrObj.begin(); it != ptrObj.end(); ++it) {
        std::vector<std::string> labels;
        for (const auto& lv : it.value().toArray()) {
            labels.push_back(lv.toString().toStdString());
        }
        st.pointers[it.key().toStdString()] = std::move(labels);
    }

    for (const auto& av : obj.value("arrays").toArray()) {
        const auto ao = av.toObject();
        ArraySlice slice;
        slice.name = ao.value("name").toString().toStdString();
        slice.scope = ao.value("scope").toString().toStdString();
        for (const auto& elem : ao.value("values").toArray()) {
            slice.values.push_back(jsonScalarToString(elem).toStdString());
        }
        st.arrays.push_back(std::move(slice));
    }

    for (const auto& gv : obj.value("grids").toArray()) {
        const auto go = gv.toObject();
        GridSlice gs;
        gs.name = go.value("name").toString().toStdString();
        gs.scope = go.value("scope").toString().toStdString();
        gs.rows = go.value("rows").toInt();
        gs.cols = go.value("cols").toInt();
        for (const auto& rowVal : go.value("values").toArray()) {
            std::vector<std::string> row;
            for (const auto& cellVal : rowVal.toArray()) {
                row.push_back(jsonScalarToString(cellVal).toStdString());
            }
            gs.values.push_back(std::move(row));
        }
        st.grids.push_back(std::move(gs));
    }

    for (const auto& sav : obj.value("structArrays").toArray()) {
        const auto sao = sav.toObject();
        StructArraySlice sas;
        sas.name = sao.value("name").toString().toStdString();
        sas.scope = sao.value("scope").toString().toStdString();
        sas.elementType = sao.value("elementType").toString().toStdString();
        for (const auto& elemVal : sao.value("elements").toArray()) {
            StructArrayElement elem;
            const auto eo = elemVal.toObject();
            for (auto it = eo.begin(); it != eo.end(); ++it) {
                elem.fields.emplace_back(it.key().toStdString(), jsonScalarToString(it.value()).toStdString());
            }
            sas.elements.push_back(std::move(elem));
        }
        st.structArrays.push_back(std::move(sas));
    }

    const auto gObj = obj.value("graph").toObject();
    for (const auto& rv : gObj.value("roots").toArray()) {
        st.graph.roots.push_back(rv.toString().toStdString());
    }
    const auto nodesObj = gObj.value("nodes").toObject();
    for (auto it = nodesObj.begin(); it != nodesObj.end(); ++it) {
        const auto no = it.value().toObject();
        GraphNode node;
        node.addr = no.value("addr").toString().toStdString();
        node.type = no.value("type").toString().toStdString();
        const auto fieldsObj = no.value("fields").toObject();
        for (auto fit = fieldsObj.begin(); fit != fieldsObj.end(); ++fit) {
            node.fields.emplace_back(fit.key().toStdString(), fit.value().toString().toStdString());
        }
        for (const auto& nev : no.value("nullEdges").toArray()) {
            node.nullEdges.push_back(nev.toString().toStdString());
        }
        st.graph.nodes[it.key().toStdString()] = std::move(node);
    }
    for (const auto& ev : gObj.value("edges").toArray()) {
        const auto eo = ev.toObject();
        st.graph.edges.push_back({
            eo.value("from").toString().toStdString(),
            eo.value("to").toString().toStdString(),
            eo.value("label").toString().toStdString(),
        });
    }

    const auto regObj = obj.value("registers").toObject();
    for (auto it = regObj.begin(); it != regObj.end(); ++it) {
        st.registers[it.key().toStdString()] = it.value().toString().toStdString();
    }

    const auto memObj = obj.value("memory").toObject();
    if (!memObj.isEmpty()) {
        st.memory.liveBytes = memObj.value("liveBytes").toInt();
        st.memory.liveCount = memObj.value("liveCount").toInt();
        st.memory.peakBytes = memObj.value("peakBytes").toInt();
        st.memory.totalAllocs = memObj.value("totalAllocs").toInt();
        st.memory.totalFrees = memObj.value("totalFrees").toInt();
        for (const auto& lv : memObj.value("activeLeaks").toArray()) {
            const auto lo = lv.toObject();
            HeapAlloc ha;
            ha.addr = lo.value("addr").toString().toStdString();
            ha.size = lo.value("size").toInt();
            ha.file = lo.value("file").toString().toStdString();
            ha.line = lo.value("line").toInt();
            ha.allocStep = lo.value("allocStep").toInt();
            st.memory.activeLeaks.push_back(std::move(ha));
        }
    }

    return st;
}

void terminateProcessTree(QProcess& proc) {
#ifdef Q_OS_WIN
    // Terminate the full process tree so inferiors (e.g. cviz_bin.exe) aren't orphaned locking temp dirs.
    const qint64 pid = proc.processId();
    if (pid > 0) {
        QProcess killer;
        killer.start(
            QStringLiteral("taskkill"),
            {QStringLiteral("/T"), QStringLiteral("/F"), QStringLiteral("/PID"), QString::number(pid)}
        );
        if (!killer.waitForFinished(1500)) {
            killer.kill();
            killer.waitForFinished(200);
        }
    }
#endif
    if (proc.state() != QProcess::NotRunning) {
        proc.kill();
    }
    proc.waitForFinished(500);
}

TraceStep makeErrorStep(const std::string& event, const std::string& msg, const std::string& file, const std::string& stdoutText = "") {
    TraceStep st;
    st.step = 0;
    st.line = 1;
    st.file = file;
    st.func = "main";
    st.event = event;
    st.errorMsg = msg;
    st.stdoutText = stdoutText;
    return st;
}

} // namespace

GdbPythonTracer::GdbPythonTracer(
    QString gdbScriptPath,
    QString unbufHeaderPath,
    QString cppMemhookPath,
    QString workspaceRoot
)
    : gdbScriptPath_(std::move(gdbScriptPath)),
      compiler_(std::move(unbufHeaderPath), std::move(cppMemhookPath)),
      workspaceRoot_(std::move(workspaceRoot)) {}

TraceResult GdbPythonTracer::trace(const TraceRequest& req, std::stop_token stop) {
    TraceResult result;
    const QString targetPath = QFileInfo(QString::fromStdString(req.filePath)).absoluteFilePath();
    const bool isProjectDir = QFileInfo(targetPath).isDir();

    QStringList compileSources;
    QStringList allProjectFiles;
    QString includeDir;
    QString primarySrc;
    CompilerRunner::resolveTargetSources(targetPath, compileSources, allProjectFiles, includeDir, primarySrc);

    result.filePath = targetPath.toStdString();
    result.displayFile = QDir(workspaceRoot_).relativeFilePath(targetPath).toStdString();
    result.sourceHash = CompilerRunner::computeSourceHash(compileSources, req.standard);
    for (const QString& pf : allProjectFiles) {
        result.projectFiles.push_back(pf.toStdString());
    }
    if (!primarySrc.isEmpty()) {
        result.sourceLines = readLines(primarySrc);
    }

    if (stop.stop_requested()) {
        result.cancelled = true;
        return result;
    }

    QTemporaryDir tmpDir(QDir::tempPath() + "/cviz_XXXXXX");
    if (!tmpDir.isValid()) {
        CompileError err;
        err.raw = "Failed to create temporary directory.";
        err.errors = {{ primarySrc.toStdString(), 1, 1, err.raw }};
        result.compileError = std::move(err);
        return result;
    }

#ifdef Q_OS_WIN
    const QString binPath = tmpDir.filePath(QStringLiteral("cviz_bin.exe"));
#else
    const QString binPath = tmpDir.filePath(QStringLiteral("cviz_bin"));
#endif
    const QString outPath = tmpDir.filePath("trace.json");
    const QString stdoutPath = tmpDir.filePath("stdout.txt");
    const QString memlogPath = tmpDir.filePath("memlog.txt");

    const CompileOutcome comp = compiler_.compile(compileSources, includeDir, binPath, req.standard, req.timeoutMs, stop);
    if (comp.cancelled || stop.stop_requested()) {
        result.cancelled = true;
        return result;
    }
    if (!comp.ok) {
        result.compileError = comp.error;
        return result;
    }

    result.asmO0 = compiler_.disassembleBinary(binPath, allProjectFiles, QStringLiteral("-O0"));

    const QString gdbExe = QStandardPaths::findExecutable("gdb");
    if (gdbExe.isEmpty()) {
        CompileError err;
        err.raw = "gdb not found in PATH. Install gdb with Python 3 support (e.g. 'sudo apt install gdb' / 'sudo dnf install gdb' / 'sudo pacman -S gdb'; on Windows MSYS2 UCRT64: 'pacman -S mingw-w64-ucrt-x86_64-gdb' and add C:\\msys64\\ucrt64\\bin to PATH).";
        err.errors = {{ primarySrc.toStdString(), 1, 1, err.raw }};
        result.compileError = std::move(err);
        return result;
    }

    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert("CVIZ_SRC", primarySrc);
    if (isProjectDir) {
        env.insert("CVIZ_PROJECT_DIR", targetPath);
    } else {
        env.remove("CVIZ_PROJECT_DIR");
    }
    env.insert("CVIZ_OUT", outPath);
    env.insert("CVIZ_STDOUT", stdoutPath);
    env.insert("CVIZ_MEMLOG", memlogPath);
    env.insert("CVIZ_MAX_STEPS", QString::number(req.maxSteps));
    env.insert("CVIZ_MAX_NODES", QString::number(req.maxNodes));

    // Pass script path via env var + runpy because GDB's `source` breaks on Windows backslashes/spaces.
    env.insert(QStringLiteral("CVIZ_SCRIPT"), QDir::fromNativeSeparators(gdbScriptPath_));

    QProcess gdbProc;
    gdbProc.setProcessEnvironment(env);
    const QStringList gdbArgs = {
        "-q",
        "-nx",
        "-batch",
        "-ex", "set pagination off",
        "-ex", "set confirm off",
        "-ex", QStringLiteral("python import os, runpy; runpy.run_path(os.environ['CVIZ_SCRIPT'], run_name='__main__')"),
        binPath,
    };
    gdbProc.start(gdbExe, gdbArgs);
    if (!gdbProc.waitForStarted(2000)) {
        result.steps.push_back(makeErrorStep("sigsegv", "Failed to launch gdb.", primarySrc.toStdString()));
        return result;
    }

    QElapsedTimer timer;
    timer.start();
    while (gdbProc.state() != QProcess::NotRunning) {
        if (stop.stop_requested()) {
            terminateProcessTree(gdbProc);
            result.cancelled = true;
            return result;
        }
        if (timer.elapsed() > req.timeoutMs) {
            terminateProcessTree(gdbProc);
            QString outTxt;
            QFile sf(stdoutPath);
            if (sf.open(QIODevice::ReadOnly)) outTxt = QString::fromUtf8(sf.readAll());
            result.truncated = true;
            result.steps.push_back(makeErrorStep(
                "max_steps",
                "Execution timed out (possible infinite loop).",
                primarySrc.toStdString(),
                outTxt.toStdString()
            ));
            return result;
        }
        gdbProc.waitForFinished(25);
    }

    QFile traceFile(outPath);
    if (!traceFile.open(QIODevice::ReadOnly)) {
        const QString errDetail = (QString::fromUtf8(gdbProc.readAllStandardError()) + "\n" +
                                   QString::fromUtf8(gdbProc.readAllStandardOutput())).trimmed();
        QString msg;
        if (errDetail.contains("Python scripting is not supported", Qt::CaseInsensitive) ||
            errDetail.contains("not supported in this copy of GDB", Qt::CaseInsensitive)) {
            msg = QStringLiteral("Installed gdb lacks Python 3 scripting support (e.g. gdb-minimal). Install the full 'gdb' package (on Windows MSYS2 UCRT64: 'pacman -S mingw-w64-ucrt-x86_64-gdb').");
        } else {
            msg = "Tracer failed: " + (errDetail.isEmpty() ? QStringLiteral("GDB produced no trace.") : errDetail);
        }
        result.steps.push_back(makeErrorStep(
            "sigsegv",
            msg.toStdString(),
            primarySrc.toStdString()
        ));
        return result;
    }

    QJsonParseError jerr{};
    const auto doc = QJsonDocument::fromJson(traceFile.readAll(), &jerr);
    if (jerr.error != QJsonParseError::NoError || !doc.isObject()) {
        result.steps.push_back(makeErrorStep(
            "sigsegv",
            ("Failed to parse trace JSON: " + jerr.errorString()).toStdString(),
            primarySrc.toStdString()
        ));
        return result;
    }

    const auto rootObj = doc.object();
    result.arch = rootObj.value("arch").toString().toStdString();
    if (result.arch.empty()) {
        result.arch = CompilerRunner::hostArch();
    }
    result.abi = rootObj.value("abi").toString().toStdString();
    if (result.abi.empty()) {
        if (result.arch == "arm64") {
            result.abi = "aapcs64";
        } else {
#ifdef Q_OS_WIN
            result.abi = "win64";
#else
            result.abi = "sysv";
#endif
        }
    }
    result.truncated = rootObj.value("truncated").toBool(false);

    const auto layoutsObj = rootObj.value("structLayouts").toObject();
    for (auto it = layoutsObj.begin(); it != layoutsObj.end(); ++it) {
        const auto lo = it.value().toObject();
        StructLayoutInfo sl;
        sl.name = lo.value("name").toString(it.key()).toStdString();
        sl.totalSize = lo.value("totalSize").toInt();
        sl.alignment = std::max(1, lo.value("alignment").toInt(1));
        for (const auto& fv : lo.value("fields").toArray()) {
            const auto fo = fv.toObject();
            StructFieldLayout fl;
            fl.name = fo.value("name").toString().toStdString();
            fl.typeName = fo.value("typeName").toString().toStdString();
            fl.byteOffset = fo.value("byteOffset").toInt();
            fl.byteSize = fo.value("byteSize").toInt();
            fl.alignment = std::max(1, fo.value("alignment").toInt(1));
            sl.fields.push_back(std::move(fl));
        }
        result.structLayouts[sl.name] = std::move(sl);
    }

    const auto stepsArr = rootObj.value("steps").toArray();
    result.steps.reserve(static_cast<size_t>(stepsArr.size()));
    for (const auto& sv : stepsArr) {
        result.steps.push_back(parseStepObj(sv.toObject()));
    }

    return result;
}

} // namespace cviz
