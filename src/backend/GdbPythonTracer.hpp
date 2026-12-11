#pragma once

#include "backend/CompilerRunner.hpp"
#include "core/ITracer.hpp"

#include <QString>

namespace cviz {

class GdbPythonTracer final : public ITracer {
public:
    GdbPythonTracer(
        QString gdbScriptPath,
        QString unbufHeaderPath,
        QString cppMemhookPath,
        QString workspaceRoot
    );

    TraceResult trace(const TraceRequest& req, std::stop_token stop) override;

private:
    QString gdbScriptPath_;
    CompilerRunner compiler_;
    QString workspaceRoot_;
};

} // namespace cviz
