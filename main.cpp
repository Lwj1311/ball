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

    // Keep a generated icon asset beside the executable for reference.
    const QString iconPath = directory + QStringLiteral("/app_icon.png");
    if (!QFile::exists(iconPath)) {
        IconFactory::makeIcon(256).save(iconPath);
    }

    FloatingBall ball;
    ball.show();

    return app.exec();
}
