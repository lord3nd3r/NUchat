#pragma once

#include "IrcIdentity.h"
#include <QElapsedTimer>
#include <QHash>
#include <QHostAddress>
#include <QMap>
#include <QObject>
#include <QRegularExpression>
#include <QSet>
#include <QStringList>
#include <QTimer>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>
#include <QVector>
#include <functional>

class IrcConnection;
class MessageModel;
class ServerChannelModel;
class Logger;
class Settings;
class DccManager;

class IRCConnectionManager : public QObject {
  Q_OBJECT
  Q_PROPERTY(QString currentNick READ currentNick NOTIFY currentNickChanged)
  Q_PROPERTY(QString channelTopic READ channelTopic NOTIFY channelTopicChanged)
  Q_PROPERTY(
      QStringList channelUsers READ channelUsers NOTIFY channelUsersChanged)
  Q_PROPERTY(bool isAway READ isAway NOTIFY awayStateChanged)
  Q_PROPERTY(int lagMs READ lagMs NOTIFY lagChanged)
  // Bumped when a user's away state or account changes, so QML bindings
  // that call isNickAway()/nickAccount() re-evaluate.
  Q_PROPERTY(int userInfoRevision READ userInfoRevision NOTIFY userInfoChanged)
  Q_PROPERTY(bool identdRunning READ identdRunning NOTIFY identdChanged)

public:
  explicit IRCConnectionManager(QObject *parent = nullptr);
  ~IRCConnectionManager();

  void setMessageModel(MessageModel *model);
  void setServerChannelModel(ServerChannelModel *model);
  void setLogger(Logger *logger);
  void setSettings(Settings *settings);
  void setDccManager(DccManager *dcc);
  int lagMs() const { return m_lagMs; }
  int userInfoRevision() const { return m_userInfoRevision; }

  // ── Ident server (RFC 1413), off by default ──
  // Applies identd/enabled and identd/port; returns an error or "".
  Q_INVOKABLE QString applyIdentdSettings();
  // Turns it on or off, saves the setting, returns an error or "".
  Q_INVOKABLE QString setIdentdEnabled(bool on);
  bool identdRunning() const;
  // Username for a connection of ours (local port, remote port, server
  // address), or "" when none matches.
  QString identFor(quint16 localPort, quint16 remotePort, const QHostAddress &peer) const;

  // IRCv3 user state on the active server (away-notify, account-notify,
  // extended-join).
  Q_INVOKABLE bool isNickAway(const QString &nick) const;
  Q_INVOKABLE QString nickAwayMessage(const QString &nick) const;
  Q_INVOKABLE QString nickAccount(const QString &nick) const;

  // Connect to a server  (called from C++ or QML)
  Q_INVOKABLE void connectToServer(const QString &host, int port = 6697,
                                   bool ssl = true,
                                   const QString &nick = "NUchat_user",
                                   const QString &user = "nuchat",
                                   const QString &realname = "NUchat User",
                                   const QString &password = QString(),
                                   const QString &saslMethod = QString(),
                                   const QString &saslUser = QString(),
                                   const QString &saslPass = QString(),
                                   const QString &nickServCmd = QString(),
                                   const QString &nickServPass = QString(),
                                   const QString &autojoin = QString(),
                                   const QString &perform = QString(),
                                   const QString &displayName = QString());
  Q_INVOKABLE void disconnectFromServer(const QString &host);
  Q_INVOKABLE void disconnectAll();

  // Channel / messaging (called from QML)
  Q_INVOKABLE void joinChannel(const QString &channel,
                               const QString &key = QString());
  Q_INVOKABLE void partChannel(const QString &channel,
                               const QString &reason = QString());
  Q_INVOKABLE void closeChannel(const QString &serverName,
                                const QString &channelName);
  Q_INVOKABLE void closeServer(const QString &serverName);
  Q_INVOKABLE void sendMessage(const QString &target, const QString &message);
  Q_INVOKABLE void sendRawCommand(const QString &raw);
  Q_INVOKABLE void changeNick(const QString &newNick);

  // Switch active context
  Q_INVOKABLE void setActiveServer(const QString &host);
  Q_INVOKABLE void setActiveChannel(const QString &channel);

  // Per-channel message history
  Q_INVOKABLE void switchToChannel(const QString &serverName,
                                   const QString &channel);

  // Open a private query tab (creates tab if needed, switches to it)
  Q_INVOKABLE void openQuery(const QString &serverName, const QString &nick);

  // Unread / highlight state queries for the sidebar
  Q_INVOKABLE bool hasUnread(const QString &server,
                             const QString &channel) const;
  Q_INVOKABLE bool hasHighlight(const QString &server,
                                const QString &channel) const;
  Q_INVOKABLE void clearUnread(const QString &server, const QString &channel);
  // DCC CHAT: tabs are named "=nick" under the server they came from.
  // Detached buffers: a separate window shows one buffer from its own
  // MessageModel, fed by appendToChannel alongside the history.
  Q_INVOKABLE QObject *detachBuffer(const QString &server, const QString &channel);
  Q_INVOKABLE void attachBuffer(const QString &server, const QString &channel);
  Q_INVOKABLE bool isDetached(const QString &server, const QString &channel) const;
  // Runs text typed in a detached window as if it were typed in that tab.
  Q_INVOKABLE void sendMessageTo(const QString &server, const QString &channel,
                                 const QString &text);
  Q_INVOKABLE void offerDccChat(const QString &server, const QString &nick);
  Q_INVOKABLE void acceptDccChat(const QString &server, const QString &nick);
  Q_INVOKABLE void closeDccChat(const QString &server, const QString &nick);
  Q_INVOKABLE static bool isDccChatTab(const QString &name) {
    return name.size() > 1 && name.at(0) == QLatin1Char('=');
  }
  Q_INVOKABLE bool anyUnread() const { return !m_unread.isEmpty(); }
  Q_INVOKABLE bool anyHighlight() const { return !m_highlighted.isEmpty(); }

  // ── Ignore list ──
  // What an ignore entry hides. An entry with no explicit types hides ALL.
  // CTCP ACTION (/me) is a message (PRIV or CHAN), not CTCP; a CTCP DCC offer
  // is DCC, not CTCP.
  enum IgnoreType {
    IgnorePriv = 1,    // PRIV: private messages (and /me in a query)
    IgnoreChan = 2,    // CHAN: channel messages (and /me in a channel)
    IgnoreNotice = 4,  // NOTI: notices
    IgnoreCtcp = 8,    // CTCP: CTCP requests and replies; also stops auto-replies
    IgnoreInvite = 16, // INVI: channel invitations
    IgnoreDcc = 32,    // DCC: DCC offers
    IgnoreAll = 63
  };
  // Parse tokens such as "CTCP", "priv", "ALL" (case-insensitive; a token may
  // hold several types joined by commas). Unrecognised tokens go to *unknown.
  static int parseIgnoreTypes(const QStringList &tokens,
                              QStringList *unknown = nullptr);
  // "ALL", or the types joined by commas in a fixed order: "PRIV,CHAN,CTCP".
  static QString ignoreTypesToString(int types);
  // A bare nick becomes nick!*@*; anything with ! or @ is kept as typed.
  static QString normalizeIgnoreMask(const QString &mask);

  // addIgnore hides ALL. addIgnoreTypes sets exactly the given types for the
  // mask, replacing the types an existing entry had.
  Q_INVOKABLE void addIgnore(const QString &mask);
  Q_INVOKABLE void addIgnoreTypes(const QString &mask, const QStringList &types);
  // removeIgnore deletes the entry. removeIgnoreTypes only takes the given
  // types off it and deletes the entry once none are left.
  Q_INVOKABLE void removeIgnore(const QString &mask);
  Q_INVOKABLE void removeIgnoreTypes(const QString &mask, const QStringList &types);
  Q_INVOKABLE QStringList ignoreList() const; // masks only
  // [{mask, types}] where types reads "ALL" or "PRIV,CTCP".
  Q_INVOKABLE QVariantList ignoreEntries() const;
  Q_INVOKABLE void clearIgnoreList();

  // ── Notify list ──
  // network empty = every network ("notify/list"), otherwise only there
  // ("notify/networks"). Return false when nothing changed.
  Q_INVOKABLE bool addNotify(const QString &nick, const QString &network);
  Q_INVOKABLE bool removeNotify(const QString &nick, const QString &network);
  // [{nick, network, status: online|offline|unknown, onlineOn}]
  Q_INVOKABLE QVariantList notifyEntries() const;
  // Connected networks plus networks that have their own entries.
  Q_INVOKABLE QStringList notifyNetworkNames() const;

  // Charsets the Network List offers (UTF-8 first).
  Q_INVOKABLE QStringList supportedEncodings() const;

  // ── Away log ──
  Q_INVOKABLE QVariantList awayLog() const;

  // ── Save Buffer ──
  // A file:// URL from a FileDialog (or a plain path) as a local path.
  Q_INVOKABLE QString localPath(const QUrl &url) const;
  // The buffer as plain text: one "[yyyy-MM-dd HH:mm:ss] line" per message,
  // formatting stripped, inline image embeds left out.
  Q_INVOKABLE QString bufferPlainText(const QString &server,
                                      const QString &channel) const;
  // Writes the active buffer to fileUrl (UTF-8). Empty string on success,
  // otherwise the error.
  Q_INVOKABLE QString saveActiveBuffer(const QUrl &fileUrl);
  // Suggested file name for the active buffer, e.g. "libera-#nuchat.txt".
  Q_INVOKABLE QString activeBufferFileName() const;
  Q_INVOKABLE void clearAwayLog();
  bool isAway() const;
  Q_INVOKABLE void openExternalUrl(const QString &url);
  // Scheme allowlist (http, https, irc, ircs, mailto) for openExternalUrl.
  static bool isSafeExternalUrl(const QString &url);

  // ── URL Grabber ──
  Q_INVOKABLE QVariantList grabbedUrls() const;
  Q_INVOKABLE void clearGrabbedUrls();

  IrcConnection *activeConnection() const;
  QString currentNick() const;
  QString channelTopic() const;
  // Raw topic text (mIRC control codes intact) — for inline topic editing
  Q_INVOKABLE QString channelTopicRaw() const;
  QStringList channelUsers() const;
  Q_INVOKABLE QString channelModes() const;

  // Channel message history
  struct ChannelKey {
    QString server;
    QString channel;
    bool operator<(const ChannelKey &o) const {
      int cmp = server.compare(o.server, Qt::CaseInsensitive);
      if (cmp != 0)
        return cmp < 0;
      const IrcCaseMapping mapping = IrcNetworkRegistry::factsFor(server).mapping;
      return ircLower(channel, mapping).compare(ircLower(o.channel, mapping)) < 0;
    }
    bool operator==(const ChannelKey &o) const {
      const IrcCaseMapping mapping = IrcNetworkRegistry::factsFor(server).mapping;
      return server.compare(o.server, Qt::CaseInsensitive) == 0 &&
             ircEquals(channel, o.channel, mapping);
    }
    friend size_t qHash(const ChannelKey &k, size_t seed = 0) {
      const IrcCaseMapping mapping = IrcNetworkRegistry::factsFor(k.server).mapping;
      return qHash(k.server.toLower(), seed) ^
             qHash(ircLower(k.channel, mapping), seed);
    }
  };

  struct StoredMessage {
    QString type;
    QString text;
    QString timestamp;
  };

signals:
  void clientAdded(IrcConnection *conn);
  void currentNickChanged(const QString &nick);
  // An incoming DCC CHAT offer is waiting for accept or decline.
  void dccChatOffered(const QString &server, const QString &nick, const QString &peer);
  // A detached buffer's tab was closed (or its server): close its window.
  void detachedBufferClosed(const QString &server, const QString &channel);
  void channelJoined(const QString &server, const QString &channel);
  void channelAdded(const QString &server, const QString &channel);
  void channelParted(const QString &server, const QString &channel);
  void serverRegistered(const QString &host);
  void serverClosed(const QString &serverName);
  void channelTopicChanged(const QString &topic);
  void channelUsersChanged(const QStringList &users);
  void channelModesChanged(const QString &modes);
  void rawLineReceived(const QString &direction, const QString &line);
  void unreadStateChanged();
  void ignoreListChanged();
  void notifyListChanged();
  void userInfoChanged();
  void identdChanged();
  void awayStateChanged(bool away);
  void awayLogUpdated();
  void urlGrabbed(const QString &url, const QString &nick,
                  const QString &channel);
  // Desktop notification trigger: emitted for highlights/PMs on non-active channels
  void notifyUser(const QString &title, const QString &message,
                  bool isHighlight, bool isPrivate);
  void lagChanged(int ms);
  void banListEntry(const QString &channel, const QString &mask,
                    const QString &setBy, const QString &timestamp);
  void banListEnd(const QString &channel);
  void channelListEntry(const QString &channel, int users, const QString &topic);
  void channelListEnd();

private:
  void wireConnection(IrcConnection *conn);
  void appendToChannel(const QString &server, const QString &channel,
                       const QString &type, const QString &text);
  QString serverNameFor(IrcConnection *conn) const;
  IrcConnection *connectionForServer(const QString &name) const;
  static QString gatherSysInfo();
  // True when the full prefix nick!user@host matches an entry hiding `type`.
  // Server prefixes (no ! or @) are never ignored.
  bool isIgnored(const QString &prefix, int type) const;
  // Same, but never ignores our own nick (ZNC echoes our own lines back).
  bool isIgnoredFrom(IrcConnection *conn, const QString &prefix, int type) const;
  bool ctcpRepliesEnabled() const;
  // Notify list internals
  QStringList notifyNicksFor(const QString &network) const;
  void startNotify(IrcConnection *conn);
  void pollIson(IrcConnection *conn);
  bool consumeIsonReply(IrcConnection *conn, const QString &trailing);
  void setNotifyStatus(IrcConnection *conn, const QString &nick, bool online,
                       const QString &userhost = QString());
  void loadIgnores();
  void saveIgnores();
  void extractUrls(const QString &text, const QString &nick,
                   const QString &channel);
  void executePerformCommands(const QString &server);
  void attemptReconnect(const QString &host);
  // Empty on success. A non-empty string means the connection must not proceed
  // (a configured proxy could not be applied, so a direct connection is refused).
  QString applyProxySettings(IrcConnection *conn);
  void ensureScrollbackLoaded(const QString &server, const QString &channel);
  void cleanupChannelState(const QString &server, const QString &channel);
  // ── Command dispatch table ──
  // Each handler receives (conn, target, args) and returns true if consumed.
  using CommandHandler = std::function<bool(IrcConnection *conn,
                                            const QString &target,
                                            const QString &args)>;
  QHash<QString, CommandHandler> m_commandTable;
  void initCommandTable();
  // Dispatch /command input — returns true if the message was consumed.
  bool handleSlashCommand(IrcConnection *conn, const QString &target,
                          const QString &cmd, const QString &args);

  QVector<IrcConnection *> m_connections;
  QMap<IrcConnection *, QString> m_connToName; // conn -> display name (host)
  MessageModel *m_msgModel = nullptr;
  ServerChannelModel *m_treeModel = nullptr;
  Logger *m_logger = nullptr;
  Settings *m_settings = nullptr;

  QString m_activeServer;
  QString m_activeChannel;

  // Per-channel message history
  static constexpr int kMaxHistoryPerChannel = 5000;
  QMap<ChannelKey, QVector<StoredMessage>> m_history;
  QHash<ChannelKey, MessageModel *> m_detached;
  void releaseDetached(const QString &server, const QString &channel, bool notify);
  void replayHistory(MessageModel *model, const QString &server, const QString &channel);

  // Per-channel topic and user lists
  QMap<ChannelKey, QString> m_topics;
  QMap<ChannelKey, QStringList> m_users;
  QMap<ChannelKey, QString> m_modes;  // per-channel mode string (+nst etc.)

  // Unread / highlight tracking
  QSet<QString> m_unread;      // "server\nchannel" keys with new messages
  QSet<QString> m_highlighted; // "server\nchannel" keys with nick mentions
  // True while appending a line we sent from another client (ZNC
  // self-message), so it doesn't mark unread, highlight or notify.
  bool m_appendingOwnLine = false;
  QSet<QString>
      m_scrollbackLoaded; // "server\nchannel" keys mapped to loaded scrollback
  QString unreadKey(const QString &server, const QString &channel) const {
    const IrcCaseMapping mapping = IrcNetworkRegistry::factsFor(server).mapping;
    return server.toLower() + "\n" + ircLower(channel, mapping);
  }
  bool isViewing(const QString &server, const QString &channel) const;
  void showLine(const QString &server, const QString &channel, const QString &type,
                const QString &text);
  void ensureTab(const QString &server, const QString &channel);
  // Send text (or an action) into a "=nick" DCC chat tab; shows it locally.
  void dccChatSay(const QString &server, const QString &tab, const QString &text,
                  bool action);
  bool sameIdentity(const QString &server, const QString &a,
                    const QString &b) const;
  bool isChannelName(const QString &server, const QString &name) const;
  void publishSupport(const QString &server, const IrcSupport &support);
  void applyTlsPreferences(IrcConnection *conn);
  QString messageTimestamp(const QString &server) const;
  void showOnOriginServer(const QString &server, const QString &type,
                          const QString &text);
  void retireConnection(IrcConnection *conn);
  void rememberEmbed(const QString &server, const QString &channel,
                     const QString &html);
  void trimHistory(QVector<StoredMessage> &hist);
  void refreshDccSettings();
  void setServerAway(const QString &server, bool away, bool clearLog);
  friend class ManagerRoutingTest;
  friend class TestProtocol;

  // ── Structured WHOIS accumulation ──
  // Key: "server\nnick", Value: accumulated formatted lines
  QMap<QString, QStringList> m_whoisBuffer;

  // ── Ignore list ──
  struct IgnoreEntry {
    QString mask;  // nick!user@host, wildcards * and ? supported
    int types = IgnoreAll;
    QRegularExpression re;
  };
  QList<IgnoreEntry> m_ignores;

  // ── DCC file transfer ──
  DccManager *m_dccManager = nullptr;

  // ── Lag meter ──
  // Per-connection lag tracking for multi-server support
  struct LagState {
    QElapsedTimer pingSent;
    bool pending = false;
    int lagMs = -1;
  };
  QTimer m_lagTimer;
  QMap<IrcConnection *, LagState> m_lagState;

  // ── Notify list state per connection ──
  struct NotifyState {
    bool started = false;     // set at end of MOTD, once ISUPPORT is known
    bool useMonitor = false;  // MONITOR, otherwise ISON polling
    QHash<QString, QString> online; // folded nick -> nick
    QSet<QString> known;      // folded nicks whose status we have seen
    int isonPending = 0;      // ISON replies still expected for this poll
    QSet<QString> isonSeen;
    QStringList monList;      // RPL_MONLIST lines until RPL_ENDOFMONLIST
  };
  QHash<IrcConnection *, NotifyState> m_notify;
  QTimer m_isonTimer;

  int m_userInfoRevision = 0;
  class IdentServer *m_identd = nullptr;
  QTimer m_userInfoTimer; // coalesces a burst of WHO replies into one update

  // ── WHO on join: learn who is already away (and accounts with WHOX) ──
  // Channels are queued after their NAMES list arrives and sent one at a
  // time per connection, at most one per tick, so joining many channels at
  // connect does not flood. Replies to these requests are not shown.
  QHash<IrcConnection *, QSet<QString>> m_whoAfterNames; // folded channels just joined
  QHash<IrcConnection *, QStringList> m_whoQueue;
  QHash<IrcConnection *, QString> m_whoInFlight;          // folded channel
  QHash<IrcConnection *, qint64> m_whoSentAt;             // ms since epoch
  QTimer m_whoTimer;
  static constexpr int kWhoIntervalMs = 1500;
  static constexpr int kWhoMaxUsers = 500;   // skip WHO for bigger channels
  static constexpr int kWhoStaleMs = 30000;  // give up on an unanswered WHO
  void queueWho(IrcConnection *conn, const QString &channel);
  void pumpWho();
  void clearWho(IrcConnection *conn);
  // echo-message: the server sends our own messages back, so they are shown
  // from the echo instead of locally.
  static bool serverEchoes(IrcConnection *conn);
  static constexpr int kIsonIntervalMs = 60000;
  int m_lagMs = -1; // -1 = unknown (aggregate / active connection)

  // ── Auto-reconnect state ──
  struct ReconnectInfo {
    QString host;
    int port;
    bool ssl;
    QString nick;
    QString user;
    QString realname;
    QString password;
    QString saslMethod;
    QString saslUser;
    QString saslPass;
    QString nickServCmd;
    QString nickServPass;
    QString autojoin;  // comma/space-separated channels joined on connect
    QString perform;   // newline-separated commands run on connect
    QString displayName;
    int attempts = 0;
    QTimer *timer = nullptr;
  };
  QMap<QString, ReconnectInfo> m_reconnectInfo; // host -> reconnect params
  // Hosts the user intentionally disconnected (suppresses auto-reconnect
  // for that host only — a global flag would break multi-server semantics)
  QSet<QString> m_userDisconnected;

  // ── Away log (per server, not one flag for every connection) ──
  struct AwayLogEntry {
    QString timestamp;
    QString nick;
    QString channel;
    QString message;
  };
  struct AwayState {
    bool away = false;
    QVector<AwayLogEntry> log;
  };
  QHash<QString, AwayState> m_awayByServer;

  // ── URL Grabber ──
  struct GrabbedUrl {
    QString url;
    QString nick;
    QString channel;
    QString timestamp;
  };
  static constexpr int kMaxGrabbedUrls = 500;
  QVector<GrabbedUrl> m_grabbedUrls;

  static constexpr int kMaxAwayLogEntries = 500;
};
