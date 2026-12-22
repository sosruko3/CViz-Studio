#pragma once

#include "core/TraceModel.hpp"

#include <QProcess>
#include <QString>

#include <string>
#include <vector>

namespace cviz::TraceJson {

/** Reads a text file into LF-normalized lines (dropping a trailing empty line). */
std::vector<std::string> readLines(const QString& path);

/** Builds a synthetic single-step diagnostic/error TraceStep. */
TraceStep makeErrorStep(
    const std::string& event,
    const std::string& msg,
    const std::string& file,
    const std::string& stdoutText = ""
);

/** Terminates a child process (and its full tree on Windows) cleanly. */
void terminateProcessTree(QProcess& proc);

/**
 * Parses a tracer JSON file produced by gdb_tracer.py or lldb_tracer.py into `result`.
 * Returns true on success; on failure, appends a diagnostic error step to `result.steps`.
 */
bool parseTraceJsonFile(
    const QString& jsonPath,
    const QString& primarySrc,
    TraceResult& result
);

} // namespace cviz::TraceJson
