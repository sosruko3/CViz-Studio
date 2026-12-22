#include "backend/TraceController.hpp"
#include "backend/CompilerRunner.hpp"

#include <QDir>
#include <QMetaObject>
#include <QTemporaryDir>

namespace cviz {

TraceController::TraceController(std::unique_ptr<ITracer> tracer, QObject* parent)
    : QObject(parent), tracer_(std::move(tracer)) {}

TraceController::~TraceController() {
    bgQueue_.clear();
    activeRequestId_.fetch_add(1);
    o2RequestId_.fetch_add(1);
    if (worker_.joinable()) {
        worker_.request_stop();
        worker_.join();
    }
    if (o2Worker_.joinable()) {
        o2Worker_.request_stop();
        o2Worker_.join();
    }
}

void TraceController::startTrace(const TraceRequest& req) {
    const uint64_t reqId = activeRequestId_.fetch_add(1) + 1;
    if (worker_.joinable()) {
        worker_.request_stop();
        worker_.join();
    }

    runningBackground_.store(false);
    runningForeground_.store(true);
    emit traceStarted(QString::fromStdString(req.filePath));

    worker_ = std::jthread([this, req, reqId](std::stop_token stop) {
        TraceResult res = tracer_->trace(req, stop);
        QMetaObject::invokeMethod(
            this,
            [this, reqId, res = std::move(res)]() mutable {
                if (reqId != activeRequestId_.load()) {
                    return;
                }
                runningForeground_.store(false);
                if (res.cancelled) {
                    emit traceCancelled();
                } else {
                    emit traceFinished(res);
                }
                pumpNextBackground();
            },
            Qt::QueuedConnection
        );
    });
}

void TraceController::enqueueBackgroundTrace(const QString& islandId, const TraceRequest& req) {
    for (auto& existing : bgQueue_) {
        if (existing.islandId == islandId) {
            existing.req = req;
            pumpNextBackground();
            return;
        }
    }
    bgQueue_.push_back({islandId, req});
    pumpNextBackground();
}

void TraceController::clearBackgroundQueue() {
    bgQueue_.clear();
}

void TraceController::pumpNextBackground() {
    if (runningForeground_.load() || runningBackground_.load() || bgQueue_.empty()) {
        return;
    }

    const BgJob job = std::move(bgQueue_.front());
    bgQueue_.pop_front();

    const uint64_t reqId = activeRequestId_.fetch_add(1) + 1;
    if (worker_.joinable()) {
        worker_.request_stop();
        worker_.join();
    }

    runningBackground_.store(true);
    worker_ = std::jthread([this, job, reqId](std::stop_token stop) {
        TraceResult res = tracer_->trace(job.req, stop);
        QMetaObject::invokeMethod(
            this,
            [this, job, reqId, res = std::move(res)]() mutable {
                if (reqId != activeRequestId_.load()) {
                    return;
                }
                runningBackground_.store(false);
                if (!res.cancelled) {
                    emit backgroundTraceFinished(job.islandId, res);
                }
                pumpNextBackground();
            },
            Qt::QueuedConnection
        );
    });
}

void TraceController::cancel() {
    if (!runningForeground_.load() && !runningBackground_.load()) return;
    activeRequestId_.fetch_add(1);
    if (worker_.joinable()) {
        worker_.request_stop();
        worker_.join();
    }
    const bool wasFg = runningForeground_.exchange(false);
    runningBackground_.store(false);
    if (wasFg) emit traceCancelled();
}

void TraceController::requestO2Asm(
    const QString& sourceHash,
    const QString& targetPath,
    LangStandard standard
) {
    if (sourceHash.isEmpty() || targetPath.isEmpty()) return;
    if (o2Cache_.contains(sourceHash)) {
        emit o2AsmReady(sourceHash, o2Cache_.value(sourceHash));
        return;
    }

    const uint64_t reqId = o2RequestId_.fetch_add(1) + 1;
    if (o2Worker_.joinable()) {
        o2Worker_.request_stop();
        o2Worker_.join();
    }

    o2Worker_ = std::jthread([this, reqId, sourceHash, targetPath, standard](std::stop_token stop) {
        AsmUnit unit;
        unit.optLevel = "-O2";

        QStringList compileSources;
        QStringList allProjectFiles;
        QString includeDir;
        QString primarySrc;
        CompilerRunner::resolveTargetSources(targetPath, compileSources, allProjectFiles, includeDir, primarySrc);

        QTemporaryDir tmpDir(QDir::tempPath() + "/cviz_o2_XXXXXX");
        if (!tmpDir.isValid()) {
            unit.error = "Failed to create temp directory for -O2 disassembly.";
        } else {
#ifdef Q_OS_WIN
            const QString binPath = tmpDir.filePath(QStringLiteral("cviz_o2_bin.exe"));
#else
            const QString binPath = tmpDir.filePath(QStringLiteral("cviz_o2_bin"));
#endif
            CompilerRunner runner({}, {});
            const CompileOutcome out = runner.compile(
                compileSources,
                includeDir,
                binPath,
                standard,
                5000,
                stop,
                QStringLiteral("-O2"),
                false
            );
            if (out.cancelled || stop.stop_requested()) return;
            if (!out.ok) {
                unit.error = out.error ? out.error->raw : "Failed to compile with -O2.";
            } else {
                unit = runner.disassembleBinary(binPath, allProjectFiles, QStringLiteral("-O2"));
            }
        }

        if (stop.stop_requested()) return;
        QMetaObject::invokeMethod(
            this,
            [this, reqId, sourceHash, unit = std::move(unit)]() mutable {
                if (reqId != o2RequestId_.load()) return;
                if (unit.available) {
                    o2Cache_.insert(sourceHash, unit);
                }
                emit o2AsmReady(sourceHash, unit);
            },
            Qt::QueuedConnection
        );
    });
}

} // namespace cviz
