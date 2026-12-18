#include "actioncatalog.h"

#include <nlohmann/json.hpp>

#include <QCoreApplication>
#include <QDebug>
#include <QFile>
#include <QFileInfo>

#include <exception>
#include <string>

using json = nlohmann::json;

namespace {

QString toQString(const std::string &value)
{
    return QString::fromUtf8(value.data(), static_cast<int>(value.size()));
}

std::string toStdString(const QString &value)
{
    const QByteArray bytes = value.toUtf8();
    return std::string(bytes.constData(), static_cast<size_t>(bytes.size()));
}

bool readString(const json &object, const char *key, QString &target)
{
    const auto it = object.find(key);
    if (it == object.end() || !it->is_string()) {
        return false;
    }
    target = toQString(it->get<std::string>());
    return true;
}

// Only plain environment variable names are accepted; anything else could
// break out of the generated .bat `set "KEY=VALUE"` line.
bool isValidEnvName(const QString &name)
{
    if (name.isEmpty()) {
        return false;
    }
    for (int i = 0; i < name.size(); ++i) {
        const QChar c = name.at(i);
        const bool alpha = (c >= u'a' && c <= u'z') || (c >= u'A' && c <= u'Z')
                           || c == u'_';
        const bool digit = (c >= u'0' && c <= u'9');
        if (!alpha && !(digit && i > 0)) {
            return false;
        }
    }
    return true;
}

bool isKnownId(const QString &id)
{
    static const QStringList ids = {
        QStringLiteral("explorer"), QStringLiteral("notepad"),
        QStringLiteral("calculator"), QStringLiteral("taskmanager"),
        QStringLiteral("desktop"), QStringLiteral("lock"),
        QStringLiteral("alwaysOnTop"), QStringLiteral("autostart"),
        QStringLiteral("opacity"), QStringLiteral("reset"), QStringLiteral("devcmd"),
        QStringLiteral("quit"), QStringLiteral("perform"),
        QStringLiteral("exec")
    };
    return ids.contains(id);
}

// Proxy used by the developer PowerShell entry; fully configurable in
// actions.json, this is just a convenient default.
const char *const kDefaultProxy = "http://127.0.0.1:51081";

QVector<ActionDef> builtinActions()
{
    QVector<ActionDef> actions;
    const struct Builtin {
        const char *id;
        const char *label;
        const char *icon;
        const char *shell;   // null -> leave ActionDef::shell empty (= cmd)
        bool proxy;          // seed HTTP_PROXY / HTTPS_PROXY in env
    } entries[] = {
        {"explorer",    "文件管理器", "icons/explorer.svg",       nullptr, false},
        {"notepad",     "记事本",     "icons/notepad.svg",        nullptr, false},
        {"calculator",  "计算器",     "icons/calculator.svg",     nullptr, false},
        {"taskmanager", "任务管理器", "icons/taskmanager.svg",    nullptr, false},
        {"desktop",     "显示桌面",   "icons/desktop.svg",        nullptr, false},
        {"lock",        "锁屏",       "icons/lock.svg",           nullptr, false},
        {"alwaysOnTop", "置顶开关",   "icons/pintop.svg",         nullptr, false},
        {"autostart",   "开机自启动", "icons/autostart.svg",      nullptr, false},
        {"opacity",     "切换透明度", "icons/opacity.svg",        nullptr, false},
        {"reset",       "复位位置",   "icons/reset.svg",          nullptr, false},
        {"devcmd",      "VS 开发者命令行",     "icons/terminal.svg",   "cmd",        false},
        {"devcmd",      "VS 开发者 PowerShell", "icons/powershell.svg", "powershell", true},
        {"quit",        "退出",       "icons/power.svg",          nullptr, false}
    };
    for (const auto &entry : entries) {
        ActionDef action;
        action.id = QString::fromLatin1(entry.id);
        action.label = QString::fromUtf8(entry.label);
        action.icon = QString::fromLatin1(entry.icon);
        if (entry.shell) {
            action.shell = QString::fromLatin1(entry.shell);
        }
        if (entry.proxy) {
            action.env.insert(QStringLiteral("HTTP_PROXY"),
                              QString::fromLatin1(kDefaultProxy));
            action.env.insert(QStringLiteral("HTTPS_PROXY"),
                              QString::fromLatin1(kDefaultProxy));
        }
        actions.append(action);
    }
    return actions;
}

} // namespace

ActionCatalog::ActionCatalog()
    : m_path(QCoreApplication::applicationDirPath() + QStringLiteral("/actions.json"))
{
    if (!QFile::exists(m_path) && !saveDefaults()) {
        qWarning() << "ActionCatalog: cannot create" << m_path;
    }
    reload();
}

ActionCatalog &ActionCatalog::instance()
{
    static ActionCatalog catalog;
    return catalog;
}

bool ActionCatalog::reload()
{
    QFile file(m_path);
    if (!file.open(QIODevice::ReadOnly)) {
        qWarning() << "ActionCatalog: cannot read" << m_path << "- using defaults";
        m_actions = builtinActions();
        m_lastModified = 0;
        return false;
    }
    const QByteArray bytes = file.readAll();
    file.close();

    QVector<ActionDef> parsed;
    bool structureOk = false;
    try {
        const json root = json::parse(bytes.constData(),
                                      bytes.constData() + bytes.size());
        if (root.is_object()) {
            const auto actionsIt = root.find("actions");
            if (actionsIt != root.end() && actionsIt->is_array()) {
                structureOk = true;
                for (const json &item : *actionsIt) {
                    if (!item.is_object()) {
                        continue;
                    }
                    ActionDef action;
                    if (!readString(item, "id", action.id) || action.id.isEmpty()) {
                        continue;
                    }
                    if (!isKnownId(action.id)) {
                        qWarning() << "ActionCatalog: unknown id" << action.id << "- skipped";
                        continue;
                    }
                    readString(item, "label", action.label);
                    readString(item, "icon", action.icon);
                    readString(item, "command", action.command);
                    readString(item, "shell", action.shell);

                    const auto envIt = item.find("env");
                    if (envIt != item.end() && envIt->is_object()) {
                        for (auto it = envIt->begin(); it != envIt->end(); ++it) {
                            if (!it.value().is_string()) {
                                continue;
                            }
                            const QString name = toQString(it.key());
                            if (!isValidEnvName(name)) {
                                qWarning() << "ActionCatalog: invalid env name" << name
                                           << "- skipped";
                                continue;
                            }
                            action.env.insert(name, toQString(it.value().get<std::string>()));
                        }
                    }

                    const auto enabledIt = item.find("enabled");
                    if (enabledIt != item.end() && enabledIt->is_boolean()) {
                        action.enabled = enabledIt->get<bool>();
                    }
                    const auto argsIt = item.find("args");
                    if (argsIt != item.end() && argsIt->is_array()) {
                        for (const json &arg : *argsIt) {
                            if (arg.is_string()) {
                                action.arguments.append(toQString(arg.get<std::string>()));
                            }
                        }
                    }
                    if (!action.enabled) {
                        continue;
                    }
                    if (action.label.isEmpty()) {
                        action.label = action.id;
                    }
                    parsed.append(action);
                }
            }
        }
    } catch (const std::exception &error) {
        qWarning() << "ActionCatalog: JSON parse error:" << error.what();
        structureOk = false;
    }

    if (!structureOk || parsed.isEmpty()) {
        qWarning() << "ActionCatalog: invalid or empty" << m_path << "- using defaults";
        m_actions = builtinActions();
    } else {
        m_actions = parsed;
    }
    m_lastModified = QFileInfo(m_path).lastModified().toMSecsSinceEpoch();
    return structureOk && !parsed.isEmpty();
}

bool ActionCatalog::reloadIfChanged()
{
    const qint64 stamp = QFileInfo(m_path).lastModified().toMSecsSinceEpoch();
    if (stamp == m_lastModified) {
        return false;
    }
    return reload();
}

bool ActionCatalog::saveDefaults()
{
    json root;
    root["version"] = 1;
    json items = json::array();
    for (const ActionDef &action : builtinActions()) {
        json item;
        item["id"] = toStdString(action.id);
        item["label"] = toStdString(action.label);
        item["icon"] = toStdString(action.icon);
        if (!action.shell.isEmpty()) {
            item["shell"] = toStdString(action.shell);
        }
        if (!action.env.isEmpty()) {
            json env = json::object();
            for (auto it = action.env.constBegin(); it != action.env.constEnd(); ++it) {
                env[toStdString(it.key())] = toStdString(it.value());
            }
            item["env"] = env;
        }
        item["enabled"] = action.enabled;
        items.push_back(item);
    }
    root["actions"] = items;

    QFile file(m_path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        return false;
    }
    const QByteArray data = QByteArray::fromStdString(root.dump(2));
    if (file.write(data) != data.size()) {
        return false;
    }
    file.close();
    m_lastModified = QFileInfo(m_path).lastModified().toMSecsSinceEpoch();
    return true;
}
