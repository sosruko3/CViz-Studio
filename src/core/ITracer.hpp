#pragma once

#include "core/TraceModel.hpp"

#include <atomic>
#include <memory>
#include <string>

namespace cviz {

/**
 * Lightweight portable cancellation token/source replacing std::stop_token/std::jthread
 * so builds work on AppleClang libc++ without -fexperimental-library.
 */
class StopToken {
public:
    StopToken() = default;
    explicit StopToken(std::shared_ptr<std::atomic<bool>> flag)
        : flag_(std::move(flag)) {}

    bool stop_requested() const noexcept {
        return flag_ && flag_->load(std::memory_order_acquire);
    }

private:
    std::shared_ptr<std::atomic<bool>> flag_;
};

class StopSource {
public:
    StopSource()
        : flag_(std::make_shared<std::atomic<bool>>(false)) {}

    void request_stop() noexcept {
        if (flag_) flag_->store(true, std::memory_order_release);
    }

    StopToken get_token() const noexcept {
        return StopToken(flag_);
    }

private:
    std::shared_ptr<std::atomic<bool>> flag_;
};

struct TraceRequest {
    std::string filePath;
    LangStandard standard = LangStandard::Auto;
    int maxSteps = 400;
    int maxNodes = 80;
    int timeoutMs = 5000;
};

/**
 * Pure C++20 synchronous tracer interface.
 * Implementations (e.g. GdbPythonTracer, LldbPythonTracer) run inside
 * TraceController's worker std::thread and observe StopToken for cancellation.
 */
class ITracer {
public:
    virtual ~ITracer() = default;
    virtual TraceResult trace(const TraceRequest& req, StopToken stop) = 0;
};

} // namespace cviz
