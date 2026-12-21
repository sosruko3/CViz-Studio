#pragma once

#include "core/TraceModel.hpp"

#include <QString>
#include <QStringList>
#include <optional>
#include <stop_token>

namespace cviz {

struct CompileOutcome {
    bool ok = false;
    bool cancelled = false;
    std::optional<CompileError> error;
    QString binaryPath;
    bool isCpp = false;
};

class CompilerRunner {
public:
    CompilerRunner(QString unbufHeaderPath, QString cppMemhookPath = {});

    static std::string hostArch();
    static bool isCppMode(const QStringList& sourceFiles, LangStandard std);
    static std::vector<CompileDiagnostic> parseDiagnostics(const QString& stderrText);

    static void resolveTargetSources(
        const QString& targetPath,
        QStringList& outCompileSources,
        QStringList& outAllProjectFiles,
        QString& outIncludeDir,
        QString& outPrimarySrc
    );

    static std::string computeSourceHash(const QStringList& sourceFiles, LangStandard std);

    CompileOutcome compile(
        const QStringList& sourceFiles,
        const QString& includeDir,
        const QString& outputBinaryPath,
        LangStandard standard,
        int timeoutMs,
        std::stop_token stop,
        const QString& optFlag = QStringLiteral("-O0"),
        bool withTracerHooks = true
    ) const;

    AsmUnit disassembleBinary(
        const QString& binaryPath,
        const QStringList& userFiles,
        const QString& optLevel = QStringLiteral("-O0"),
        int timeoutMs = 4000
    ) const;

private:
    QString unbufHeaderPath_;
    QString cppMemhookPath_;
};

} // namespace cviz
