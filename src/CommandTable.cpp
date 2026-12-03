// ── Command dispatch table ──
// Called once lazily from handleSlashCommand.
// Each entry maps a command name (uppercase) to a lambda handler.
#include "IRCConnectionManager.h"
#include "CredentialRedactor.h"
#include "DccManager.h"
#include "IrcConnection.h"
#include "IrcIdentity.h"
#include "IrcCodec.h"
#include "MessageModel.h"
#include "Settings.h"
#include <QPointer>
#include <QProcess>
#include <QTimer>

void IRCConnectionManager::initCommandTable() {
  auto &T = m_commandTable;

  // Helper: service alias (e.g. /NS -> NickServ)
  auto svcAlias = [](const QString &svc) {
    return [svc](IrcConnection *conn, const QString &, const QString &args) -> bool {
      conn->sendMessage(svc, args); return true;
    };
  };
  // Helper: channel mode shortcut (e.g. /OP -> MODE +o)
  auto modeAlias = [](const QString &flag) {
    return [flag](IrcConnection *conn, const QString &target, const QString &args) -> bool {
      QString who = args.isEmpty() ? conn->nickname() : args.trimmed();
      conn->sendRaw("MODE " + target + " " + flag + " " + who); return true;
    };
  };
  // Helper: ban mode (auto-appends !*@* if needed)
  auto banAlias = [](const QString &flag) {
    return [flag](IrcConnection *conn, const QString &target, const QString &args) -> bool {
      QString mask = args.trimmed();
      if (!mask.contains('!') && !mask.contains('@') && !mask.contains('*'))
        mask += "!*@*";
      conn->sendRaw("MODE " + target + " " + flag + " " + mask); return true;
    };
  };
  // Helper: simple raw passthrough (e.g. /OPER -> OPER args)
  auto rawCmd = [](const QString &prefix) {
    return [prefix](IrcConnection *conn, const QString &, const QString &args) -> bool {
      conn->sendRaw(prefix + (args.isEmpty() ? "" : " " + args)); return true;
    };
  };

  // ═══════════════════════════════════════════════════
  //  Chat commands
  // ═══════════════════════════════════════════════════

  T["SAY"] = [this](IrcConnection *conn, const QString &target, const QString &args) -> bool {
    QString ch = target.isEmpty() ? m_activeChannel : target;
    if (!ch.isEmpty() && !args.isEmpty()) {
      conn->sendMessage(ch, args);
      if (serverEchoes(conn)) return true; // shown from the server's echo
      const QString shown = CredentialRedactor::redactOutgoingChat(ch, args);
      QString nick = conn->nickname(), displayNick = nick;
      ChannelKey key{m_activeServer, ch};
      if (m_users.contains(key)) {
        for (const QString &u : m_users[key]) {
          auto [pfx, bare] = conn->support().splitNick(u);
          if (conn->support().same(bare, nick)) {
            if (!pfx.isEmpty()) displayNick = pfx[0] + nick;
            break;
          }
        }
      }
      QString text = "<" + displayNick + "> " + shown;
      if (m_msgModel && m_activeChannel == ch) m_msgModel->addMessage("chat", text);
      appendToChannel(m_activeServer, ch, "chat", text);
    }
    return true;
  };

  auto msgHandler = [this](IrcConnection *conn, const QString &, const QString &args) -> bool {
    QString tgt = args.section(' ', 0, 0), msg = args.section(' ', 1);
    if (!conn->support().isChannel(tgt)) openQuery(m_activeServer, tgt);
    if (!msg.isEmpty()) {
      conn->sendMessage(tgt, msg);
      if (serverEchoes(conn)) return true; // shown from the server's echo
      const QString shown = CredentialRedactor::redactOutgoingChat(tgt, msg);
      QString text = "<" + conn->nickname() + "> " + shown;
      appendToChannel(m_activeServer, tgt, "chat", text);
      if (m_msgModel && m_activeChannel == tgt) m_msgModel->addMessage("chat", text);
    }
    return true;
  };
  T["MSG"] = msgHandler; T["PRIVMSG"] = msgHandler; T["M"] = msgHandler;
  T["QUERY"] = msgHandler; T["Q"] = msgHandler;

  T["ME"] = [this](IrcConnection *conn, const QString &target, const QString &args) -> bool {
    conn->sendMessage(target, "\x01" "ACTION " + args + "\x01");
    if (serverEchoes(conn)) return true;
    QString text = "* " + conn->nickname() + " " + args;
    if (m_msgModel && m_activeChannel == target) m_msgModel->addMessage("action", text);
    appendToChannel(m_activeServer, target, "action", text);
    return true;
  };

  T["NOTICE"] = [](IrcConnection *conn, const QString &, const QString &args) -> bool {
    conn->sendNotice(args.section(' ', 0, 0), args.section(' ', 1)); return true;
  };

  T["SLAP"] = [this](IrcConnection *conn, const QString &target, const QString &args) -> bool {
    QString who = args.trimmed();
    QString msg = "slaps " + who + " around a bit with a large trout";
    conn->sendMessage(target, "\x01" "ACTION " + msg + "\x01");
    if (serverEchoes(conn)) return true;
    QString text = "* " + conn->nickname() + " " + msg;
    if (m_msgModel && m_activeChannel == target) m_msgModel->addMessage("action", text);
    appendToChannel(m_activeServer, target, "action", text);
    return true;
  };

  T["CTCP"] = [](IrcConnection *conn, const QString &, const QString &args) -> bool {
    QString tgt = args.section(' ', 0, 0);
    QString type = args.section(' ', 1, 1).toUpper();
    QString extra = args.section(' ', 2);
    if (type.isEmpty()) type = "VERSION";
    conn->sendMessage(tgt, "\x01" + type + (extra.isEmpty() ? "" : " " + extra) + "\x01");
    return true;
  };

  // ═══════════════════════════════════════════════════
  //  Channel commands
  // ═══════════════════════════════════════════════════

  auto joinHandler = [](IrcConnection *conn, const QString &, const QString &args) -> bool {
    conn->joinChannel(args.section(' ', 0, 0), args.section(' ', 1, 1)); return true;
  };
  T["JOIN"] = joinHandler; T["J"] = joinHandler;

  auto partHandler = [](IrcConnection *conn, const QString &target, const QString &args) -> bool {
    conn->partChannel(args.isEmpty() ? target : args); return true;
  };
  T["PART"] = partHandler; T["LEAVE"] = partHandler; T["P"] = partHandler;

  auto topicHandler = [](IrcConnection *conn, const QString &target, const QString &args) -> bool {
    conn->sendRaw(args.isEmpty() ? "TOPIC " + target : "TOPIC " + target + " :" + args);
    return true;
  };
  T["TOPIC"] = topicHandler; T["T"] = topicHandler;

  T["MODE"] = [](IrcConnection *conn, const QString &target, const QString &args) -> bool {
    conn->sendRaw("MODE " + (args.isEmpty() ? target : args)); return true;
  };

  T["KICK"] = [](IrcConnection *conn, const QString &target, const QString &args) -> bool {
    QString who = args.section(' ', 0, 0), reason = args.section(' ', 1);
    conn->sendRaw("KICK " + target + " " + who + (reason.isEmpty() ? "" : " :" + reason));
    return true;
  };

  auto inviteHandler = [](IrcConnection *conn, const QString &target, const QString &args) -> bool {
    conn->sendRaw("INVITE " + args.trimmed() + " " + target); return true;
  };
  T["INVITE"] = inviteHandler; T["INV"] = inviteHandler;

  auto cycleHandler = [](IrcConnection *conn, const QString &target, const QString &) -> bool {
    conn->partChannel(target, "Cycling"); conn->joinChannel(target); return true;
  };
  T["CYCLE"] = cycleHandler; T["REJOIN"] = cycleHandler;

  T["CLEAR"] = [this](IrcConnection *, const QString &, const QString &) -> bool {
    if (m_msgModel) m_msgModel->clear();
    return true;
  };
  T["CLOSE"] = [](IrcConnection *conn, const QString &target, const QString &args) -> bool {
    conn->partChannel(args.isEmpty() ? target : args.trimmed()); return true;
  };

  // ═══════════════════════════════════════════════════
  //  User-mode shortcuts
  // ═══════════════════════════════════════════════════

  T["OP"] = modeAlias("+o");       T["DEOP"] = modeAlias("-o");
  T["HALFOP"] = modeAlias("+h");   T["HOP"] = modeAlias("+h");
  T["DEHALFOP"] = modeAlias("-h"); T["DEHOP"] = modeAlias("-h");
  T["VOICE"] = modeAlias("+v");    T["V"] = modeAlias("+v");
  T["DEVOICE"] = modeAlias("-v");

  // ═══════════════════════════════════════════════════
  //  Ban shortcuts
  // ═══════════════════════════════════════════════════

  T["BAN"] = banAlias("+b"); T["B"] = banAlias("+b");
  T["UNBAN"] = banAlias("-b");

  T["KB"] = [this](IrcConnection *conn, const QString &target, const QString &args) -> bool {
    QString who = args.section(' ', 0, 0), reason = args.section(' ', 1);
    if (reason.isEmpty()) reason = "Banned";
    QString mask = who;
    if (!mask.contains('!') && !mask.contains('@') && !mask.contains('*')) mask = who + "!*@*";
    conn->sendRaw("MODE " + target + " +b " + mask);
    conn->sendRaw("KICK " + target + " " + who + " :" + reason);
    return true;
  };
  T["KICKBAN"] = T["KB"];

  // ═══════════════════════════════════════════════════
  //  Service aliases
  // ═══════════════════════════════════════════════════

  T["NS"] = svcAlias("NickServ"); T["NICKSERV"] = svcAlias("NickServ");
  T["CS"] = svcAlias("ChanServ"); T["CHANSERV"] = svcAlias("ChanServ");
  T["OS"] = svcAlias("OperServ"); T["OPERSERV"] = svcAlias("OperServ");
  T["HS"] = svcAlias("HostServ"); T["HOSTSERV"] = svcAlias("HostServ");
  T["MS"] = svcAlias("MemoServ"); T["MEMOSERV"] = svcAlias("MemoServ");
  T["BS"] = svcAlias("BotServ");  T["BOTSERV"]  = svcAlias("BotServ");
  T["HELPSERV"] = svcAlias("HelpServ");

  // ═══════════════════════════════════════════════════
  //  Connection commands
  // ═══════════════════════════════════════════════════

  T["NICK"] = [](IrcConnection *conn, const QString &, const QString &args) -> bool {
    conn->changeNick(args.trimmed()); return true;
  };

  auto quitHandler = [this](IrcConnection *conn, const QString &, const QString &args) -> bool {
    m_userDisconnected.insert(serverNameFor(conn));
    conn->disconnectFromServer(args.isEmpty() ? "NUchat" : args);
    return true;
  };
  T["QUIT"] = quitHandler; T["DISCONNECT"] = quitHandler; T["BYE"] = quitHandler;

  T["AWAY"] = [this](IrcConnection *conn, const QString &, const QString &args) -> bool {
    const QString srv = serverNameFor(conn);
    if (args.isEmpty()) {
      conn->setBack();
      setServerAway(srv, false, false);
    } else {
      conn->setAway(args);
      setServerAway(srv, true, true);
    }
    return true;
  };
  T["BACK"] = [this](IrcConnection *conn, const QString &, const QString &) -> bool {
    conn->setBack();
    setServerAway(serverNameFor(conn), false, false);
    return true;
  };

  auto rawHandler = [](IrcConnection *conn, const QString &, const QString &args) -> bool {
    conn->sendRaw(args); return true;
  };
  T["RAW"] = rawHandler; T["QUOTE"] = rawHandler;

  // ═══════════════════════════════════════════════════
  //  Info / lookup (WHOIS, WHO, etc.)
  // ═══════════════════════════════════════════════════

  auto whoisHandler = [](IrcConnection *conn, const QString &, const QString &args) -> bool {
    conn->whois(args.trimmed()); return true;
  };
  T["WHOIS"] = whoisHandler; T["W"] = whoisHandler; T["WI"] = whoisHandler;

  auto whowasHandler = [](IrcConnection *conn, const QString &, const QString &args) -> bool {
    conn->sendRaw("WHOWAS " + args.trimmed()); return true;
  };
  T["WHOWAS"] = whowasHandler; T["WW"] = whowasHandler;

  T["WHO"] = [](IrcConnection *conn, const QString &target, const QString &args) -> bool {
    conn->sendRaw("WHO " + (args.isEmpty() ? target : args)); return true;
  };
  T["NAMES"] = [](IrcConnection *conn, const QString &target, const QString &args) -> bool {
    conn->sendRaw("NAMES " + (args.isEmpty() ? target : args)); return true;
  };

  // Simple raw passthrough commands
  for (const char *c : {"LINKS", "LUSERS", "MOTD", "ADMIN", "STATS", "TRACE",
                        "USERHOST", "VERSION", "TIME", "MAP", "LIST",
                        "OPER", "SQUIT"}) {
    const QString cmd = QString::fromLatin1(c);
    T[cmd] = rawCmd(cmd);
  }

  // Special raw commands
  T["WALLOPS"] = [](IrcConnection *conn, const QString &, const QString &args) -> bool {
    conn->sendRaw("WALLOPS :" + args); return true;
  };
  T["REHASH"] = [](IrcConnection *conn, const QString &, const QString &) -> bool {
    conn->sendRaw("REHASH"); return true;
  };
  T["KILL"] = [](IrcConnection *conn, const QString &, const QString &args) -> bool {
    QString who = args.section(' ', 0, 0), reason = args.section(' ', 1);
    conn->sendRaw("KILL " + who + (reason.isEmpty() ? "" : " :" + reason)); return true;
  };
  for (const char *c : {"GLINE", "KLINE", "ZLINE", "DLINE"}) {
    const QString cmd = QString::fromLatin1(c);
    T[cmd] = rawCmd(cmd);
  }

  // ═══════════════════════════════════════════════════
  //  Ignore
  // ═══════════════════════════════════════════════════

  T["IGNORE"] = [this](IrcConnection *, const QString &, const QString &args) -> bool {
    auto say = [this](const QString &text) {
      if (m_msgModel) m_msgModel->addMessage("system", text);
    };
    const QStringList words = args.simplified().split(' ', Qt::SkipEmptyParts);
    if (words.isEmpty()) {
      const QVariantList entries = ignoreEntries();
      if (entries.isEmpty()) {
        say("Ignore list is empty");
      } else {
        say("Ignore list (" + QString::number(entries.size()) + " entries):");
        for (const QVariant &v : entries) {
          const QVariantMap m = v.toMap();
          say("  " + m.value("mask").toString() + "  [" + m.value("types").toString() + "]");
        }
      }
      return true;
    }
    const QString mask = words.first();
    const QStringList typeWords = words.mid(1);
    QStringList unknown;
    const int types = parseIgnoreTypes(typeWords, &unknown);
    if (!unknown.isEmpty() || (!typeWords.isEmpty() && types == 0)) {
      say("Unknown ignore type: " + (unknown.isEmpty() ? typeWords.join(' ') : unknown.join(' ')) +
          ". Types: PRIV CHAN NOTI CTCP INVI DCC ALL");
      return true;
    }
    addIgnoreTypes(mask, typeWords);
    say("Added to ignore list: " + normalizeIgnoreMask(mask) + "  [" +
        ignoreTypesToString(types ? types : IgnoreAll) + "]");
    return true;
  };
  T["UNIGNORE"] = [this](IrcConnection *, const QString &, const QString &args) -> bool {
    auto say = [this](const QString &text) {
      if (m_msgModel) m_msgModel->addMessage("system", text);
    };
    const QStringList words = args.simplified().split(' ', Qt::SkipEmptyParts);
    if (words.isEmpty()) {
      say("Usage: /UNIGNORE <nick!user@host> [PRIV|CHAN|NOTI|CTCP|INVI|DCC|ALL ...]");
      return true;
    }
    const QString mask = words.first();
    const QStringList typeWords = words.mid(1);
    QStringList unknown;
    const int types = parseIgnoreTypes(typeWords, &unknown);
    if (!unknown.isEmpty() || (!typeWords.isEmpty() && types == 0)) {
      say("Unknown ignore type: " + (unknown.isEmpty() ? typeWords.join(' ') : unknown.join(' ')) +
          ". Types: PRIV CHAN NOTI CTCP INVI DCC ALL");
      return true;
    }
    removeIgnoreTypes(mask, typeWords);
    say(typeWords.isEmpty() || types == IgnoreAll
            ? "Removed from ignore list: " + normalizeIgnoreMask(mask)
            : "No longer ignoring " + ignoreTypesToString(types) + " from " + normalizeIgnoreMask(mask));
    return true;
  };

  // ═══════════════════════════════════════════════════
  //  System info
  // ═══════════════════════════════════════════════════

  T["SYSINFO"] = [this](IrcConnection *conn, const QString &target, const QString &) -> bool {
    QString info = gatherSysInfo();
    conn->sendRaw("PRIVMSG " + target + " :\x01" "ACTION " + info + "\x01");
    if (serverEchoes(conn)) return true;
    QString text = "* " + conn->nickname() + " " + info;
    if (m_msgModel) m_msgModel->addMessage("action", text);
    appendToChannel(m_activeServer, target, "action", text);
    return true;
  };

  // ═══════════════════════════════════════════════════
  //  Connection to new servers
  // ═══════════════════════════════════════════════════

  // /SERVER <host> [port] [password] — port prefixed with + means SSL
  auto serverHandler = [this](IrcConnection *, const QString &, const QString &args) -> bool {
    QString host = args.section(' ', 0, 0).trimmed();
    if (host.isEmpty()) {
      if (m_msgModel) m_msgModel->addMessage("system", "Usage: /SERVER <host> [port] [password]");
      return true;
    }
    QString portStr = args.section(' ', 1, 1);
    QString pass = args.section(' ', 2);
    bool ssl = false;
    int port = 6667;
    if (portStr.startsWith('+')) {
      ssl = true;
      port = portStr.mid(1).toInt();
      if (port == 0) port = 6697;
    } else if (!portStr.isEmpty()) {
      port = portStr.toInt();
      if (port == 0) port = 6667;
    }
    QString nick = m_settings ? m_settings->getString("user/nickname", "NUchat_user") : "NUchat_user";
    QString user = m_settings ? m_settings->getString("user/username", "nuchat") : "nuchat";
    QString real = m_settings ? m_settings->getString("user/realname", "NUchat User") : "NUchat User";
    connectToServer(host, port, ssl, nick, user, real, pass);
    return true;
  };
  T["SERVER"] = serverHandler; T["NEWSERVER"] = serverHandler;

  // ═══════════════════════════════════════════════════
  //  Utility commands (/TIMER, /LASTLOG, /EXEC, /ALIAS, /NOTIFY)
  // ═══════════════════════════════════════════════════

  // /TIMER <seconds> <command or text> — runs once after the delay
  T["TIMER"] = [this](IrcConnection *, const QString &target, const QString &args) -> bool {
    bool ok = false;
    const double secs = args.section(' ', 0, 0).toDouble(&ok);
    QString cmd = args.section(' ', 1).trimmed();
    const int delayMs = (ok && secs > 0.0) ? timerIntervalMs(secs) : -1;
    if (!ok || secs <= 0.0 || cmd.isEmpty() || delayMs < 0) {
      if (m_msgModel)
        m_msgModel->addMessage("system",
            ok && secs > 0.0 && delayMs < 0
                ? "Timer delay is too large"
                : "Usage: /TIMER <seconds> <command>");
      return true;
    }
    QString srv = m_activeServer, tgt = target;
    QTimer::singleShot(delayMs, this, [this, srv, tgt, cmd]() {
      QString prevServer = m_activeServer, prevChannel = m_activeChannel;
      m_activeServer = srv;
      m_activeChannel = tgt;
      sendMessage(tgt, cmd);
      m_activeServer = prevServer;
      m_activeChannel = prevChannel;
    });
    if (m_msgModel)
      m_msgModel->addMessage("system", "Timer set: \"" + cmd + "\" in " + QString::number(secs) + "s");
    return true;
  };

  // /LASTLOG <text> — show matching lines from the current buffer
  T["LASTLOG"] = [this](IrcConnection *, const QString &, const QString &args) -> bool {
    QString pattern = args.trimmed();
    if (pattern.isEmpty()) {
      if (m_msgModel) m_msgModel->addMessage("system", "Usage: /LASTLOG <text>");
      return true;
    }
    if (!m_msgModel) return true;
    ChannelKey key{m_activeServer, m_activeChannel};
    const auto &hist = m_history.value(key);
    QVector<StoredMessage> matches;
    for (const auto &m : hist) {
      if (m.text.contains(pattern, Qt::CaseInsensitive))
        matches.append(m);
    }
    static constexpr int kMaxLastlog = 100;
    int start = qMax(0, matches.size() - kMaxLastlog);
    m_msgModel->addMessage("system",
        "── LastLog: \"" + pattern + "\" (" + QString::number(matches.size()) + " matches) ──");
    for (int i = start; i < matches.size(); ++i)
      m_msgModel->addMessage(matches[i].type, matches[i].text, matches[i].timestamp);
    m_msgModel->addMessage("system", "── End of LastLog ──");
    return true;
  };

  // /EXEC [-o] <command> — run a shell command; -o sends output to the channel
  T["EXEC"] = [this](IrcConnection *conn, const QString &target, const QString &args) -> bool {
    bool sendOutput = false;
    QString cmdLine = args;
    if (cmdLine.startsWith("-o ")) {
      sendOutput = true;
      cmdLine = cmdLine.mid(3);
    }
    cmdLine = cmdLine.trimmed();
    if (cmdLine.isEmpty()) {
      if (m_msgModel) m_msgModel->addMessage("system", "Usage: /EXEC [-o] <command>");
      return true;
    }
    auto *proc = new QProcess(this);
    QPointer<IrcConnection> connGuard(conn);
    QString tgt = target;
    connect(proc, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this,
            [this, proc, connGuard, tgt, sendOutput](int, QProcess::ExitStatus) {
      const QString out = QString::fromUtf8(proc->readAllStandardOutput()) +
                          QString::fromUtf8(proc->readAllStandardError());
      static constexpr int kMaxExecLines = 20;
      QStringList lines = out.split('\n', Qt::SkipEmptyParts);
      if (lines.size() > kMaxExecLines) {
        int dropped = lines.size() - kMaxExecLines;
        lines = lines.mid(0, kMaxExecLines);
        lines << QStringLiteral("... (%1 more lines suppressed)").arg(dropped);
      }
      for (const QString &line : lines) {
        if (sendOutput && connGuard && connGuard->isConnected()) {
          connGuard->sendMessage(tgt, line);
          if (serverEchoes(connGuard)) continue;
          QString echo = "<" + connGuard->nickname() + "> " + line;
          appendToChannel(m_activeServer, tgt, "chat", echo);
          if (m_msgModel && m_activeChannel == tgt)
            m_msgModel->addMessage("chat", echo);
        } else if (m_msgModel) {
          m_msgModel->addMessage("system", line);
        }
      }
      proc->deleteLater();
    });
    // Kill runaway commands after 15s
    QTimer::singleShot(15000, proc, [proc]() {
      if (proc->state() != QProcess::NotRunning) proc->kill();
    });
#ifdef Q_OS_WIN
    proc->start("cmd", {"/c", cmdLine});
#else
    proc->start("/bin/sh", {"-c", cmdLine});
#endif
    return true;
  };

  // /ALIAS [<name> <expansion>] — define or list user aliases ($* = args)
  T["ALIAS"] = [this](IrcConnection *, const QString &, const QString &args) -> bool {
    if (!m_msgModel) return true;
    QString name = args.section(' ', 0, 0).trimmed().toUpper();
    QString expansion = args.section(' ', 1).trimmed();
    if (name.startsWith('/')) name = name.mid(1);
    if (name.isEmpty()) {
      // List all aliases
      if (!m_settings) return true;
      const QStringList aliasKeys = m_settings->allKeysIn("aliases");
      if (aliasKeys.isEmpty()) {
        m_msgModel->addMessage("system", "No aliases defined — use /ALIAS <name> <expansion>");
      } else {
        m_msgModel->addMessage("system", "Aliases:");
        for (const QString &k : aliasKeys)
          m_msgModel->addMessage("system",
              "  /" + k + " → " + m_settings->getString("aliases/" + k));
      }
      return true;
    }
    if (expansion.isEmpty()) {
      m_msgModel->addMessage("system", "Usage: /ALIAS <name> <expansion>   ($* = arguments)");
      return true;
    }
    if (m_settings) {
      m_settings->setString("aliases/" + name, expansion);
      m_settings->sync();
    }
    m_msgModel->addMessage("system", "Alias added: /" + name + " → " + expansion);
    return true;
  };
  T["UNALIAS"] = [this](IrcConnection *, const QString &, const QString &args) -> bool {
    QString name = args.trimmed().toUpper();
    if (name.startsWith('/')) name = name.mid(1);
    if (name.isEmpty()) {
      if (m_msgModel) m_msgModel->addMessage("system", "Usage: /UNALIAS <name>");
      return true;
    }
    if (m_settings) {
      m_settings->remove("aliases/" + name);
      m_settings->sync();
    }
    if (m_msgModel) m_msgModel->addMessage("system", "Alias removed: /" + name);
    return true;
  };

  // /NOTIFY                       list the notify list and who is online
  // /NOTIFY nick[,nick...] [net]   watch on this network, on net, or * = all
  // /NOTIFY -nick[,nick...] [net]  stop watching
  // /CHARSET [name] — show or change this connection's text encoding until
  // it reconnects (the Network List sets it for good).
  T["CHARSET"] = [this](IrcConnection *conn, const QString &, const QString &args) -> bool {
    if (!m_msgModel) return true;
    const QString want = args.trimmed();
    if (!conn) {
      m_msgModel->addMessage("error", "Not connected");
      return true;
    }
    if (want.isEmpty()) {
      m_msgModel->addMessage("system", "Charset for " + m_activeServer + ": " + conn->encoding() +
                             (IrcCodec::isUtf8(conn->encoding())
                                  ? QStringLiteral(" (text that is not valid UTF-8 is read as windows-1252)")
                                  : QStringLiteral(" (valid UTF-8 is still read as UTF-8)")));
      m_msgModel->addMessage("system", "Available: " + IrcCodec::offeredCharsets().join(", "));
      return true;
    }
    if (IrcCodec::canonicalName(want).isEmpty()) {
      m_msgModel->addMessage("error", "Unknown charset: " + want);
      return true;
    }
    conn->setEncoding(want);
    m_msgModel->addMessage("system", "Charset for " + m_activeServer + " is now " + conn->encoding() +
                           " until reconnect. Set it in the Network List to keep it.");
    return true;
  };

  T["NOTIFY"] = [this](IrcConnection *, const QString &, const QString &args) -> bool {
    if (!m_settings || !m_msgModel) return true;
    const QStringList words = args.simplified().split(' ', Qt::SkipEmptyParts);
    if (words.isEmpty()) {
      const QVariantList entries = notifyEntries();
      if (entries.isEmpty()) {
        m_msgModel->addMessage("system", "Notify list is empty. Use /NOTIFY <nick> to add.");
        return true;
      }
      m_msgModel->addMessage("system", "Notify list (" + QString::number(entries.size()) + "):");
      for (const QVariant &v : entries) {
        const QVariantMap m = v.toMap();
        const QString net = m.value("network").toString();
        QString status = m.value("status").toString();
        if (status == "online")
          status = "online on " + m.value("onlineOn").toString();
        m_msgModel->addMessage("system", "  " + m.value("nick").toString() + "  [" +
                               (net.isEmpty() ? QStringLiteral("all networks") : net) +
                               "]  " + status);
      }
      return true;
    }
    QString first = words.first();
    const bool remove = first.startsWith('-');
    if (remove) first = first.mid(1);
    // Network: an explicit name, "*" for all networks, or the active one.
    QString network = words.size() > 1 ? words.at(1) : m_activeServer;
    if (network == QLatin1String("*")) network.clear();
    const QString where = network.isEmpty() ? QStringLiteral("all networks") : network;
    for (const QString &nick : first.split(',', Qt::SkipEmptyParts)) {
      if (remove) {
        m_msgModel->addMessage("system", removeNotify(nick, network)
            ? "Removed from notify list (" + where + "): " + nick
            : nick + " is not on the notify list for " + where);
      } else {
        m_msgModel->addMessage("system", addNotify(nick, network)
            ? "Added to notify list (" + where + "): " + nick
            : nick + " is already on the notify list for " + where);
      }
    }
    return true;
  };

  // ═══════════════════════════════════════════════════
  //  DCC
  // ═══════════════════════════════════════════════════

  T["DCC"] = [this](IrcConnection *conn, const QString &, const QString &args) -> bool {
    QString sub = args.section(' ', 0, 0).toUpper();
    if (sub == "SEND") {
      QString nick = args.section(' ', 1, 1);
      QString path = args.section(' ', 2).trimmed();
      if (nick.isEmpty() || path.isEmpty()) {
        if (m_msgModel) m_msgModel->addMessage("system", "Usage: /DCC SEND <nick> <filepath>");
      } else if (m_dccManager) {
        // Wire the active connection so the CTCP offer is actually sent
        m_dccManager->setConnection(conn);
        m_dccManager->sendFile(nick, path);
        if (m_msgModel) m_msgModel->addMessage("system", "DCC: Sending " + path + " to " + nick);
      }
    } else if (sub == "CHAT" || sub == "ACCEPT" || sub == "CLOSE" || sub == "DECLINE") {
      QString nick = args.section(' ', 1, 1).trimmed();
      const QString server = serverNameFor(conn);
      if (nick.isEmpty() && isDccChatTab(m_activeChannel))
        nick = m_activeChannel.mid(1);
      if (nick.isEmpty()) {
        if (m_msgModel)
          m_msgModel->addMessage("system", "Usage: /DCC " + sub + " <nick>");
      } else if (sub == "CHAT") {
        offerDccChat(server, nick);
      } else if (sub == "ACCEPT") {
        acceptDccChat(server, nick);
      } else {
        closeDccChat(server, nick);
      }
    } else {
      if (m_msgModel)
        m_msgModel->addMessage("system", "Usage: /DCC SEND <nick> <filepath> | /DCC CHAT <nick> | "
                                         "/DCC ACCEPT <nick> | /DCC CLOSE <nick>");
    }
    return true;
  };
}
