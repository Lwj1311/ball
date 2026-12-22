#include "floatingball.h"

#include "comicmenu.h"
#include "iconfactory.h"

#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QContextMenuEvent>
#include <QCoreApplication>
#include <QCursor>
#include <QDir>
#include <QDebug>
#include <QEnterEvent>
#include <QFile>
#include <QGuiApplication>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QProcess>
#include <QPropertyAnimation>
#include <QRandomGenerator>
#include <QScreen>
#include <QWheelEvent>

#include <QtGlobal>
#include <QtMath>

#include <string>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace {
#ifdef Q_OS_WIN
// Posted by main.cpp when a second copy of the executable is launched.
// Must stay in sync with kActivateMessage in main.cpp.
constexpr UINT kActivateMessage = WM_APP + 1;
#endif
constexpr double PI = 3.14159265358979323846;
// The window is wider than the ball so click ripples are not clipped; the
// inset keeps the ball itself the same distance from the screen edge.
constexpr int kEdgeInset = 14;
// The cat may wander a little, but always stays near its home position.
constexpr double kWalkRadius = 78.0;      // max horizontal roam from home
constexpr double kIntroDuration = 0.85;   // seconds, pop-in on startup
// Ring unfold timing. The orbit waits until the click hop reaches its apex so
// the ring blooms out of the ball at the top of the jump and finishes opening
// around the landing, instead of racing ahead of the hop.
constexpr double kRingExpandDuration = 0.24;   // seconds, ease-out cubic
constexpr qint64 kRingRevealFallbackMs = 320;  // wait cap if the hop is suppressed

const QColor ink(43, 43, 58);

QString firstExisting(const QStringList &paths)
{
    for (const QString &path : paths) {
        if (QFile::exists(path)) {
            return path;
        }
    }
    return QString();
}

// Startup is registered per-user so no administrator rights are required.
// The quoted path keeps things correct even if the install directory has spaces.
const char *kRunKey = "HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Run";
const char *kRunEntry = "DesktopFloatingBall";

QString runCommand()
{
    const QString exe = QDir::toNativeSeparators(QCoreApplication::applicationFilePath());
    return QStringLiteral("\"%1\"").arg(exe);
}

// Prefer Notepad++ when it is installed in a common location or registered
// in the Windows uninstall keys; fall back to the built-in Notepad.
QString notepadExecutable()
{
    QStringList candidates;
    const QString programFiles = qEnvironmentVariable("ProgramFiles");
    const QString programFilesX86 = qEnvironmentVariable("ProgramFiles(x86)");
    const QString localAppData = qEnvironmentVariable("LOCALAPPDATA");
    if (!programFiles.isEmpty()) {
        candidates << programFiles + QStringLiteral("/Notepad++/notepad++.exe");
    }
    if (!programFilesX86.isEmpty()) {
        candidates << programFilesX86 + QStringLiteral("/Notepad++/notepad++.exe");
    }
    if (!localAppData.isEmpty()) {
        candidates << localAppData + QStringLiteral("/Programs/Notepad++/notepad++.exe");
    }
    candidates << QStringLiteral("C:/Program Files/Notepad++/notepad++.exe")
               << QStringLiteral("C:/Program Files (x86)/Notepad++/notepad++.exe");

    const QString found = firstExisting(candidates);
    if (!found.isEmpty()) {
        return found;
    }

    const QStringList uninstallKeys = {
        QStringLiteral("HKEY_LOCAL_MACHINE\\SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\Notepad++"),
        QStringLiteral("HKEY_LOCAL_MACHINE\\SOFTWARE\\WOW6432Node\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\Notepad++"),
        QStringLiteral("HKEY_CURRENT_USER\\SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\Notepad++")
    };
    for (const QString &key : uninstallKeys) {
        QSettings settings(key, QSettings::NativeFormat);
        const QString install = settings.value(QStringLiteral("InstallLocation")).toString();
        if (!install.isEmpty() && QFile::exists(install + QStringLiteral("/notepad++.exe"))) {
            return install + QStringLiteral("/notepad++.exe");
        }
        const QString displayIcon = settings.value(QStringLiteral("DisplayIcon")).toString();
        const QString iconPath = displayIcon.split(QLatin1Char(',')).first();
        if (!iconPath.isEmpty() && QFile::exists(iconPath)) {
            return iconPath;
        }
    }
    return QStringLiteral("notepad.exe");
}

// Locate vcvarsall.bat from the newest Visual Studio installation that has
// the VC++ tools. Covers both the VS2022 Developer Prompt and the VS2026
// Native Tools Prompt without hardcoding a version.
// Values come from actions.json and end up inside a generated .bat line
// `set "KEY=VALUE"`, so escape cmd metacharacters to keep it a single command.
QString escapeBatValue(const QString &value)
{
    QString out;
    out.reserve(value.size());
    for (const QChar c : value) {
        if (c == u'%') {
            out += QStringLiteral("%%");
        } else if (c == u'^' || c == u'&' || c == u'|' || c == u'<'
                   || c == u'>' || c == u'(' || c == u')' || c == u'!') {
            out += QLatin1Char('^');
            out += c;
        } else if (c != u'"') {
            out += c;
        }
    }
    return out;
}

QString vcvarsallPath()
{
    const QString programFiles = qEnvironmentVariable("ProgramFiles");
    const QString programFilesX86 = qEnvironmentVariable("ProgramFiles(x86)");
    const QString installerDir = programFilesX86.isEmpty()
                                     ? QStringLiteral("C:/Program Files (x86)")
                                     : programFilesX86;
    const QString vswhere = installerDir
                            + QStringLiteral("/Microsoft Visual Studio/Installer/vswhere.exe");
    if (QFile::exists(vswhere)) {
        QProcess probe;
        probe.start(vswhere, QStringList()
                    << QStringLiteral("-products") << QStringLiteral("*")
                    << QStringLiteral("-requires")
                    << QStringLiteral("Microsoft.VisualStudio.Component.VC.Tools.x86.x64")
                    << QStringLiteral("-property") << QStringLiteral("installationPath")
                    << QStringLiteral("-latest"));
        if (probe.waitForFinished(5000)) {
            const QString install =
                QString::fromLocal8Bit(probe.readAllStandardOutput()).trimmed();
            if (!install.isEmpty()) {
                const QString candidate = install
                                          + QStringLiteral("/VC/Auxiliary/Build/vcvarsall.bat");
                if (QFile::exists(candidate)) {
                    return candidate;
                }
            }
        }
    }

    QStringList roots;
    if (!programFiles.isEmpty()) {
        roots << programFiles;
    }
    roots << QStringLiteral("C:/Program Files");
    QStringList candidates;
    for (const QString &root : roots) {
        for (const QString &year : {QStringLiteral("2026"), QStringLiteral("2022")}) {
            for (const QString &edition : {QStringLiteral("Community"),
                                           QStringLiteral("Professional"),
                                           QStringLiteral("Enterprise")}) {
                candidates << root + QStringLiteral("/Microsoft Visual Studio/")
                              + year + QStringLiteral("/") + edition
                              + QStringLiteral("/VC/Auxiliary/Build/vcvarsall.bat");
            }
        }
    }
    return firstExisting(candidates);
}
}

FloatingBall::FloatingBall(QWidget *parent)
    : QWidget(parent)
    , m_settings(QCoreApplication::organizationName() + "/" +
                     QCoreApplication::applicationName(),
                 QCoreApplication::applicationName())
{
    setWindowFlags(Qt::FramelessWindowHint | Qt::Tool | Qt::WindowStaysOnTopHint);
    setAttribute(Qt::WA_TranslucentBackground, true);
    setFixedSize(m_windowSize);
    setMouseTracking(true);
    setWindowIcon(IconFactory::makeTrayIcon());
    // Stable title used by a second launch to find this window with FindWindow.
    // Invisible because the ball is frameless and uses Qt::Tool.
    setWindowTitle(QStringLiteral("DesktopFloatingBall_MainWindow"));

    syncActions();

    loadState();
    m_opacityBeforeDim = m_opacity;
    setWindowOpacity(m_opacity);
    m_homePos = pos();

    // Pop in from just below the home spot so startup never looks frozen.
    QScreen *introScreen = QGuiApplication::primaryScreen();
    const QRect introArea = introScreen ? introScreen->availableGeometry()
                                        : QRect(0, 0, 1920, 1080);
    m_introOrigin = m_homePos + QPoint(0, 96);
    if (m_introOrigin.y() + height() > introArea.bottom()) {
        m_introOrigin.setY(qMax(introArea.top(), m_homePos.y() - 96));
    }
    move(m_introOrigin);

    buildTray();

    m_elapsed.start();
    m_introStart = m_elapsed.elapsed();
    m_bounceVel = -95.0;
    m_squashStart = m_elapsed.elapsed();
    m_squashDepth = BallPhysics::kSquashHeavyDepth;
    spawnSparkles(8);
    m_nextAnimationAt = 1600;
    m_nextBlinkAt = 900;
    m_timer.setInterval(16);
    connect(&m_timer, &QTimer::timeout, this, &FloatingBall::animate);
    m_timer.start();
}

FloatingBall::~FloatingBall()
{
    closeRadial();
    saveState();
}

bool FloatingBall::nativeEvent(const QByteArray &eventType, void *message,
                               qintptr *result)
{
#ifdef Q_OS_WIN
    const MSG *msg = static_cast<const MSG *>(message);
    if (msg && msg->message == kActivateMessage) {
        // Another copy of the executable was launched. Bring this ball
        // forward and show a brief sparkle so the user gets a clear response
        // instead of a silent exit or a second cat on the desktop.
        if (!isVisible()) {
            show();
        }
        raise();
        activateWindow();
        // Do not open the starfield menu here: the cursor is usually far away
        // (the user double-clicked the exe), so animate() would close it on
        // the very next frame. A ripple plus sparkles is a clear, brief
        // "already running, over here" response instead.
        addRipple();
        spawnSparkles(12);
        if (result) {
            *result = 0;
        }
        return true;
    }
#else
    Q_UNUSED(message);
    Q_UNUSED(result);
#endif
    return QWidget::nativeEvent(eventType, message, result);
}

void FloatingBall::loadState()
{
    m_opacity = m_settings.value(QStringLiteral("general/opacity"), 0.94).toDouble();
    m_alwaysOnTop = m_settings.value("general/alwaysOnTop", true).toBool();
    const int outfitValue = m_settings.value("general/outfit", 0).toInt();
    if (outfitValue >= static_cast<int>(BallOutfit::None)
        && outfitValue <= static_cast<int>(BallOutfit::Cape)) {
        m_outfit = static_cast<BallOutfit>(outfitValue);
    } else {
        m_outfit = BallOutfit::None;
    }
    m_opacity = qBound(0.30, m_opacity, 1.0);

    const QByteArray geometry = m_settings.value("geometry").toByteArray();
    if (!geometry.isEmpty() && restoreGeometry(geometry)) {
        // Never inherit the expanded radial size as the idle window size.
        setFixedSize(m_windowSize);
        return;
    }

    const QRect available = QGuiApplication::primaryScreen()->availableGeometry();
    move(available.right() - width() - kEdgeInset, available.top() + 110);
}

void FloatingBall::saveState()
{
    if (!m_radialOpen) {
        // Persist the home spot, not a transient walk position.
        const QPoint current = pos();
        const bool shifted = (current != m_homePos);
        if (shifted) {
            move(m_homePos);
        }
        m_settings.setValue("geometry", saveGeometry());
        if (shifted) {
            move(current);
        }
    }
    m_settings.setValue("general/opacity", m_opacity);
    m_settings.setValue("general/alwaysOnTop", m_alwaysOnTop);
    m_settings.setValue("general/outfit", static_cast<int>(m_outfit));
    m_settings.sync();
}

void FloatingBall::buildTray()
{
    if (!QSystemTrayIcon::isSystemTrayAvailable()) {
        return;
    }

    m_tray = new QSystemTrayIcon(IconFactory::makeTrayIcon(), this);

    QMenu *trayMenu = new ComicMenu();
    QAction *toggle = trayMenu->addAction(QStringLiteral("显示 / 隐藏悬浮球"));
    connect(toggle, &QAction::triggered, this, &FloatingBall::toggleVisibleFromTray);
    QAction *perform = trayMenu->addAction(QStringLiteral("让小猫表演"));
    connect(perform, &QAction::triggered, this, &FloatingBall::playRandomAnimation);
    QAction *reload = trayMenu->addAction(QStringLiteral("重载菜单配置"));
    connect(reload, &QAction::triggered, this, &FloatingBall::reloadActions);

    QMenu *outfitMenu = new ComicMenu(trayMenu, true);
    outfitMenu->setTitle(QStringLiteral("换装"));
    QActionGroup *outfitGroup = new QActionGroup(this);
    outfitGroup->setExclusive(true);
    struct OutfitEntry {
        BallOutfit outfit;
        const char *label;
    };
    const OutfitEntry outfitEntries[] = {
        {BallOutfit::None, "原版"},
        {BallOutfit::Scarf, "红围巾"},
        {BallOutfit::Sailor, "水手服"},
        {BallOutfit::Cape, "星夜披风"}
    };
    for (const OutfitEntry &entry : outfitEntries) {
        QAction *outfitAction =
            outfitMenu->addAction(QString::fromUtf8(entry.label));
        outfitAction->setCheckable(true);
        outfitAction->setChecked(m_outfit == entry.outfit);
        outfitGroup->addAction(outfitAction);
        const BallOutfit outfit = entry.outfit;
        connect(outfitAction, &QAction::triggered, this,
                [this, outfit]() { setOutfit(outfit); });
    }
    trayMenu->addMenu(outfitMenu);

    // Plain (non-checkable) entry: the on/off state is spelled out in the
    // label so no check-box column has to be reserved in the tray menu.
    m_autostartAction = trayMenu->addAction(QStringLiteral("开机自启动"));
    auto refreshAutostartLabel = [this]() {
        m_autostartAction->setText(
            autostartEnabled() ? QStringLiteral("开机自启动（开）")
                               : QStringLiteral("开机自启动（关）"));
    };
    refreshAutostartLabel();
    connect(m_autostartAction, &QAction::triggered, this,
            [this, refreshAutostartLabel]() {
                setAutostartEnabled(!autostartEnabled());
                refreshAutostartLabel();
            });
    connect(trayMenu, &QMenu::aboutToShow, this, refreshAutostartLabel);
    trayMenu->addSeparator();
    QAction *quit = trayMenu->addAction(QStringLiteral("退出"));
    connect(quit, &QAction::triggered, this, &FloatingBall::quitApp);
    m_tray->setContextMenu(trayMenu);

    connect(m_tray, &QSystemTrayIcon::activated, this, &FloatingBall::trayActivated);
    m_tray->show();
}

void FloatingBall::syncActions()
{
    m_actions = ActionCatalog::instance().actions();
    m_actionRects.resize(m_actions.size());
    // Rasterise the badge artwork once, now, instead of on the first frame
    // that happens to show the radial menu.
    QStringList iconPaths;
    iconPaths.reserve(m_actions.size());
    for (const ActionDef &action : m_actions) {
        iconPaths.append(action.icon);
    }
    IconFactory::preloadBadges(iconPaths);
    if (m_radialOpen) {
        refreshActionRects();
    }
}

void FloatingBall::reloadActions()
{
    ActionCatalog::instance().reload();
    if (m_radialOpen) {
        closeRadial();
    }
    syncActions();
    addRipple();
}

bool FloatingBall::autostartEnabled()
{
    QSettings settings(QString::fromLatin1(kRunKey), QSettings::NativeFormat);
    return settings.contains(QString::fromLatin1(kRunEntry));
}

bool FloatingBall::setAutostartEnabled(bool enabled)
{
    QSettings settings(QString::fromLatin1(kRunKey), QSettings::NativeFormat);
    if (enabled) {
        settings.setValue(QString::fromLatin1(kRunEntry), runCommand());
    } else {
        settings.remove(QString::fromLatin1(kRunEntry));
    }
    settings.sync();
    return settings.status() == QSettings::NoError;
}

void FloatingBall::applyAlwaysOnTop()
{
    Qt::WindowFlags flags = windowFlags();
    if (m_alwaysOnTop) {
        flags |= Qt::WindowStaysOnTopHint;
    } else {
        flags &= ~Qt::WindowStaysOnTopHint;
    }
    setWindowFlags(flags);
    show();
    raise();
}

void FloatingBall::setOpacityLevel(double value)
{
    m_opacity = qBound(0.30, value, 1.0);
    setWindowOpacity(m_opacity);
    m_settings.setValue("general/opacity", m_opacity);
}

void FloatingBall::toggleAlwaysOnTop(bool enabled)
{
    m_alwaysOnTop = enabled;
    applyAlwaysOnTop();
    saveState();
}

void FloatingBall::openExplorer()
{
    QProcess::startDetached(QStringLiteral("explorer.exe"));
}

void FloatingBall::openNotepad()
{
    QProcess::startDetached(notepadExecutable());
}

void FloatingBall::openCalculator()
{
    QProcess::startDetached(QStringLiteral("cmd.exe"),
                            QStringList() << "/c" << "start" << "" << "calc.exe");
}

void FloatingBall::openTaskManager()
{
    QProcess::startDetached(QStringLiteral("taskmgr.exe"));
}

void FloatingBall::showDesktop()
{
#ifdef Q_OS_WIN
    keybd_event(VK_LWIN, 0, 0, 0);
    keybd_event(0x44, 0, 0, 0);             // 'D'
    keybd_event(0x44, 0, KEYEVENTF_KEYUP, 0);
    keybd_event(VK_LWIN, 0, KEYEVENTF_KEYUP, 0);
#endif
}

void FloatingBall::lockScreen()
{
#ifdef Q_OS_WIN
    LockWorkStation();
#endif
}

void FloatingBall::resetPosition()
{
    const QRect available = QGuiApplication::primaryScreen()->availableGeometry();
    const QPoint target(available.right() - width() - kEdgeInset,
                        available.top() + 110);
    m_homePos = target;
    // Let the reset glide finish before the stroll takes over the position.
    m_strollPauseUntil = m_elapsed.elapsed() + 400;
    m_strollCarry = 0.0;
    QPropertyAnimation *animation = new QPropertyAnimation(this, "pos");
    animation->setDuration(320);
    animation->setEasingCurve(QEasingCurve::OutBack);
    animation->setStartValue(pos());
    animation->setEndValue(target);
    animation->start(QAbstractAnimation::DeleteWhenStopped);
    addRipple();
}

void FloatingBall::setOutfit(BallOutfit outfit)
{
    if (m_outfit == outfit) {
        return;
    }
    m_outfit = outfit;
    m_settings.setValue("general/outfit", static_cast<int>(m_outfit));
    m_settings.sync();
    m_bounceVel = -62.0;
    spawnSparkles(9);
    addRipple();
    update();
}

void FloatingBall::openDeveloperCommandPrompt(const ActionDef &action)
{
    const QString vcvars = vcvarsallPath();
    if (vcvars.isEmpty()) {
        qWarning() << "Cannot find vcvarsall.bat - no Visual Studio C++ tools installed";
        return;
    }

    // `shell` in actions.json chooses between the two developer shells:
    //   "cmd"        (default) -> cmd /k wrapper, an interactive cmd prompt
    //   "powershell"           -> wrapper ends in `powershell -NoExit`, which
    //                             inherits the console and the VC environment
    const bool powershell = (action.shell == QLatin1String("powershell"));
    const QString mode = powershell ? QStringLiteral("/c") : QStringLiteral("/k");
    const QString title = powershell
                              ? QStringLiteral("Visual Studio Developer PowerShell")
                              : QStringLiteral("Visual Studio Developer Command Prompt");

    // cmd.exe has its own quoting rules: passing an already-quoted string as a
    // QStringList arg makes Qt escape the inner quotes, which cmd then treats
    // literally. A tiny wrapper .bat (its path is a clean single argument)
    // initializes the VC environment and sets the configured env vars.
    const QString wrapper = QDir::tempPath()
                            + (powershell ? QStringLiteral("/floatingball_vsdevps.bat")
                                          : QStringLiteral("/floatingball_vsdevprompt.bat"));
    QString script = QStringLiteral("@echo off\r\ntitle %1\r\ncall \"%2\" x64\r\n")
                         .arg(title, vcvars);
    for (auto it = action.env.constBegin(); it != action.env.constEnd(); ++it) {
        script += QStringLiteral("set \"%1=%2\"\r\n")
                      .arg(it.key(), escapeBatValue(it.value()));
    }
    if (powershell) {
        // The wrapper is run with /c; PowerShell is the last command so the
        // console stays alive until the user exits PowerShell.
        script += QStringLiteral("powershell.exe -NoLogo -NoExit\r\n");
    }

    QFile bat(wrapper);
    if (!bat.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        qWarning() << "Cannot write VS dev prompt wrapper:" << bat.errorString();
        return;
    }
    bat.write(script.toLocal8Bit());
    bat.close();

#ifdef Q_OS_WIN
    // QProcess::startDetached() inherits the parent's console, so under a
    // debugger the prompt shows up inside the debug output pane instead of
    // popping up its own window. CreateProcessW with CREATE_NEW_CONSOLE forces
    // a fresh, standalone console window. The raw command line avoids
    // Qt's per-argument re-quoting entirely.
    const QString commandLine = QStringLiteral("cmd.exe %1 \"%2\"").arg(mode, wrapper);
    std::wstring buffer = commandLine.toStdWString();
    STARTUPINFOW startup = {};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION info = {};
    if (!CreateProcessW(nullptr, buffer.data(), nullptr, nullptr, FALSE,
                        CREATE_NEW_CONSOLE, nullptr, nullptr, &startup, &info)) {
        qWarning() << "Failed to start VS developer shell, error" << GetLastError();
        return;
    }
    CloseHandle(info.hThread);
    CloseHandle(info.hProcess);
#else
    QProcess::startDetached(QStringLiteral("cmd.exe"),
                            QStringList() << mode << wrapper);
#endif
}

void FloatingBall::quitApp()
{
    closeRadial();
    saveState();
    qApp->quit();
}

void FloatingBall::trayActivated(QSystemTrayIcon::ActivationReason reason)
{
    if (reason == QSystemTrayIcon::Trigger || reason == QSystemTrayIcon::DoubleClick) {
        toggleVisibleFromTray();
    }
}

void FloatingBall::toggleVisibleFromTray()
{
    if (isVisible()) {
        closeRadial();
        hide();
    } else {
        show();
        raise();
        addRipple();
    }
}

void FloatingBall::startAnimation(BallAnimation animation)
{
    m_animation = animation;
    m_animationStart = m_elapsed.elapsed();
    m_animDuration = IconFactory::animationDuration(animation);

    // Walking is only a pose now: the continuous idle stroll owns the actual
    // window movement, so the two never fight over the ball's position.
    if (animation == BallAnimation::Walk) {
        m_walkDir = m_strollDir;
    }
}

void FloatingBall::playRandomAnimation()
{
    if (m_dragging || m_radialOpen || m_flying) {
        return;
    }
    const BallAnimation kinds[] = {
        BallAnimation::Walk, BallAnimation::Dance,
        BallAnimation::PlayBall, BallAnimation::Roll
    };
    int index = QRandomGenerator::global()->bounded(4);
    if (kinds[index] == m_animation) {
        index = (index + 1) % 4;
    }
    startAnimation(kinds[index]);
}

void FloatingBall::spawnHearts(int count)
{
    for (int i = 0; i < count; ++i) {
        FxParticle pt;
        pt.kind = 0;
        pt.color = QRandomGenerator::global()->bounded(3);
        pt.x = -16.0 + 32.0 * QRandomGenerator::global()->generateDouble();
        pt.y = 4.0 + 14.0 * QRandomGenerator::global()->generateDouble();
        pt.vx = -12.0 + 24.0 * QRandomGenerator::global()->generateDouble();
        pt.vy = -24.0 - 16.0 * QRandomGenerator::global()->generateDouble();
        pt.life = 1.1 + 0.5 * QRandomGenerator::global()->generateDouble();
        pt.size = 4.2 + 2.2 * QRandomGenerator::global()->generateDouble();
        pt.rot = -15.0 + 30.0 * QRandomGenerator::global()->generateDouble();
        m_particles.append(pt);
    }
}

void FloatingBall::spawnSparkles(int count)
{
    for (int i = 0; i < count; ++i) {
        FxParticle pt;
        pt.kind = 1;
        pt.color = QRandomGenerator::global()->bounded(5);
        pt.x = -28.0 + 56.0 * QRandomGenerator::global()->generateDouble();
        pt.y = -26.0 + 36.0 * QRandomGenerator::global()->generateDouble();
        pt.vx = -16.0 + 32.0 * QRandomGenerator::global()->generateDouble();
        pt.vy = -12.0 - 14.0 * QRandomGenerator::global()->generateDouble();
        pt.life = 0.7 + 0.4 * QRandomGenerator::global()->generateDouble();
        pt.size = 4.0 + 3.0 * QRandomGenerator::global()->generateDouble();
        pt.rot = 6.28 * QRandomGenerator::global()->generateDouble();
        m_particles.append(pt);
    }
}

void FloatingBall::spawnDust(int count)
{
    for (int i = 0; i < count; ++i) {
        FxParticle pt;
        pt.kind = 3;
        pt.x = -14.0 + 28.0 * QRandomGenerator::global()->generateDouble();
        pt.y = 30.0 + 4.0 * QRandomGenerator::global()->generateDouble();
        pt.vx = (pt.x < 0.0 ? -26.0 : 26.0)
                * (0.6 + 0.8 * QRandomGenerator::global()->generateDouble());
        pt.vy = -4.0 - 8.0 * QRandomGenerator::global()->generateDouble();
        pt.life = 0.55 + 0.35 * QRandomGenerator::global()->generateDouble();
        pt.size = 4.5 + 3.0 * QRandomGenerator::global()->generateDouble();
        m_particles.append(pt);
    }
}

void FloatingBall::spawnPetBurst()
{
    spawnHearts(4);
    spawnSparkles(3);
}

void FloatingBall::addRipple()
{
    m_ripples.append(m_elapsed.elapsed());
    if (m_ripples.size() > 6) {
        m_ripples.removeFirst();
    }
}

// Offset from the window's top-left to the ball body's top-left. The idle
// window is larger than the ball so ripples and squash have room, and the
// physics layer works on the body box so the ball touches the screen edge.
QPoint FloatingBall::bodyOffset() const
{
    return QPoint((m_windowSize.width() - m_normalSize.width()) / 2,
                  (m_windowSize.height() - m_normalSize.height()) / 2);
}

void FloatingBall::startFlight(const QPointF &velocity)
{
    // Build the multi-screen space fresh on every throw so monitor hot-plugging
    // and resolution changes are picked up without a change listener.
    QVector<QRectF> areas;
    QVector<QRectF> panels;
    const QList<QScreen *> screens = QGuiApplication::screens();
    areas.reserve(screens.size());
    panels.reserve(screens.size());
    for (QScreen *screen : screens) {
        if (!screen) {
            continue;
        }
        areas.append(screen->availableGeometry());
        panels.append(screen->geometry());
    }
    const QSizeF body(m_normalSize.width(), m_normalSize.height());
    m_space = BallPhysics::makeSpace(areas, panels, body);

    const QPointF bodyTopLeft = QPointF(pos()) + QPointF(bodyOffset());
    m_flight.x = bodyTopLeft.x();
    m_flight.y = bodyTopLeft.y();
    m_flight.vx = velocity.x();
    m_flight.vy = velocity.y();
    m_flying = true;
    m_wasOnFloor = false;
    m_flightLockScreen = -1;   // allow throwing across monitors
    m_strollCarry = 0.0;
    m_animation = BallAnimation::None;
    m_dragTrail.clear();
    m_dragTarget = QPointF(pos());
    m_windowSettling = false;
}

// ---------- Radial starfield menu ----------

void FloatingBall::openRadial()
{
    if (m_radialOpen || !isVisible()) {
        return;
    }

    // Opening the menu while the ball is still flying parks it where it is.
    if (m_flying) {
        m_flying = false;
        m_wasOnFloor = false;
        m_homePos = pos();
        m_strollCarry = 0.0;
    }

    // Editing actions.json is picked up the next time the menu opens.
    if (ActionCatalog::instance().reloadIfChanged()) {
        syncActions();
    }

    m_animation = BallAnimation::None;
    // Cancel the pop-in right where it is. Snapping back to the home spot in
    // the middle of the intro made the very first click feel like a jump.
    if (m_introStart >= 0) {
        m_introStart = -1;
        m_homePos = pos();
    }
    m_savedCenter = frameGeometry().center();

    // Keep the whole orbit on screen when the ball is near an edge.
    QScreen *screen = QGuiApplication::screenAt(m_savedCenter);
    if (!screen) {
        screen = QGuiApplication::primaryScreen();
    }
    QPoint safeCenter = m_savedCenter;
    if (screen) {
        const QRect available = screen->availableGeometry();
        const int marginX = qMin(m_expandedSize.width() / 2,
                                 available.width() / 3);
        const int marginY = qMin(m_expandedSize.height() / 2,
                                 available.height() / 3);
        safeCenter.setX(qBound(available.left() + marginX,
                               safeCenter.x(), available.right() - marginX));
        safeCenter.setY(qBound(available.top() + marginY,
                               safeCenter.y(), available.bottom() - marginY));
    }

    setFixedSize(m_expandedSize);
    const QPoint expandedTopLeft =
        m_savedCenter - QPoint(m_expandedSize.width() / 2,
                               m_expandedSize.height() / 2);
    // Enlarging the window would shift the ball if the top-left stayed put,
    // so move it to keep the ball centre unchanged. Any extra correction to
    // stay on screen then glides in over a few frames instead of teleporting.
    move(expandedTopLeft);
    m_windowTarget = safeCenter - QPoint(m_expandedSize.width() / 2,
                                         m_expandedSize.height() / 2);
    m_windowSettling = (m_windowTarget != expandedTopLeft);

    m_radialOpen = true;
    m_hoveredAction = -1;
    m_pressedAction = -1;
    m_radialProgress = 0.0;
    m_spin = 0.0;
    // Start the unfold only after the hop has taken off (see animate()).
    m_radialOpenAt = m_elapsed.elapsed();
    m_radialRevealStart = -1;
    refreshActionRects();
    addRipple();
    spawnSparkles(5);
}

void FloatingBall::closeRadial()
{
    if (!m_radialOpen) {
        return;
    }

    m_radialOpen = false;
    m_radialProgress = 0.0;
    m_radialRevealStart = -1;
    m_hoveredAction = -1;
    m_pressedAction = -1;

    // Shrink without moving the ball, then glide back to the saved centre.
    const QPoint centerBefore = frameGeometry().center();
    setFixedSize(m_windowSize);
    const QPoint keepTopLeft =
        centerBefore - QPoint(m_windowSize.width() / 2,
                              m_windowSize.height() / 2);
    move(keepTopLeft);
    m_windowTarget = m_savedCenter - QPoint(m_windowSize.width() / 2,
                                            m_windowSize.height() / 2);
    m_windowSettling = (m_windowTarget != keepTopLeft);
    refreshActionRects();
    // Give the cat a short breather before the next spontaneous performance.
    m_nextAnimationAt = m_elapsed.elapsed() + 2500
                        + QRandomGenerator::global()->bounded(3500);
}

void FloatingBall::refreshActionRects()
{
    const int count = m_actions.size();
    m_actionRects.resize(count);
    const QPointF center = rect().center();
    const qreal orbit = qMin(rect().width(), rect().height()) * 0.32
                        * qMax(m_radialProgress, 0.001);

    for (int i = 0; i < count; ++i) {
        const qreal angle = -PI / 2.0 + m_spin + i * 2.0 * PI / qMax(count, 1);
        const QPointF pos(center.x() + qCos(angle) * orbit,
                          center.y() + qSin(angle) * orbit);
        m_actionRects[i] = QRectF(pos.x() - 22.0, pos.y() - 22.0, 44.0, 44.0);
    }
}

int FloatingBall::actionAt(const QPointF &pos) const
{
    // While the ring is still unfolding the badges are crowding the ball, so
    // every badge rect overlaps the centre. Ignore hits until they have
    // spread out; otherwise a quick press on the ball would fire a random
    // badge instead of closing the menu / starting a drag.
    if (m_radialProgress < 0.5) {
        return -1;
    }
    for (int i = 0; i < m_actionRects.size(); ++i) {
        if (m_actionRects.at(i).contains(pos)) {
            return i;
        }
    }
    return -1;
}

void FloatingBall::triggerAction(int index)
{
    if (index < 0 || index >= m_actions.size()) {
        return;
    }

    const ActionDef action = m_actions.at(index);
    closeRadial();

    const QString id = action.id;
    if (id == QLatin1String("explorer")) {
        openExplorer();
    } else if (id == QLatin1String("notepad")) {
        openNotepad();
    } else if (id == QLatin1String("calculator")) {
        openCalculator();
    } else if (id == QLatin1String("taskmanager")) {
        openTaskManager();
    } else if (id == QLatin1String("desktop")) {
        showDesktop();
    } else if (id == QLatin1String("lock")) {
        lockScreen();
    } else if (id == QLatin1String("alwaysOnTop")) {
        toggleAlwaysOnTop(!m_alwaysOnTop);
    } else if (id == QLatin1String("autostart")) {
        setAutostartEnabled(!autostartEnabled());
    } else if (id == QLatin1String("opacity")) {
        if (qFuzzyCompare(m_opacity, 0.5)) {
            setOpacityLevel(m_opacityBeforeDim);
        } else {
            m_opacityBeforeDim = m_opacity;
            setOpacityLevel(0.5);
        }
    } else if (id == QLatin1String("reset")) {
        resetPosition();
    } else if (id == QLatin1String("devcmd")) {
        openDeveloperCommandPrompt(action);
    } else if (id == QLatin1String("quit")) {
        quitApp();
    } else if (id == QLatin1String("perform")) {
        playRandomAnimation();
    } else if (id == QLatin1String("exec")) {
        if (action.command.isEmpty()) {
            qWarning() << "Radial action 'exec' has no command";
        } else {
            QProcess::startDetached(action.command, action.arguments);
        }
    } else {
        qWarning() << "Unknown radial action id:" << id;
    }
}

void FloatingBall::paintRadial(QPainter *painter)
{
    if (m_radialProgress < 0.01) {
        return;
    }

    const QPointF center = rect().center();
    const qreal orbit = qMin(rect().width(), rect().height()) * 0.32;
    const double phase = m_elapsed.elapsed() / 1000.0;

    painter->setRenderHint(QPainter::Antialiasing, true);
    painter->setRenderHint(QPainter::SmoothPixmapTransform, true);

    // Orbit line. Previously this was a plain static DashLine ellipse; now the
    // dashes drift along the ring and a warm "comet" circles it, so the arc
    // that strings the badges together is animated as well. Badge rotation
    // (m_spin) and the twinkling stars below are independent of this phase.
    const qreal reveal = qBound(0.0, m_radialProgress, 1.0);
    const double breathe = 0.5 + 0.5 * qSin(phase * 1.7);

    painter->save();
    QPen orbitPen(QColor(ink.red(), ink.green(), ink.blue(),
                         qRound((72 + 30 * breathe) * reveal)),
                  1.3, Qt::SolidLine, Qt::RoundCap);
    orbitPen.setDashPattern(QList<qreal>{4.0, 7.0});
    orbitPen.setDashOffset(-phase * 55.0);   // dashes travel clockwise
    painter->setPen(orbitPen);
    painter->setBrush(Qt::NoBrush);
    painter->drawEllipse(center, orbit, orbit);
    painter->restore();

    // The badge ring covers ~85% of the dashed ellipse, so a comet of light
    // travels just OUTSIDE it: that is where the animation stays visible
    // instead of being hidden behind the icons.
    const qreal glowOrbit = orbit * 1.16;
    const qreal head = -PI / 2.0 + phase * 1.0;
    const QRectF ring(center.x() - glowOrbit, center.y() - glowOrbit,
                      glowOrbit * 2.0, glowOrbit * 2.0);
    painter->save();
    painter->setPen(QPen(QColor(255, 168, 86, qRound(200 * reveal)), 2.4,
                         Qt::SolidLine, Qt::RoundCap));
    // Qt angles are counter-clockwise in 1/16 degree; -head converts our
    // screen-space angle and a positive span draws the trail behind the head.
    painter->drawArc(ring, qRound(-qRadiansToDegrees(head) * 16.0),
                     qRound(38.0 * 16.0));
    painter->setPen(Qt::NoPen);
    for (int k = 3; k >= 0; --k) {
        const qreal a = head - k * 0.055;
        const qreal r = 3.2 - k * 0.6;
        painter->setBrush(QColor(255, 176, 96, qRound((235 - k * 58) * reveal)));
        painter->drawEllipse(QPointF(center.x() + qCos(a) * glowOrbit,
                                     center.y() + qSin(a) * glowOrbit), r, r);
    }
    painter->restore();

    // Tiny twinkling stars around the orbit.
    painter->save();
    painter->setPen(Qt::NoPen);
    for (int i = 0; i < 30; ++i) {
        const qreal angle = i * 2.0 * PI / 30.0 + phase * 0.08;
        const qreal distance = orbit * (0.76 + 0.34 * ((i * 7 % 10) / 9.0));
        const QPointF star(center.x() + qCos(angle) * distance,
                           center.y() + qSin(angle) * distance);
        const int alpha = 55 + qRound(80 * qAbs(qSin(phase * 2.0 + i)));
        painter->setBrush(QColor(ink.red(), ink.green(), ink.blue(), alpha));
        painter->drawEllipse(star, 1.6, 1.6);
    }
    painter->restore();

    refreshActionRects();

    for (int i = 0; i < m_actions.size(); ++i) {
        const ActionDef &action = m_actions.at(i);
        const bool hovered = (i == m_hoveredAction);
        const qreal scale = m_radialProgress * (hovered ? 1.16 : 1.0);
        const qreal badgeRadius = 20.0 * scale;
        if (badgeRadius < 1.0) {
            continue;
        }

        const QPointF pos = m_actionRects.at(i).center();

        if (hovered) {
            painter->setPen(QPen(QColor(255, 255, 255, 190), 2.0));
            painter->setBrush(Qt::NoBrush);
            painter->drawEllipse(pos, badgeRadius + 4.0, badgeRadius + 4.0);
        }

        IconFactory::drawBadge(painter, action.icon,
                               QRectF(pos.x() - badgeRadius, pos.y() - badgeRadius,
                                      badgeRadius * 2.0, badgeRadius * 2.0));

        // Small green dot marks enabled toggle actions ("always on top" / startup).
        const bool toggledOn =
            (action.id == QLatin1String("alwaysOnTop") && m_alwaysOnTop) ||
            (action.id == QLatin1String("autostart") && autostartEnabled());
        if (toggledOn) {
            painter->setPen(Qt::NoPen);
            painter->setBrush(QColor("#4CAF50"));
            painter->drawEllipse(QPointF(pos.x() + badgeRadius * 0.62,
                                         pos.y() - badgeRadius * 0.62),
                                 3.0, 3.0);
        }
    }
}

// ---------- Events ----------

void FloatingBall::animate()
{
    const qint64 now = m_elapsed.elapsed();
    const qreal delta = qBound(0.0, (now - m_lastTick) / 1000.0, BallPhysics::kMaxStepDt);
    m_lastTick = now;

    // Startup pop-in: spring from just below home with a small overshoot.
    // Any interaction cancels it immediately so the ball never fights the user.
    if (m_introStart >= 0) {
        if (m_dragging || m_radialOpen) {
            // Stop the intro where it is instead of snapping back to home.
            m_introStart = -1;
            m_homePos = pos();
        } else {
            const double t = qMin(1.0, (now - m_introStart) / 1000.0 / kIntroDuration);
            // easeOutBack, gives a gentle overshoot before settling.
            constexpr double c1 = 1.70158;
            constexpr double c3 = c1 + 1.0;
            const double u = t - 1.0;
            const double e = 1.0 + c3 * u * u * u + c1 * u * u;
            const QPointF next = QPointF(m_introOrigin)
                                 + (QPointF(m_homePos) - QPointF(m_introOrigin)) * e;
            move(next.toPoint());
            if (t >= 1.0) {
                move(m_homePos);
                m_introStart = -1;
                m_bounceVel = -55.0;
                spawnSparkles(4);
            }
        }
    }

    // Smooth glide for the window repositioning done by expand / collapse.
    if (m_windowSettling && !m_dragging) {
        const QPointF current = QPointF(pos());
        const QPointF next = current + (QPointF(m_windowTarget) - current) * 0.24;
        if ((QPointF(m_windowTarget) - next).manhattanLength() < 0.8) {
            move(m_windowTarget);
            m_windowSettling = false;
        } else {
            move(next.toPoint());
        }
    }

    // Drag follow spring: the window chases the pointer target through an
    // overdamped spring instead of sticking rigidly, which gives the grab a
    // soft, weighty feel. Kept separate from the pointer events so the window
    // keeps settling between them.
    if (m_dragging && m_moved && m_physics.dragSpring) {
        const double springDt = qMin(delta, 1.0 / 30.0);
        if (springDt > 0.0) {
            m_dragFollowVelX = BallPhysics::springStep(m_dragFollowVelX, m_dragFollowPos.x(),
                                                       m_dragTarget.x(), springDt,
                                                       m_physics.throwPower);
            m_dragFollowVelY = BallPhysics::springStep(m_dragFollowVelY, m_dragFollowPos.y(),
                                                       m_dragTarget.y(), springDt,
                                                       m_physics.throwPower);
            m_dragFollowPos += QPointF(m_dragFollowVelX, m_dragFollowVelY) * springDt;
            move(qRound(m_dragFollowPos.x()), qRound(m_dragFollowPos.y()));
        }
    }

    // Airborne flight after a throw: gravity, bounces, body tilt and a squash
    // on every landing. The body box is tracked in doubles and only rounded
    // when handed to move(), so slow rolls never accumulate rounding drift.
    if (m_flying) {
        const double impactVy = m_flight.vy;
        const BallPhysics::StepResult step = BallPhysics::throwFrameRegion(
            m_flight, delta, m_space, m_physics, m_flightLockScreen);
        m_flight = step.state;
        const QPoint offset = bodyOffset();
        move(qRound(m_flight.x) - offset.x(), qRound(m_flight.y) - offset.y());
        if (m_physics.flightTilt) {
            m_tiltDeg = BallPhysics::flightTiltDeg(m_flight.vx, m_flight.vy);
        }
        const bool onFloor = step.contacts.contains(BallPhysics::Edge::Floor);
        if (onFloor && !m_wasOnFloor) {
            // Touchdown: squash depth from the impact speed, plus a small dust
            // kick; hard slams add sparkles as well.
            m_squashStart = now;
            m_squashDepth = BallPhysics::landingSquash(impactVy);
            spawnDust(6);
            if (step.hit && BallPhysics::impactReady(step.hit->speed)) {
                spawnSparkles(4);
            }
        }
        m_wasOnFloor = onFloor;
        if (step.atRest) {
            m_flying = false;
            m_homePos = pos();
            m_strollCarry = 0.0;
            m_strollPauseUntil = now + 350;
            m_nextAnimationAt = now + 3500 + QRandomGenerator::global()->bounded(4500);
            saveState();
        }
    } else if (m_tiltDeg != 0.0) {
        // Settled: ease the body back upright (the flight itself is strict).
        m_tiltDeg = BallPhysics::easeTiltDeg(m_tiltDeg, 0.0, delta);
        if (qAbs(m_tiltDeg) < 0.05) {
            m_tiltDeg = 0.0;
        }
    }

    // Idle stroll: the cat keeps drifting left/right around its home spot.
    // Hard-limited to kWalkRadius (and the screen), so it never wanders far,
    // and it turns around at the edge. Runs independently of the one-shot
    // performances so the horizontal movement is always there.
    if (!m_radialOpen && !m_dragging && !m_flying && m_introStart < 0 && !m_windowSettling
        && now >= m_strollPauseUntil) {
        QScreen *screen = QGuiApplication::screenAt(frameGeometry().center());
        if (!screen) {
            screen = QGuiApplication::primaryScreen();
        }
        const QRect available = screen ? screen->availableGeometry()
                                       : QRect(0, 0, 1920, 1080);
        const int minX = qMax(available.left(),
                              int(m_homePos.x() - kWalkRadius));
        const int maxX = qMin(available.right() - width(),
                              int(m_homePos.x() + kWalkRadius));

        m_strollCarry += m_strollDir * m_strollSpeed * delta;
        const int step = int(m_strollCarry);
        if (step != 0) {
            m_strollCarry -= step;
            const int wanted = pos().x() + step;
            const int clamped = qBound(minX, wanted, maxX);
            if (clamped != wanted) {
                // Hit the roaming / screen edge: turn around, pause a beat and
                // vary the pace so the motion never looks like a metronome.
                m_strollDir = -m_strollDir;
                m_strollCarry = 0.0;
                m_strollSpeed = 18.0 + QRandomGenerator::global()->bounded(14);
                m_strollPauseUntil = now + QRandomGenerator::global()->bounded(450);
            } else {
                QPoint next = pos();
                next.setX(clamped);
                move(next);
            }
        }
        m_walkDir = m_strollDir;   // walking pose faces the way we are going
    }

    // Idle animations: play one at random every few seconds; dragging or
    // opening the radial menu interrupts the current performance, except the
    // short click greeting which is meant to run while the menu opens.
    if (m_animation != BallAnimation::None) {
        const double seconds = (now - m_animationStart) / 1000.0;
        const bool greeting = (m_animation == BallAnimation::Greet);
        if ((m_radialOpen && !greeting) || m_dragging || m_flying
            || seconds >= m_animDuration) {
            // Performances are transient; the idle stroll keeps running.
            m_animation = BallAnimation::None;
            if (m_nextAnimationAt <= now) {
                m_nextAnimationAt =
                    now + 3500 + QRandomGenerator::global()->bounded(4500);
            }
        }
    } else if (!m_radialOpen && !m_dragging && !m_flying && now >= m_nextAnimationAt) {
        playRandomAnimation();
    }

    // Random blinking, sometimes followed by a quick double blink.
    if (now >= m_nextBlinkAt && !m_radialOpen) {
        m_blinkStart = now;
        m_nextBlinkAt = now + 2300 + QRandomGenerator::global()->bounded(3600);
        if (QRandomGenerator::global()->bounded(4) == 0) {
            m_nextBlinkAt = now + 280;
        }
    }

    m_hover += (m_hoverTarget - m_hover) * 0.18;
    m_pressed += (m_pressedTarget - m_pressed) * 0.28;

    // Smoothed gaze direction: towards the hovered badge or the cursor.
    double lookTargetX = 0.0;
    double lookTargetY = 0.0;
    if (m_radialOpen && m_hoveredAction >= 0
        && m_hoveredAction < m_actionRects.size()) {
        const QPointF d = m_actionRects.at(m_hoveredAction).center()
                          - QPointF(rect().center());
        const qreal len = qSqrt(d.x() * d.x() + d.y() * d.y());
        if (len > 1.0) {
            const qreal gain = qMin(1.0, len / 70.0);
            lookTargetX = d.x() / len * gain;
            lookTargetY = d.y() / len * gain;
        }
    } else if (!m_radialOpen && m_hover > 0.05) {
        const QPoint local = mapFromGlobal(QCursor::pos());
        const QPointF d = QPointF(local) - QPointF(rect().center());
        lookTargetX = qBound(-1.0, d.x() / 46.0, 1.0);
        lookTargetY = qBound(-1.0, d.y() / 46.0, 1.0);
    }
    m_lookX += (lookTargetX - m_lookX) * 0.12;
    m_lookY += (lookTargetY - m_lookY) * 0.12;

    // Lift / drag velocity follows the mouse; decays when released.
    const double liftTarget = (m_dragging && m_moved) ? 1.0
                                                      : (m_dragging ? 0.35 : 0.0);
    m_lift += (liftTarget - m_lift) * 0.20;
    m_dragVX += (m_dragVXTarget - m_dragVX) * 0.25;
    m_dragVXTarget *= 0.82;

    // Springy hop bounce; the landing squash is driven by the Q-elastic curve
    // below instead of a free spring so its depth follows the impact speed.
    m_bounceVel += (-170.0 * m_bounceY - 11.0 * m_bounceVel) * delta;
    m_bounceY += m_bounceVel * delta;

    // Curve-driven squash: 220 ms, ease-in compression then an eased rebound
    // with a ~4% overshoot (negative squash = stretch).
    if (m_squashStart >= 0) {
        const double u = double(now - m_squashStart) / BallPhysics::kSquashDurationMs;
        if (u >= 1.0) {
            m_squash = 0.0;
            m_squashStart = -1;
        } else {
            m_squash = 1.0 - BallPhysics::squashScale(u, m_squashDepth);
        }
    }

    // Fades the ground shadow while the ball is airborne.
    m_airborne += ((m_flying ? 1.0 : 0.0) - m_airborne) * 0.25;

    // Update interactive particles.
    for (int i = m_particles.size() - 1; i >= 0; --i) {
        FxParticle &pt = m_particles[i];
        pt.age += delta;
        if (pt.age >= pt.life) {
            m_particles.removeAt(i);
            continue;
        }
        pt.x += pt.vx * delta;
        pt.y += pt.vy * delta;
        if (pt.kind == 3) {
            pt.vx *= (1.0 - 2.2 * delta);
            pt.vy *= (1.0 - 1.6 * delta);
        }
    }

    if (m_radialOpen) {
        // Hold the ring back until the click hop reaches its apex (the spring
        // velocity changes sign, ~0.1 s after release), then ease it open
        // while the ball is falling back down so both read as one motion.
        if (m_radialRevealStart < 0
            && (m_bounceVel >= 0.0 || now - m_radialOpenAt > kRingRevealFallbackMs)) {
            m_radialRevealStart = now;
        }
        if (m_radialRevealStart >= 0) {
            const double k = qBound(0.0, (now - m_radialRevealStart) / 1000.0
                                             / kRingExpandDuration, 1.0);
            const double inv = 1.0 - k;
            m_radialProgress = 1.0 - inv * inv * inv;   // ease-out cubic
        }
    } else {
        m_radialProgress += (0.0 - m_radialProgress) * 0.22;
        if (m_radialProgress < 0.004) {
            m_radialProgress = 0.0;
        }
    }

    if (m_radialOpen) {
        // The area around the orbit is transparent, so Windows sends the mouse
        // to whatever sits underneath and no move/leave events reach the ball.
        // Track the global cursor instead of closing on leave, otherwise the
        // ring disappears as soon as the pointer leaves the ball to pick a badge.
        const QPoint cursor = mapFromGlobal(QCursor::pos());
        m_hoveredAction = actionAt(cursor);

        // Badges orbit by themselves, but freeze while one of them is hovered
        // so the pointer can actually land on the icon it is aiming at.
        if (m_hoveredAction < 0) {
            m_spin += delta * 0.22;
        }

        const QPointF offset = QPointF(cursor) - QPointF(rect().center());
        const qreal distance = qSqrt(offset.x() * offset.x() + offset.y() * offset.y());
        // A generous radius: the window may have been nudged to stay on screen
        // right after opening, which briefly puts the pointer away from center.
        if (distance > qMin(rect().width(), rect().height()) * 0.72) {
            closeRadial();
        }
    }

    for (int i = m_ripples.size() - 1; i >= 0; --i) {
        if (now - m_ripples.at(i) > 620) {
            m_ripples.removeAt(i);
        }
    }

    // Continuous walking limbs: follow the actual horizontal window motion so
    // idle strolling, gliding and horizontal dragging all drive the stride.
    const int currentX = pos().x();
    if (!m_walkTrackInit) {
        m_walkTrackInit = true;
        m_lastTrackX = currentX;
    }
    const int dx = currentX - m_lastTrackX;
    m_lastTrackX = currentX;
    if (dx != 0) {
        m_lastHorizontalMoveAt = now;
        m_walkDir = dx > 0 ? 1.0 : -1.0;
    }
    const bool movingHorizontally =
        !m_radialOpen && !m_flying && (now - m_lastHorizontalMoveAt) < 160;
    const double walkTarget = movingHorizontally ? 1.0 : 0.0;
    m_walkBlend += (walkTarget - m_walkBlend)
                   * qBound(0.0, delta * 14.0, 1.0);
    if (movingHorizontally && delta > 0.0) {
        const double speed = qAbs(dx) / delta;
        m_walkSpeed += (speed - m_walkSpeed) * 0.25;
        m_walkPhase += delta * (8.0 + qMin(8.0, m_walkSpeed * 0.12));
    } else {
        m_walkSpeed += (0.0 - m_walkSpeed) * 0.15;
    }

    update();
}

void FloatingBall::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event);

    BallRenderState state;
    state.hover = m_hover;
    state.pressed = m_pressed;
    const qint64 now = m_elapsed.elapsed();
    state.animation = m_animation;
    if (m_animation != BallAnimation::None) {
        state.animationTime = (now - m_animationStart) / 1000.0;
    }
    for (qint64 start : m_ripples) {
        state.ripples.append((now - start) / 1000.0);
    }

    state.idleTime = now / 1000.0;
    state.outfit = m_outfit;
    state.walkDir = m_walkDir;
    state.walkBlend = m_walkBlend;
    state.walkPhase = m_walkPhase;
    state.lookX = m_lookX;
    state.lookY = m_lookY;
    state.lift = m_lift;
    state.dragVX = m_dragVX;
    state.bounceY = m_bounceY;
    state.squash = m_squash;
    state.tiltDeg = m_tiltDeg;
    state.airborne = m_airborne;
    state.particles = m_particles;

    const qint64 blinkDt = now - m_blinkStart;
    if (blinkDt >= 0 && blinkDt <= 190) {
        const double k = blinkDt / 190.0;
        // Quick close then slightly slower open: reads as a natural blink.
        state.blink = k < 0.42 ? k / 0.42 : (1.0 - k) / 0.58;
        state.blink = qBound(0.0, state.blink, 1.0);
    }

    QPainter painter(this);
    if (m_radialOpen || m_radialProgress > 0.01) {
        paintRadial(&painter);
    }

    const QPointF center = rect().center();
    const QRectF ballRect(center.x() - m_normalSize.width() / 2.0,
                          center.y() - m_normalSize.height() / 2.0,
                          m_normalSize.width(), m_normalSize.height());
    IconFactory::renderBall(&painter, ballRect, state);
}

void FloatingBall::mousePressEvent(QMouseEvent *event)
{
    m_lastMousePos = event->pos();

    bool closedRadial = false;
    if (m_radialOpen) {
        const int index = actionAt(event->pos());
        if (index >= 0) {
            m_pressedAction = index;
            event->accept();
            return;
        }
        // Pressing the ball itself (not a badge) closes the ring and lets
        // the same press start a drag, so the ball can be moved right away.
        closeRadial();
        closedRadial = true;
    }

    if (event->button() == Qt::LeftButton) {
        if (m_flying) {
            // Catching the ball in mid-air: stop the flight at its current
            // spot and continue as an ordinary drag from where it was grabbed.
            m_flying = false;
            m_wasOnFloor = false;
        }
        m_closeOnlyPress = closedRadial;
        m_animation = BallAnimation::None;
        m_strollCarry = 0.0;
        m_dragging = true;
        m_moved = false;
        const QPointF pressGlobalF = event->globalPosition();
        m_pressGlobal = pressGlobalF.toPoint();
        m_lastGlobalMouse = m_pressGlobal;
        m_dragOffset = m_pressGlobal - frameGeometry().topLeft();
        m_dragVXTarget = 0.0;
        m_pressedTarget = 1.0;
        // Drag trail for release-velocity estimation, and spring-follow state.
        m_dragTrail.clear();
        m_dragTrail.append(BallPhysics::DragSample{
            double(m_elapsed.elapsed()), pressGlobalF.x(), pressGlobalF.y()});
        m_dragTarget = QPointF(pos());
        m_dragFollowPos = QPointF(pos());
        m_dragFollowVelX = 0.0;
        m_dragFollowVelY = 0.0;
        event->accept();
    }
}

void FloatingBall::mouseMoveEvent(QMouseEvent *event)
{
    m_lastMousePos = event->pos();

    if (m_radialOpen) {
        const int index = actionAt(m_lastMousePos);
        if (index != m_hoveredAction) {
            m_hoveredAction = index;
        }
        return;
    }

    if (!m_dragging) {
        return;
    }

    const QPointF globalF = event->globalPosition();
    const QPoint global = globalF.toPoint();
    const QPoint mouseDelta = global - m_lastGlobalMouse;
    m_lastGlobalMouse = global;
    const double targetVX = qBound(-1.0, mouseDelta.x() / 16.0, 1.0);
    m_dragVXTarget += (targetVX - m_dragVXTarget) * 0.55;
    if ((global - m_pressGlobal).manhattanLength() > 6) {
        if (!m_moved) {
            m_dragFollowPos = QPointF(pos());
            m_dragFollowVelX = 0.0;
            m_dragFollowVelY = 0.0;
        }
        m_moved = true;
        // A real drag takes over: cancel any pending expand/collapse glide.
        m_windowSettling = false;
    }

    // Record the pointer trail (screen coordinates) for the release estimate.
    const double nowMs = double(m_elapsed.elapsed());
    m_dragTrail.append(BallPhysics::DragSample{nowMs, globalF.x(), globalF.y()});
    m_dragTrail = BallPhysics::trimTrail(m_dragTrail, nowMs);
    // Spring-follow target = pointer minus the grab offset (window top-left).
    m_dragTarget = globalF - QPointF(m_dragOffset);

    // Follow the cursor freely: no clamping to the screen edge or to the
    // previous anchor. Since the pointer stays grabbed the ball can never be
    // dragged completely out of the desktop. With the spring enabled the
    // window chases m_dragTarget from animate(); before the drag threshold it
    // still sticks rigidly so a plain press feels immediate.
    if (!m_physics.dragSpring || !m_moved) {
        move(global - m_dragOffset);
        m_dragFollowPos = QPointF(pos());
    }
}

void FloatingBall::mouseReleaseEvent(QMouseEvent *event)
{
    if (m_radialOpen) {
        if (event->button() != Qt::LeftButton) {
            return;
        }
        const int released = actionAt(event->pos());
        if (released >= 0 && released == m_pressedAction) {
            triggerAction(released);
        } else {
            closeRadial();
        }
        m_pressedAction = -1;
        event->accept();
        return;
    }

    if (event->button() != Qt::LeftButton) {
        return;
    }

    m_dragging = false;
    m_pressedTarget = 0.0;
    m_dragVXTarget = 0.0;

    if (!m_moved) {
        if (!m_closeOnlyPress) {
            // A little pat on the head: bouncy hop, squash, hearts and sparkles.
            m_bounceVel = -78.0;
            m_squashStart = m_elapsed.elapsed();
            m_squashDepth = BallPhysics::kSquashHeavyDepth;
            spawnPetBurst();
            openRadial();
            // Happy click reaction: blink, wave a paw and flap the wings while
            // the radial menu is opening. openRadial() clears any old animation
            // first, so start it afterwards.
            startAnimation(BallAnimation::Greet);
        }
        m_dragTrail.clear();
    } else {
        // A quick flick throws the ball: estimate the release velocity from
        // the pointer trail and hand over to the flight physics. A slow drag
        // or a pause before releasing is a gentle drop instead.
        const qint64 releaseNow = m_elapsed.elapsed();
        const auto velocity = BallPhysics::estimateReleaseVelocity(
            m_dragTrail, double(releaseNow), m_physics);
        if (velocity) {
            startFlight(*velocity);
            m_closeOnlyPress = false;
            event->accept();
            // The drop spot is saved once the ball comes to rest in animate().
            return;
        }
        // Landing: squash (driven by the curve) and kick up some dust.
        m_squashStart = releaseNow;
        m_squashDepth = BallPhysics::landingSquash(0.0);
        spawnDust(6);
        m_dragTrail.clear();
        // The drop spot becomes the new home anchor for the idle stroll.
        // No edge snapping: the ball stays exactly where it was released.
        m_homePos = pos();
        m_strollCarry = 0.0;
        m_strollPauseUntil = releaseNow + 350;
    }
    m_closeOnlyPress = false;
    saveState();
}

void FloatingBall::contextMenuEvent(QContextMenuEvent *event)
{
    openRadial();
    event->accept();
}

void FloatingBall::wheelEvent(QWheelEvent *event)
{
    const double step = event->angleDelta().y() > 0 ? 0.05 : -0.05;
    const bool wasDimmed = qFuzzyCompare(m_opacity, 0.5);
    setOpacityLevel(m_opacity + step);
    if (wasDimmed) {
        m_opacityBeforeDim = m_opacity;
    }
    spawnSparkles(1);
    event->accept();
}

void FloatingBall::enterEvent(QEnterEvent *event)
{
    Q_UNUSED(event);
    m_hoverTarget = 1.0;
    // Friendly little hop and some sparkles when the pointer comes near.
    if (!m_radialOpen && !m_dragging && !m_flying) {
        m_bounceVel = -55.0;
        spawnSparkles(3);
    }
}

void FloatingBall::leaveEvent(QEvent *event)
{
    Q_UNUSED(event);
    m_hoverTarget = 0.0;
    m_pressedTarget = 0.0;
    // The radial menu stays open on purpose: leaving the ball area must not
    // cancel it, otherwise the badges can never be reached.
}
