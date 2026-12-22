#include "backend/AppPaths.hpp"
#include "backend/GdbPythonTracer.hpp"
#include "backend/LldbPythonTracer.hpp"
#include "backend/ThemeManager.hpp"
#include "backend/TraceController.hpp"
#include "backend/WorkspaceManager.hpp"
#include "ui/IconFactory.hpp"
#include "ui/MainWindow.hpp"

#include <QApplication>
#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QFileInfo>
#include <QIcon>
#include <memory>

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    app.setApplicationName("cviz-studio");
#ifdef CVIZ_VERSION
    app.setApplicationVersion(QStringLiteral(CVIZ_VERSION));
#endif
    app.setApplicationDisplayName("CViz Studio");
    app.setOrganizationName("cviz-studio");
    app.setDesktopFileName("cviz-studio");

    QCommandLineParser parser;
    parser.setApplicationDescription("C/C++20 Data Structures World & Low-Level Studio");
    parser.addHelpOption();
    parser.addVersionOption();
    QCommandLineOption workspaceOpt(
        {"w", "workspace"},
        "Directory to store C/C++ sketches and world.json.",
        "dir"
    );
    parser.addOption(workspaceOpt);
    parser.process(app);

#ifdef CVIZ_SOURCE_DIR
    const QString compiledSourceDir = QStringLiteral(CVIZ_SOURCE_DIR);
#else
    const QString compiledSourceDir;
#endif

    const QString appDir = QApplication::applicationDirPath();
    const QString root = cviz::AppPaths::resolveAssetRoot(
        appDir,
        qEnvironmentVariable("CVIZ_ASSET_DIR"),
        compiledSourceDir
    );
    const QString iconPng = root + "/resources/icons/cviz-studio.png";
    const QString iconIco = root + "/resources/icons/cviz-studio.ico";
#ifdef Q_OS_WIN
    // Prefer multi-resolution .ico on Windows for crisp taskbar/Alt-Tab icons.
    if (QFileInfo::exists(iconIco)) {
        app.setWindowIcon(QIcon(iconIco));
    } else if (QFileInfo::exists(iconPng)) {
        app.setWindowIcon(QIcon(iconPng));
    }
#else
    if (QFileInfo::exists(iconPng)) {
        app.setWindowIcon(QIcon(iconPng));
    } else if (QFileInfo::exists(iconIco)) {
        app.setWindowIcon(QIcon(iconIco));
    }
#endif

    const QString themesDir = root + "/themes";
    const QString qssTpl = root + "/resources/style.qss.in";
    const QString gdbScript = root + "/resources/tracer/gdb_tracer.py";
    const QString lldbScript = root + "/resources/tracer/lldb_tracer.py";
    const QString unbufHeader = root + "/resources/tracer/unbuf.h";
    const QString cppMemhook = root + "/resources/tracer/cviz_cpp_memhook.cpp";
    const QString templatesDir = root + "/resources/templates";
    const QString workspaceDir = cviz::AppPaths::resolveWorkspaceDir(
        appDir,
        root,
        parser.value(workspaceOpt),
        qEnvironmentVariable("CVIZ_WORKSPACE"),
        compiledSourceDir
    );
    cviz::AppPaths::seedWorkspaceIfEmpty(workspaceDir, templatesDir);
    cviz::setUiIconsDir(root + "/resources/icons/ui");

    cviz::ThemeManager themeMgr(themesDir, qssTpl);
    cviz::WorkspaceManager workspaceMgr(workspaceDir, templatesDir);

#ifdef Q_OS_MACOS
    auto tracer = std::make_unique<cviz::LldbPythonTracer>(lldbScript, unbufHeader, cppMemhook, workspaceDir);
#else
    auto tracer = std::make_unique<cviz::GdbPythonTracer>(gdbScript, unbufHeader, cppMemhook, workspaceDir);
#endif
    cviz::TraceController traceCtrl(std::move(tracer));

    cviz::MainWindow win(&themeMgr, &workspaceMgr, &traceCtrl);
    win.show();

    return app.exec();
}
