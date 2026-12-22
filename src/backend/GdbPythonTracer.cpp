#include "backend/GdbPythonTracer.hpp"
#include "backend/TraceJsonParser.hpp"

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QProcessEnvironment>
#include <QStandardPaths>
#include <QTemporaryDir>

namespace cviz {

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
        result.sourceLines = TraceJson::readLines(primarySrc);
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
        result.steps.push_back(TraceJson::makeErrorStep("sigsegv", "Failed to launch gdb.", primarySrc.toStdString()));
        return result;
    }

    QElapsedTimer timer;
    timer.start();
    while (gdbProc.state() != QProcess::NotRunning) {
        if (stop.stop_requested()) {
            TraceJson::terminateProcessTree(gdbProc);
            result.cancelled = true;
            return result;
        }
        if (timer.elapsed() > req.timeoutMs) {
            TraceJson::terminateProcessTree(gdbProc);
            QString outTxt;
            QFile sf(stdoutPath);
            if (sf.open(QIODevice::ReadOnly)) outTxt = QString::fromUtf8(sf.readAll());
            result.truncated = true;
            result.steps.push_back(TraceJson::makeErrorStep(
                "max_steps",
                "Execution timed out (possible infinite loop).",
                primarySrc.toStdString(),
                outTxt.toStdString()
            ));
            return result;
        }
        gdbProc.waitForFinished(25);
    }

    if (!TraceJson::parseTraceJsonFile(outPath, primarySrc, result)) {
        const QString errDetail = (QString::fromUtf8(gdbProc.readAllStandardError()) + "\n" +
                                   QString::fromUtf8(gdbProc.readAllStandardOutput())).trimmed();
        QString msg;
        if (errDetail.contains("Python scripting is not supported", Qt::CaseInsensitive) ||
            errDetail.contains("not supported in this copy of GDB", Qt::CaseInsensitive)) {
            msg = QStringLiteral("Installed gdb lacks Python 3 scripting support (e.g. gdb-minimal). Install the full 'gdb' package (on Windows MSYS2 UCRT64: 'pacman -S mingw-w64-ucrt-x86_64-gdb').");
        } else {
            msg = "Tracer failed: " + (errDetail.isEmpty() ? QStringLiteral("GDB produced no trace.") : errDetail);
        }
        result.steps.push_back(TraceJson::makeErrorStep(
            "sigsegv",
            msg.toStdString(),
            primarySrc.toStdString()
        ));
    }

    return result;
}

} // namespace cviz
