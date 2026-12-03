#pragma once

#include <QObject>
#include <QSettings>

class Settings : public QObject
{
    Q_OBJECT
public:
    explicit Settings(QObject *parent = nullptr);

    // Generic accessor (used from QML)
    Q_INVOKABLE QVariant value(const QString &key, const QVariant &defaultValue = QVariant()) const;
    Q_INVOKABLE bool contains(const QString &key) const;
    Q_INVOKABLE void setValue(const QString &key, const QVariant &value);
    Q_INVOKABLE void remove(const QString &key);
    Q_INVOKABLE void sync();
    Q_INVOKABLE QString configPath() const;
    // The "encoding" field of a saved network (matched by name, then by
    // server host); empty when not set. Reads no secrets.
    QString networkEncoding(const QString &network, const QString &host = QString()) const;
    // All child keys inside a settings group (e.g. "aliases")
    QStringList allKeysIn(const QString &group) const;

    // HexChat script migration
    Q_INVOKABLE bool hexchatScriptsExist() const;
    Q_INVOKABLE QStringList hexchatScriptFiles() const;
    Q_INVOKABLE int importHexChatScripts() const;

    // HexChat config migration
    Q_INVOKABLE bool hexchatConfigExists() const;
    Q_INVOKABLE QVariantMap importHexChatIdentity() const;
    Q_INVOKABLE QVariantList importHexChatNetworks() const;
    // Parse a HexChat servlist.conf at an explicit path (unit-testable core
    // of importHexChatNetworks)
    static QVariantList parseHexChatServlist(const QString &path);

    // Type-safe C++ accessors — preferred over value() in C++ code.
    int    getInt   (const QString &key, int           defaultValue = 0)     const;
    bool   getBool  (const QString &key, bool          defaultValue = false)  const;
    QString getString(const QString &key, const QString &defaultValue = {})  const;
    double getDouble(const QString &key, double         defaultValue = 0.0)  const;

    void setInt   (const QString &key, int            v);
    void setBool  (const QString &key, bool           v);
    void setString(const QString &key, const QString &v);
    void setDouble(const QString &key, double         v);

private:
    QSettings settings;

    // Move sasl/nickserv/server/znc passwords out of networks/list JSON.
    // Returns JSON with those secrets filled back in for the caller.
    QString hydrateNetworks(const QString &json);
    void storeNetworks(const QString &json);
    QString hydrateProxyPass(const QString &stored);
    void storeProxyPass(const QString &pass);
};
