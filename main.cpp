#include "actioncatalog.h"
#include "floatingball.h"
#include "iconfactory.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QCoreApplication>
#include <QCursor>
#include <QFile>
#include <QGuiApplication>
#include <QPixmap>
#include <QScreen>
#include <QTextStream>
#include <QTimer>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

#ifdef Q_OS_WIN
namespace {
// A named kernel mutex lives exactly as long as the owning process: no stale
// lock after a crash and no connect/listen race. "Local\\" scopes it to the
// current logon session, so other users' sessions stay independent.
constexpr wchar_t kInstanceMutexName[] = L"Local\\DesktopFloatingBall_SingleInstance";
// Must match setWindowTitle() in floatingball.cpp.
constexpr wchar_t kMainWindowTitle[] = L"DesktopFloatingBall_MainWindow";
// Must match kActivateMessage in floatingball.cpp.
constexpr UINT kActivateMessage = WM_APP + 1;

// Returns true if this process owns the one and only ball. Otherwise it
// notifies the running instance and asks the caller to exit.
bool acquireSingleInstance()
{
    static HANDLE mutex = ::CreateMutexW(nullptr, FALSE, kInstanceMutexName);
    if (!mutex) {
        return true;    // never block startup if the OS refuses the mutex
    }
    if (::GetLastError() != ERROR_ALREADY_EXISTS) {
        return true;
    }

    if (HWND window = ::FindWindowW(nullptr, kMainWindowTitle)) {
        ::ShowWindow(window, ::IsIconic(window) ? SW_RESTORE : SW_SHOW);
        ::SetForegroundWindow(window);
        ::PostMessageW(window, kActivateMessage, 0, 0);
    }
    return false;
}
}  // namespace
#endif

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("DesktopFloatingBall"));
    app.setOrganizationName(QStringLiteral("WorkBuddy"));
    app.setApplicationVersion(QStringLiteral("1.0.0"));
    app.setQuitOnLastWindowClosed(false);

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("Desktop floating ball built with Qt 6.8.3"));
    parser.addHelpOption();
    parser.addVersionOption();
    parser.addOption({QStringLiteral("export-icon"),
                      QStringLiteral("Export the generated PNG icon next to the executable and exit.")});
    parser.addOption({QStringLiteral("export-preview"),
                      QStringLiteral("Export a rendered ball preview PNG and exit.")});
    parser.addOption({QStringLiteral("capture-desktop"),
                      QStringLiteral("Capture the primary screen to PNG and exit.")});
    parser.addOption({QStringLiteral("capture-radial"),
                      QStringLiteral("Show the radial starfield menu and export a screenshot.")});
    parser.addOption({QStringLiteral("reset-actions"),
                      QStringLiteral("Rewrite actions.json with the default menu and exit.")});
    parser.addOption({QStringLiteral("enable-autostart"),
                      QStringLiteral("Launch the ball at Windows startup and exit.")});
    parser.addOption({QStringLiteral("disable-autostart"),
                      QStringLiteral("Remove the ball from Windows startup and exit.")});
    parser.addOption({QStringLiteral("autostart-status"),
                      QStringLiteral("Print whether startup launch is enabled and exit.")});
    parser.process(app);

    const QString directory = QCoreApplication::applicationDirPath();

    if (parser.isSet(QStringLiteral("reset-actions"))) {
        return ActionCatalog::instance().saveDefaults() ? 0 : 1;
    }

    if (parser.isSet(QStringLiteral("enable-autostart"))) {
        return FloatingBall::setAutostartEnabled(true) ? 0 : 1;
    }
    if (parser.isSet(QStringLiteral("disable-autostart"))) {
        return FloatingBall::setAutostartEnabled(false) ? 0 : 1;
    }
    if (parser.isSet(QStringLiteral("autostart-status"))) {
        QTextStream(stdout) << (FloatingBall::autostartEnabled()
                                    ? QStringLiteral("enabled")
                                    : QStringLiteral("disabled"))
                            << Qt::endl;
        return 0;
    }

    if (parser.isSet(QStringLiteral("export-icon")) ||
        parser.isSet(QStringLiteral("export-preview"))) {
        if (parser.isSet(QStringLiteral("export-icon"))) {
            const bool pngOk = IconFactory::makeIcon(256)
                                   .save(directory + QStringLiteral("/app_icon.png"));
            const bool icoOk = IconFactory::saveIco(directory + QStringLiteral("/app_icon.ico"));
            return (pngOk && icoOk) ? 0 : 1;
        }
        const QPixmap image = IconFactory::makeIcon(256);
        return image.save(directory + QStringLiteral("/preview.png")) ? 0 : 1;
    }

    if (parser.isSet(QStringLiteral("capture-desktop"))) {
        QScreen *screen = QGuiApplication::primaryScreen();
        if (!screen) {
            return 1;
        }
        const QPixmap image = screen->grabWindow(0);
        return image.save(directory + "/desktop_check.png") ? 0 : 1;
    }

    if (parser.isSet(QStringLiteral("capture-radial"))) {
        FloatingBall ball;
        ball.show();
        // The window is only reported visible once the event loop has run.
        QTimer::singleShot(0, [&ball]() {
            QCursor::setPos(ball.mapToGlobal(ball.rect().center()));
            ball.openRadial();
        });
        QTimer::singleShot(900, [&directory, &ball]() {
            QScreen *screen = QGuiApplication::primaryScreen();
            if (screen) {
                screen->grabWindow(0).save(directory + "/radial_preview.png");
            }
            ball.grab().save(directory + "/radial_widget.png");
            qApp->quit();
        });
        return app.exec();
    }

#ifdef Q_OS_WIN
    // CLI helpers and the --capture-radial diagnostic above stay usable while
    // the ball is running (e.g. rewriting actions.json or checking autostart).
    // Only the normal interactive launch is guarded; a second launch forwards
    // the request to the existing ball and exits.
    if (!acquireSingleInstance()) {
        return 0;
    }
#endif

    // Keep a generated icon asset beside the executable for reference.
    const QString iconPath = directory + QStringLiteral("/app_icon.png");
    if (!QFile::exists(iconPath)) {
        IconFactory::makeIcon(256).save(iconPath);
    }

    FloatingBall ball;
    ball.show();

    return app.exec();
}
