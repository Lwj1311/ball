#pragma once

#include <QMap>
#include <QString>
#include <QStringList>
#include <QtGlobal>
#include <QVector>

// One radial-menu entry. The JSON file next to the executable is the source of
// truth; `id` selects a built-in action, or "exec" runs `command` with `args`.
struct ActionDef
{
    QString id;
    QString label;
    QString icon;
    QString command;
    QStringList arguments;
    // Only used by the "devcmd" action: "cmd" (default) opens a VS developer
    // command prompt, "powershell" opens a VS developer PowerShell instead.
    QString shell;
    // Extra environment variables injected into the launched shell.
    QMap<QString, QString> env;
    bool enabled = true;
};

// Loads actions.json from the application directory. Missing files are
// created with the built-in defaults; malformed files fall back to defaults.
class ActionCatalog
{
public:
    static ActionCatalog &instance();

    // Enabled actions in the order defined by the JSON file.
    const QVector<ActionDef> &actions() const { return m_actions; }

    QString configPath() const { return m_path; }

    // Re-read the file and return true when something changed.
    bool reloadIfChanged();

    // Force a re-read. On error the built-in defaults are used.
    bool reload();

    // Overwrite actions.json with the built-in default list.
    bool saveDefaults();

private:
    ActionCatalog();

    QVector<ActionDef> m_actions;
    QString m_path;
    qint64 m_lastModified = 0;
};
