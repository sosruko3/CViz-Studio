#include "backend/GdbPythonTracer.hpp"
#include "backend/ThemeManager.hpp"
#include "backend/TraceController.hpp"
#include "backend/WorkspaceManager.hpp"
#include "ui/IconFactory.hpp"
#include "ui/MainWindow.hpp"

#include <QApplication>
#include <QDir>
#include <QFileInfo>
#include <QIcon>
#include <memory>

namespace {

QString resolveAssetRoot() {
    const QString appDir = QApplication::applicationDirPath();
    if (QFileInfo::exists(appDir + "/themes")) return appDir;
    return QStringLiteral(CVIZ_SOURCE_DIR);
}

} // namespace

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    app.setApplicationName("cviz-studio");
    app.setApplicationDisplayName("CViz Studio");
    app.setOrganizationName("cviz-studio");
    app.setDesktopFileName("cviz-studio");

    const QString root = resolveAssetRoot();
    const QString iconPng = root + "/resources/icons/cviz-studio.png";
    const QString iconIco = root + "/resources/icons/cviz-studio.ico";
    if (QFileInfo::exists(iconPng)) {
        app.setWindowIcon(QIcon(iconPng));
    } else if (QFileInfo::exists(iconIco)) {
        app.setWindowIcon(QIcon(iconIco));
    }
    const QString themesDir = root + "/themes";
    const QString qssTpl = root + "/resources/style.qss.in";
    const QString gdbScript = root + "/resources/tracer/gdb_tracer.py";
    const QString unbufHeader = root + "/resources/tracer/unbuf.h";
    const QString cppMemhook = root + "/resources/tracer/cviz_cpp_memhook.cpp";
    const QString workspaceDir = root + "/workspace";
    const QString templatesDir = root + "/resources/templates";
    cviz::setUiIconsDir(root + "/resources/icons/ui");

    cviz::ThemeManager themeMgr(themesDir, qssTpl);
    cviz::WorkspaceManager workspaceMgr(workspaceDir, templatesDir);

    auto tracer = std::make_unique<cviz::GdbPythonTracer>(gdbScript, unbufHeader, cppMemhook, workspaceDir);
    cviz::TraceController traceCtrl(std::move(tracer));

    cviz::MainWindow win(&themeMgr, &workspaceMgr, &traceCtrl);
    win.show();

    return app.exec();
}
