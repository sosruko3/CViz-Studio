#pragma once

#include "core/ITracer.hpp"

#include <QMap>
#include <QObject>
#include <QString>
#include <atomic>
#include <cstdint>
#include <deque>
#include <memory>
#include <thread>

namespace cviz {

class TraceController : public QObject {
    Q_OBJECT
public:
    explicit TraceController(std::unique_ptr<ITracer> tracer, QObject* parent = nullptr);
    ~TraceController() override;

    bool isRunning() const { return runningForeground_.load(); }

public slots:
    void startTrace(const cviz::TraceRequest& req);
    void enqueueBackgroundTrace(const QString& islandId, const cviz::TraceRequest& req);
    void clearBackgroundQueue();
    void cancel();
    void requestO2Asm(const QString& sourceHash, const QString& targetPath, cviz::LangStandard standard);

signals:
    void traceStarted(const QString& filePath);
    void traceFinished(const cviz::TraceResult& result);
    void traceCancelled();
    void backgroundTraceFinished(const QString& islandId, const cviz::TraceResult& result);
    void o2AsmReady(const QString& sourceHash, const cviz::AsmUnit& asmUnit);

private:
    struct BgJob {
        QString islandId;
        TraceRequest req;
    };

    void pumpNextBackground();

    std::unique_ptr<ITracer> tracer_;
    std::atomic<uint64_t> activeRequestId_{0};
    std::atomic<bool> runningForeground_{false};
    std::atomic<bool> runningBackground_{false};
    std::deque<BgJob> bgQueue_;
    std::thread worker_;
    StopSource workerStop_;

    std::atomic<uint64_t> o2RequestId_{0};
    QMap<QString, AsmUnit> o2Cache_;
    std::thread o2Worker_;
    StopSource o2WorkerStop_;
};

} // namespace cviz
