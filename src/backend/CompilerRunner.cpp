#include "backend/CompilerRunner.hpp"
#include "core/AsmParser.hpp"

#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>

namespace cviz {

namespace {

void terminateProcessTree(QProcess& proc) {
#ifdef Q_OS_WIN
    // Terminate child driver/linker processes (clang/ld/lld) on timeout or cancel.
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

} // namespace

CompilerRunner::CompilerRunner(QString unbufHeaderPath, QString cppMemhookPath)
    : unbufHeaderPath_(std::move(unbufHeaderPath)),
      cppMemhookPath_(std::move(cppMemhookPath)) {}

std::string CompilerRunner::hostArch() {
#if defined(__aarch64__) || defined(_M_ARM64)
    return "arm64";
#elif defined(__x86_64__) || defined(_M_X64)
    return "x86_64";
#else
    return "";
#endif
}

bool CompilerRunner::isCppMode(const QStringList& sourceFiles, LangStandard std) {
    switch (std) {
        case LangStandard::C11:
        case LangStandard::C17:
            return false;
        case LangStandard::Cpp17:
        case LangStandard::Cpp20:
            return true;
        case LangStandard::Auto: {
            for (const QString& f : sourceFiles) {
                const QString ext = QFileInfo(f).suffix().toLower();
                if (ext == "cpp" || ext == "cc" || ext == "cxx" || ext == "c++") {
                    return true;
                }
            }
            return false;
        }
    }
    return false;
}

std::vector<CompileDiagnostic> CompilerRunner::parseDiagnostics(const QString& stderrText) {
    static const QRegularExpression re(
        QStringLiteral(R"(^(.+?):(\d+):(\d+):\s+(fatal error|error|warning):\s+(.*)$)")
    );
    std::vector<CompileDiagnostic> out;
    const QStringList lines = stderrText.split('\n');
    for (const QString& rawLine : lines) {
        const auto m = re.match(rawLine.trimmed());
        if (!m.hasMatch()) continue;
        const QString sev = m.captured(4);
        if (sev == "error" || sev == "fatal error") {
            CompileDiagnostic diag;
            diag.file = QFileInfo(m.captured(1).trimmed()).absoluteFilePath().toStdString();
            diag.line = m.captured(2).toInt();
            diag.col = m.captured(3).toInt();
            diag.message = m.captured(5).trimmed().toStdString();
            out.push_back(std::move(diag));
        }
    }
    return out;
}

void CompilerRunner::resolveTargetSources(
    const QString& targetPath,
    QStringList& outCompileSources,
    QStringList& outAllProjectFiles,
    QString& outIncludeDir,
    QString& outPrimarySrc
) {
    outCompileSources.clear();
    outAllProjectFiles.clear();
    outIncludeDir.clear();
    outPrimarySrc.clear();

    const QString absTarget = QFileInfo(targetPath).absoluteFilePath();
    const QFileInfo info(absTarget);
    if (info.isDir()) {
        QDir dir(absTarget);
        outIncludeDir = absTarget;
        const QStringList srcList = dir.entryList({"*.c", "*.cpp", "*.cc", "*.cxx"}, QDir::Files, QDir::Name);
        for (const QString& fn : srcList) {
            const QString abs = dir.filePath(fn);
            outCompileSources << abs;
            outAllProjectFiles << abs;
        }
        const QStringList hdrList = dir.entryList({"*.h", "*.hpp"}, QDir::Files, QDir::Name);
        for (const QString& fn : hdrList) {
            outAllProjectFiles << dir.filePath(fn);
        }
        for (const QString& s : outCompileSources) {
            if (QFileInfo(s).baseName().toLower() == "main") {
                outPrimarySrc = s;
                break;
            }
        }
        if (outPrimarySrc.isEmpty() && !outCompileSources.isEmpty()) {
            outPrimarySrc = outCompileSources.front();
        }
    } else {
        outCompileSources << absTarget;
        outAllProjectFiles << absTarget;
        outIncludeDir = info.absolutePath();
        outPrimarySrc = absTarget;
    }
}

std::string CompilerRunner::computeSourceHash(const QStringList& sourceFiles, LangStandard std) {
    QCryptographicHash h(QCryptographicHash::Sha256);
    h.addData(QByteArray::number(static_cast<int>(std)));
    for (const QString& p : sourceFiles) {
        h.addData(p.toUtf8());
        QFile f(p);
        if (f.open(QIODevice::ReadOnly)) {
            h.addData(f.readAll());
        }
        h.addData(QByteArrayView("\n", 1));
    }
    return h.result().toHex().toStdString();
}

CompileOutcome CompilerRunner::compile(
    const QStringList& sourceFiles,
    const QString& includeDir,
    const QString& outputBinaryPath,
    LangStandard standard,
    int timeoutMs,
    std::stop_token stop,
    const QString& optFlag,
    bool withTracerHooks
) const {
    CompileOutcome res;
    res.binaryPath = outputBinaryPath;

    if (sourceFiles.isEmpty()) {
        CompileError err;
        err.raw = "No C / C++ source files found to compile.";
        err.errors = {{ "", 1, 1, err.raw }};
        res.error = std::move(err);
        return res;
    }

    const bool cpp = isCppMode(sourceFiles, standard);
    res.isCpp = cpp;

    QString compiler;
    if (cpp) {
        compiler = QStandardPaths::findExecutable("clang++");
        if (compiler.isEmpty()) compiler = QStandardPaths::findExecutable("g++");
    } else {
        compiler = QStandardPaths::findExecutable("clang");
        if (compiler.isEmpty()) compiler = QStandardPaths::findExecutable("gcc");
    }

    if (compiler.isEmpty()) {
        CompileError err;
        err.raw = cpp
            ? "Neither clang++ nor g++ found in PATH. Install clang or g++ (on macOS: 'xcode-select --install'; on Windows MSYS2 UCRT64: 'pacman -S mingw-w64-ucrt-x86_64-clang' and add C:\\msys64\\ucrt64\\bin to PATH)."
            : "Neither clang nor gcc found in PATH. Install clang or gcc (on macOS: 'xcode-select --install'; on Windows MSYS2 UCRT64: 'pacman -S mingw-w64-ucrt-x86_64-clang' and add C:\\msys64\\ucrt64\\bin to PATH).";
        err.errors = {{ "", 1, 1, err.raw }};
        res.error = std::move(err);
        return res;
    }

    QString stdFlag;
    switch (standard) {
        case LangStandard::C11: stdFlag = "-std=c11"; break;
        case LangStandard::C17: stdFlag = "-std=c17"; break;
        case LangStandard::Cpp17: stdFlag = "-std=c++17"; break;
        case LangStandard::Cpp20: stdFlag = "-std=c++20"; break;
        case LangStandard::Auto: stdFlag = cpp ? "-std=c++20" : "-std=c17"; break;
    }

    QStringList args = {
        "-x", cpp ? "c++" : "c",
        stdFlag,
        "-g",
        optFlag,
        "-gdwarf-4",
    };
    if (withTracerHooks && !unbufHeaderPath_.isEmpty()) {
        args << "-include" << unbufHeaderPath_;
    }
    if (!includeDir.isEmpty()) {
        args << "-I" << includeDir;
    }
    for (const QString& src : sourceFiles) {
        args << src;
    }
    if (withTracerHooks && cpp && !cppMemhookPath_.isEmpty() && QFileInfo::exists(cppMemhookPath_)) {
        args << cppMemhookPath_;
    }
    args << "-lm" << "-o" << outputBinaryPath;

    QProcess proc;
    proc.start(compiler, args);
    if (!proc.waitForStarted(2000)) {
        CompileError err;
        err.raw = ("Failed to launch compiler: " + compiler).toStdString();
        err.errors = {{ "", 1, 1, err.raw }};
        res.error = std::move(err);
        return res;
    }

    QElapsedTimer timer;
    timer.start();
    while (proc.state() != QProcess::NotRunning) {
        if (stop.stop_requested()) {
            terminateProcessTree(proc);
            res.cancelled = true;
            return res;
        }
        if (timer.elapsed() > timeoutMs) {
            terminateProcessTree(proc);
            CompileError err;
            err.raw = "Compilation timed out.";
            err.errors = {{ "", 1, 1, err.raw }};
            res.error = std::move(err);
            return res;
        }
        proc.waitForFinished(25);
    }

    if (proc.exitStatus() != QProcess::NormalExit || proc.exitCode() != 0) {
        const QString rawOut = (QString::fromUtf8(proc.readAllStandardError()) + "\n" +
                                QString::fromUtf8(proc.readAllStandardOutput())).trimmed();
        CompileError err;
        err.raw = rawOut.isEmpty() ? "Compilation failed." : rawOut.toStdString();
        err.errors = parseDiagnostics(rawOut);
        if (err.errors.empty()) {
            const QString firstLine = rawOut.section('\n', 0, 0).trimmed();
            err.errors.push_back({
                sourceFiles.first().toStdString(),
                1,
                1,
                firstLine.isEmpty() ? "Compilation failed." : firstLine.toStdString(),
            });
        }
        res.error = std::move(err);
        return res;
    }

    res.ok = true;
    return res;
}

AsmUnit CompilerRunner::disassembleBinary(
    const QString& binaryPath,
    const QStringList& userFiles,
    const QString& optLevel,
    int timeoutMs
) const {
    const std::string arch = hostArch();
    AsmUnit empty;
    empty.optLevel = optLevel.toStdString();
    empty.arch = arch;

    QString tool = QStandardPaths::findExecutable("llvm-objdump");
    QStringList args;
    if (!tool.isEmpty()) {
        args = {"-d", "-l", "-C"};
        if (arch == "x86_64") {
            args << "--x86-asm-syntax=intel";
        }
        args << "--no-show-raw-insn";
    } else {
        tool = QStandardPaths::findExecutable("objdump");
        if (tool.isEmpty()) {
            empty.error = "Neither llvm-objdump nor objdump found in PATH (install binutils or llvm; on macOS: 'xcode-select --install'; on Windows MSYS2 UCRT64: 'pacman -S mingw-w64-ucrt-x86_64-llvm' and add C:\\msys64\\ucrt64\\bin to PATH).";
            return empty;
        }
        args = {"-d", "-l", "-C"};
        if (arch == "x86_64") {
            args << "-M" << "intel";
        }
        args << "--no-show-raw-insn";
    }
    // Apple ld keeps DWARF in a sibling .dSYM bundle; pass it so -l emits source line numbers.
    const QString binName = QFileInfo(binaryPath).fileName();
    const QString dsymDwarf = binaryPath + QStringLiteral(".dSYM/Contents/Resources/DWARF/") + binName;
    if (QFileInfo::exists(dsymDwarf)) {
        args << (QStringLiteral("--dsym=") + dsymDwarf);
    }
    args << binaryPath;

    QProcess proc;
    proc.start(tool, args);
    if (!proc.waitForStarted(1500) || !proc.waitForFinished(timeoutMs)) {
        empty.error = "Disassembler timed out or failed to launch.";
        return empty;
    }

    const QString stdoutText = QString::fromUtf8(proc.readAllStandardOutput());
    std::vector<std::string> stdUserFiles;
    stdUserFiles.reserve(static_cast<size_t>(userFiles.size()));
    for (const QString& f : userFiles) {
        stdUserFiles.push_back(f.toStdString());
    }

    AsmUnit unit = AsmParser::parseObjdump(stdoutText.toStdString(), stdUserFiles, optLevel.toStdString());
    unit.arch = arch;
    if (!unit.available) {
        const QString err = QString::fromUtf8(proc.readAllStandardError()).trimmed();
        unit.error = err.isEmpty() ? "No user functions found in disassembly." : err.toStdString();
    }
    return unit;
}

} // namespace cviz
