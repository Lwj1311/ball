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

QVector<ActionDef> builtinActions()
{
    QVector<ActionDef> actions;
    const struct Builtin { const char *id; const char *label; const char *icon; } entries[] = {
        {"explorer",    "文件管理器", "icons/explorer.svg"},
        {"notepad",     "记事本",     "icons/notepad.svg"},
        {"calculator",  "计算器",     "icons/calculator.svg"},
        {"taskmanager", "任务管理器", "icons/taskmanager.svg"},
        {"desktop",     "显示桌面",   "icons/desktop.svg"},
        {"lock",        "锁屏",       "icons/lock.svg"},
        {"alwaysOnTop", "置顶开关",   "icons/pintop.svg"},
        {"autostart",   "开机自启动", "icons/autostart.svg"},
        {"opacity",     "切换透明度", "icons/opacity.svg"},
        {"reset",       "复位位置",   "icons/reset.svg"},
        {"devcmd",      "VS 开发者命令行", "icons/terminal.svg"},
        {"quit",        "退出",       "icons/power.svg"}
    };
    for (const auto &entry : entries) {
        ActionDef action;
        action.id = QString::fromLatin1(entry.id);
        action.label = QString::fromUtf8(entry.label);
        action.icon = QString::fromLatin1(entry.icon);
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
