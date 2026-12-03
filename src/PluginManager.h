#pragma once

#include <QObject>
#include <QStringList>
#include <QVariantList>
#include <QVector>

class PluginInterface;
class IrcConnection;
class QPluginLoader;

class PluginManager : public QObject
{
    Q_OBJECT
public:
    explicit PluginManager(QObject *parent = nullptr);
    ~PluginManager();

    static PluginManager *instance();

    // Directories searched for plugins, in order. `preferred` is the
    // plugin/directory setting (tilde-expanded); empty skips that entry.
    // Missing directories are omitted.
    static QStringList candidateDirectories(const QString &preferred = QString());

    void loadPlugins(const QString &directory);
    void loadPlugins(const QStringList &directories);

    int loadedCount() const { return plugins.size(); }

    // [{file, path, name, version, description}] for the Preferences page.
    // name/version/description come from the plugin's metadata JSON when it
    // has one (Q_PLUGIN_METADATA FILE), otherwise name is the file name.
    Q_INVOKABLE QVariantList pluginList() const;
    // Each returns an empty string on success, or the reason it failed.
    Q_INVOKABLE QString loadPlugin(const QString &path);
    Q_INVOKABLE QString unloadPlugin(const QString &path);
    Q_INVOKABLE QString reloadPlugin(const QString &path);

    // User-typed "/command". `command` is matched case-insensitively.
    // Returns true when a plugin consumed it.
    bool handleUserCommand(const QString &command, const QStringList &args,
                           IrcConnection *conn);

signals:
    void pluginsChanged();

public slots:
    // Raw server line. Dispatches "!command" from PRIVMSG/NOTICE text.
    void onMessage(IrcConnection *conn, const QString &msg);

private:
    QVector<PluginInterface*> plugins;
    QVector<QPluginLoader*> loaders;
    QStringList paths; // canonical path per plugin, parallel to plugins
    QString loadOne(const QString &filePath);
    static PluginManager *s_instance;
};
