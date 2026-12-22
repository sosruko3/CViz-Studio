#pragma once

#include "backend/CompilerRunner.hpp"
#include "core/ITracer.hpp"

#include <QString>

namespace cviz {

class LldbPythonTracer final : public ITracer {
public:
    LldbPythonTracer(
        QString lldbScriptPath,
        QString unbufHeaderPath,
        QString cppMemhookPath,
        QString workspaceRoot
    );

    TraceResult trace(const TraceRequest& req, std::stop_token stop) override;

private:
    QString lldbScriptPath_;
    CompilerRunner compiler_;
    QString workspaceRoot_;
};

} // namespace cviz
