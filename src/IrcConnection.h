#pragma once

#include "IrcIdentity.h"
#include <QDateTime>
#include <QObject>
#include <functional>
#include <QQueue>
#include <QHash>
#include <QSet>
#include <memory>

class ScramSha256;
#include <QStringList>
#include <QMap>
#include <QTimer>
#include <QtNetwork/QSslSocket>
#include <QtNetwork/QSslCertificate>
#include <QtNetwork/QSslKey>
#include <QtNetwork/QNetworkProxy>
#include <QtNetwork/QHostAddress>

class IrcConnection : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString nickname READ nickname WRITE setNickname NOTIFY nicknameChanged)
    Q_PROPERTY(QString serverHost READ serverHost NOTIFY serverHostChanged)
    Q_PROPERTY(bool isConnected READ isConnected NOTIFY connectionStateChanged)

public:
    explicit IrcConnection(QObject *parent = nullptr);
    ~IrcConnection();

    // Connection
    void connectToServer(const QString &host, quint16 port = 6697, bool useSsl = true);
    void disconnectFromServer(const QString &quitMsg = "NUchat");
    Q_INVOKABLE void sendRaw(const QString &line);

    // Decides whether an incoming CTCP request (VERSION, PING, TIME) gets an
    // automatic reply. Called with the sender's full prefix and the upper-case
    // command. With no policy set, every request is answered. The manager sets
    // one so ignored senders and the "Reply to CTCP requests" preference can
    // suppress replies before anything is sent.
    using CtcpReplyPolicy = std::function<bool(const QString &prefix, const QString &command)>;
    void setCtcpReplyPolicy(CtcpReplyPolicy policy) { m_ctcpReplyPolicy = std::move(policy); }

    // Strip the default PREFIX symbols (~&@%+) from a nick. Connected
    // sessions should use IrcSupport::splitNick() so ISUPPORT PREFIX applies.
    static QPair<QString, QString> stripNickPrefix(const QString &nick);

    // Identity
    QString nickname() const { return m_nickname; }
    void setNickname(const QString &nick);
    void setUser(const QString &user, const QString &realname);
    void setPassword(const QString &pass);

    // Per-network authentication
    void setSaslAuth(const QString &method, const QString &user, const QString &pass);
    void setNickServCmd(const QString &cmd);   // e.g. "/msg NickServ IDENTIFY %p" (%p=password)
    void setNickServPass(const QString &pass);

    // Proxy configuration
    void setProxy(QNetworkProxy::ProxyType type,
                  const QString &host = QString(), quint16 port = 0,
                  const QString &user = QString(), const QString &password = QString());

    // SSL options
    void setAllowSelfSignedCerts(bool allow);
    // PEM paths for the TLS client certificate (SASL EXTERNAL / CertFP).
    // Empty paths mean "present no certificate". Encrypted keys are refused.
    void setClientCertificateFiles(const QString &certPath, const QString &keyPath);

    QString serverHost() const { return m_host; }
    // For the ident server: this connection's TCP ports and ident name.
    quint16 socketLocalPort() const;
    quint16 socketPeerPort() const;
    QHostAddress socketPeerAddress() const;
    QString identUser() const { return m_username; }
    bool isConnected() const { return m_registered; }
    const IrcSupport &support() const { return m_support; }

    // Text encoding (see IrcCodec): "UTF-8" by default. Incoming valid
    // UTF-8 is always read as UTF-8; other bytes use this charset (or
    // windows-1252 on a UTF-8 network). Outgoing lines use this charset.
    void setEncoding(const QString &charset);
    QString encoding() const { return m_encoding; }

    // IRCv3 capabilities the server acknowledged (lower case), e.g.
    // "echo-message". Cleared on each new connection.
    bool capEnabled(const QString &cap) const { return m_enabledCaps.contains(cap.toLower()); }
    QStringList enabledCaps() const;
    // Services account of a nick from extended-join / account-notify.
    // Empty when unknown or not logged in.
    QString accountFor(const QString &nick) const { return m_accounts.value(m_support.fold(nick)); }
    // Away state from away-notify.
    bool isAway(const QString &nick) const { return m_away.contains(m_support.fold(nick)); }
    QString awayMessage(const QString &nick) const { return m_away.value(m_support.fold(nick)); }

    // WHOX token NUchat puts on its own WHO requests ("WHO #c %tcnuhfa,152").
    static constexpr const char *kWhoxToken = "152";
    // Server-time of the line currently being dispatched. Invalid when the
    // line had no time tag. Cleared after the line's slots have returned.
    QDateTime serverTime() const { return m_serverTime; }

    // Local address of the connected socket (used for DCC SEND offers)
    QHostAddress localAddress() const { return m_socket->localAddress(); }

    // Send a PING immediately, bypassing the flood queue (lag measurement)
    void sendPing(const QString &token);

    // IRC commands
    Q_INVOKABLE void joinChannel(const QString &channel, const QString &key = QString());
    Q_INVOKABLE void partChannel(const QString &channel, const QString &reason = QString());
    Q_INVOKABLE void sendMessage(const QString &target, const QString &message);
    Q_INVOKABLE void sendNotice(const QString &target, const QString &notice);
    Q_INVOKABLE void changeNick(const QString &newNick);
    Q_INVOKABLE void setAway(const QString &reason = QString());
    Q_INVOKABLE void setBack();
    Q_INVOKABLE void sendCtcp(const QString &target, const QString &command, const QString &args = QString());
    Q_INVOKABLE void who(const QString &mask);
    Q_INVOKABLE void whois(const QString &nick);

    // Called from a rawLineReceived slot while processLine() is on the
    // stack. NUchat then skips its own handling of that line (script
    // EAT_HEXCHAT / EAT_ALL). Direct connections only — a queued slot
    // runs after processLine() has already continued.
    void eatCurrentLine() { m_eatCurrentLine = true; }

signals:
    void socketConnected();              // TCP/SSL connected (before registration)
    void registered();                   // RPL_WELCOME received — fully logged in
    void disconnectedFromServer();
    void rawLineReceived(const QString &line);
    void nicknameChanged(const QString &nick);
    void serverHostChanged(const QString &host);
    void connectionStateChanged(bool connected);

    // Parsed IRC events
    void privmsgReceived(const QString &prefix, const QString &target, const QString &message);
    void noticeReceived(const QString &prefix, const QString &target, const QString &message);
    void joinReceived(const QString &prefix, const QString &channel);
    void partReceived(const QString &prefix, const QString &channel, const QString &reason);
    void quitReceived(const QString &prefix, const QString &reason);
    void kickReceived(const QString &prefix, const QString &channel, const QString &kicked, const QString &reason);
    void nickChanged(const QString &oldNick, const QString &newNick);
    void topicReceived(const QString &channel, const QString &topic);
    void topicWhoTimeReceived(const QString &channel, const QString &who, const QString &when);
    void modeReceived(const QString &prefix, const QString &target, const QString &modeStr, const QStringList &params);
    void numericReceived(int code, const QStringList &params, const QString &trailing);
    void ctcpReceived(const QString &prefix, const QString &target, const QString &command, const QString &args);
    void inviteReceived(const QString &prefix, const QString &target, const QString &channel);
    void namesReceived(const QString &channel, const QStringList &names);
    // account-notify / extended-join: account is empty when logged out.
    void accountChanged(const QString &nick, const QString &account);
    // away-notify: an empty message means back.
    void awayChanged(const QString &nick, bool away, const QString &message);
    void errorOccurred(const QString &error);

    // IRCv3 message-tags: emitted when a tagged message with a server-time
    // is received.  tags is the parsed @tag map from the line.
    void taggedMessageReceived(const QMap<QString, QString> &tags);

private slots:
    void onReadyRead();
    void onSocketConnected();
    void onDisconnectedSlot();
    void onSocketError(QAbstractSocket::SocketError err);
    void notifyDisconnected();
    void onSslErrors(const QList<QSslError> &errors);
    void drainSendQueue();

private:
    QSslSocket *m_socket;
    QString m_host;
    quint16 m_port;
    bool m_useSsl;
    bool m_allowSelfSignedCerts = false;
    QString m_clientCertPath;
    QString m_clientKeyPath;
    QString m_nickname;
    QString m_username;
    QString m_realname;
    QString m_password;
    bool m_registered;
    int m_nickRetries = 0;      // incremented on each 433; reset on registration
    QByteArray m_readBuffer;

    // SASL authentication state
    QString m_encoding = QStringLiteral("UTF-8");
    QString m_saslMethod;   // "None", "PLAIN", "EXTERNAL", "SCRAM-SHA-256"
    QString m_saslUser;
    QString m_saslPass;
    bool m_saslInProgress = false;
    // SCRAM-SHA-256 exchange: 0 wait for "+", 1 wait for server-first,
    // 2 wait for server-final, 3 done.
    std::unique_ptr<ScramSha256> m_scram;
    int m_scramStep = 0;
    QByteArray m_saslInbound;  // AUTHENTICATE chunks of 400 until the last
    void handleScramAuthenticate(const QString &data);
    void abortSasl(const QString &why);

    // NickServ auto-identify
    QString m_nickServCmd;  // e.g. "/msg NickServ IDENTIFY %p"
    QString m_nickServPass;

    // Channels we've joined — tracks names lists
    QMap<QString, QStringList> m_channelNames;
    QSet<QString> m_namesStarted;   // channels with an in-progress 353 sequence

    // ── Flood protection ──
    // Burst-then-throttle: allow up to kBurst messages instantly, then
    // drain the queue at kDrainIntervalMs.
    static constexpr int kBurst = 5;
    static constexpr int kDrainIntervalMs = 1000;  // 1 message per second
    QQueue<QString> m_sendQueue;
    QTimer m_sendTimer;
    int m_burstRemaining = kBurst;

    // ── TCP/TLS connect timeout ──
    static constexpr int kConnectTimeoutMs = 30000;
    QTimer m_connectTimeoutTimer;
    bool m_socketReady = false;
    bool m_connectPending = false;
    bool m_disconnectNotified = false;

    // ISUPPORT and the server-time of the line in flight.
    IrcSupport m_support;
    QDateTime m_serverTime;

    // ── Registration / CAP negotiation timeout ──
    // If the CAP/SASL dance stalls (server ACKs sasl but never completes),
    // bail out with CAP END so registration can finish instead of hanging.
    static constexpr int kRegistrationTimeoutMs = 30000;
    QTimer m_regTimeoutTimer;

    // ── Multi-line CAP LS accumulation ──
    QString m_pendingCapLs;  // caps seen so far when server sends CAP * LS *
    QSet<QString> m_enabledCaps;  // ACKed capabilities, lower case

    // ── IRCv3 per-user state (folded nick -> value) ──
    QHash<QString, QString> m_accounts;  // extended-join / account-notify
    QHash<QString, QString> m_away;      // away-notify: nick -> away message
    void setAccount(const QString &nick, const QString &account);
    void setAwayFromWho(const QString &nick, bool away);
    void clearUserState();

    CtcpReplyPolicy m_ctcpReplyPolicy;

    // Set by eatCurrentLine() during rawLineReceived; consumed by processLine().
    bool m_eatCurrentLine = false;

    // ── IRCv3 message-tags ──
    QMap<QString, QString> m_lastTags;  // tags from the most recently parsed line
    static QMap<QString, QString> parseTags(const QString &tagStr);

    void processLine(const QString &line);
    void sendRawImmediate(const QString &line);  // bypass flood queue

    // Allow unit tests to drive processLine() directly
    friend class IrcConnectionTestable;
    void sendRegistration();
    static QString nickFromPrefix(const QString &prefix);
    bool applyClientCertificate();
    void handleConnectTimeout();
};

struct ClientCertMaterial {
  QList<QSslCertificate> chain;
  QSslKey key;
  QString error; // empty when no certificate was requested, or it loaded
  bool requested = false;
};

// Loads a PEM certificate chain and an unencrypted PEM private key.
// Both paths empty: requested stays false and error stays empty.
ClientCertMaterial loadClientCertificate(const QString &certPath,
                                         const QString &keyPath);
