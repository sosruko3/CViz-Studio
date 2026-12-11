#pragma once

#include "core/TraceModel.hpp"

#include <stop_token>
#include <string>

namespace cviz {

struct TraceRequest {
    std::string filePath;
    LangStandard standard = LangStandard::Auto;
    int maxSteps = 400;
    int maxNodes = 80;
    int timeoutMs = 5000;
};

/**
 * Pure C++20 synchronous tracer interface.
 * Implementations (e.g. GdbPythonTracer, future LldbTracer) run inside
 * TraceController's worker std::jthread and observe stop_token for cancellation.
 */
class ITracer {
public:
    virtual ~ITracer() = default;
    virtual TraceResult trace(const TraceRequest& req, std::stop_token stop) = 0;
};

} // namespace cviz
