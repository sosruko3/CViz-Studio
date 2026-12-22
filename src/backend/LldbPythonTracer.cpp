#include "backend/LldbPythonTracer.hpp"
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

LldbPythonTracer::LldbPythonTracer(
    QString lldbScriptPath,
    QString unbufHeaderPath,
    QString cppMemhookPath,
    QString workspaceRoot
)
    : lldbScriptPath_(std::move(lldbScriptPath)),
      compiler_(std::move(unbufHeaderPath), std::move(cppMemhookPath)),
      workspaceRoot_(std::move(workspaceRoot)) {}

TraceResult LldbPythonTracer::trace(const TraceRequest& req, std::stop_token stop) {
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

    const QString binPath = tmpDir.filePath(QStringLiteral("cviz_bin"));
    const QString outPath = tmpDir.filePath(QStringLiteral("trace.json"));
    const QString stdoutPath = tmpDir.filePath(QStringLiteral("stdout.txt"));
    const QString memlogPath = tmpDir.filePath(QStringLiteral("memlog.txt"));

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

    QString lldbExe = QStandardPaths::findExecutable(QStringLiteral("lldb"));
#ifdef Q_OS_MACOS
    if (lldbExe.isEmpty() && QFileInfo::exists(QStringLiteral("/usr/bin/lldb"))) {
        lldbExe = QStringLiteral("/usr/bin/lldb");
    }
#endif
    if (lldbExe.isEmpty()) {
        CompileError err;
        err.raw = "lldb not found in PATH. On macOS, install Xcode Command Line Tools via 'xcode-select --install'.";
        err.errors = {{ primarySrc.toStdString(), 1, 1, err.raw }};
        result.compileError = std::move(err);
        return result;
    }

    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("CVIZ_BIN"), binPath);
    env.insert(QStringLiteral("CVIZ_SRC"), primarySrc);
    if (isProjectDir) {
        env.insert(QStringLiteral("CVIZ_PROJECT_DIR"), targetPath);
    } else {
        env.remove(QStringLiteral("CVIZ_PROJECT_DIR"));
    }
    env.insert(QStringLiteral("CVIZ_OUT"), outPath);
    env.insert(QStringLiteral("CVIZ_STDOUT"), stdoutPath);
    env.insert(QStringLiteral("CVIZ_MEMLOG"), memlogPath);
    env.insert(QStringLiteral("CVIZ_MAX_STEPS"), QString::number(req.maxSteps));
    env.insert(QStringLiteral("CVIZ_MAX_NODES"), QString::number(req.maxNodes));
    env.insert(QStringLiteral("CVIZ_SCRIPT"), QDir::fromNativeSeparators(lldbScriptPath_));

    QProcess lldbProc;
    lldbProc.setProcessEnvironment(env);
    // Use LLDB's own embedded Python interpreter via runpy to avoid ABI mismatches and shell quoting bugs.
    const QStringList lldbArgs = {
        QStringLiteral("--no-lldbinit"),
        QStringLiteral("--batch"),
        QStringLiteral("-o"),
        QStringLiteral("script import os, runpy; runpy.run_path(os.environ['CVIZ_SCRIPT'], run_name='__main__')"),
    };
    lldbProc.start(lldbExe, lldbArgs);
    if (!lldbProc.waitForStarted(2000)) {
        result.steps.push_back(TraceJson::makeErrorStep("sigsegv", "Failed to launch lldb.", primarySrc.toStdString()));
        return result;
    }

    QElapsedTimer timer;
    timer.start();
    while (lldbProc.state() != QProcess::NotRunning) {
        if (stop.stop_requested()) {
            TraceJson::terminateProcessTree(lldbProc);
            result.cancelled = true;
            return result;
        }
        if (timer.elapsed() > req.timeoutMs) {
            TraceJson::terminateProcessTree(lldbProc);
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
        lldbProc.waitForFinished(25);
    }

    if (!TraceJson::parseTraceJsonFile(outPath, primarySrc, result)) {
        const QString errDetail = (QString::fromUtf8(lldbProc.readAllStandardError()) + "\n" +
                                   QString::fromUtf8(lldbProc.readAllStandardOutput())).trimmed();
        const QString msg = "Tracer failed: " + (errDetail.isEmpty() ? QStringLiteral("LLDB produced no trace.") : errDetail);
        result.steps.push_back(TraceJson::makeErrorStep(
            "sigsegv",
            msg.toStdString(),
            primarySrc.toStdString()
        ));
    }

    return result;
}

} // namespace cviz
