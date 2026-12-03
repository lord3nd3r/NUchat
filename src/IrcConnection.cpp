#include "IrcConnection.h"
#include "SaslScram.h"
#include "IrcCodec.h"
#include "CredentialRedactor.h"
#include "IrcIdentity.h"
#include "NetSafety.h"
#include "Version.h"
#include <QDebug>
#include <QFile>
#include <QScopeGuard>

IrcConnection::IrcConnection(QObject *parent)
    : QObject(parent), m_socket(new QSslSocket(this)), m_port(6697),
      m_useSsl(true), m_nickname("NUchat_user"), m_username("nuchat"),
      m_realname("NUchat User"), m_registered(false) {
  connect(m_socket, &QSslSocket::readyRead, this, &IrcConnection::onReadyRead);
  connect(m_socket, &QSslSocket::disconnected, this,
          &IrcConnection::onDisconnectedSlot);
  // A connect that fails (refused, DNS, proxy, unreachable) never emits
  // disconnected(); without this the auto-reconnect chain never started.
  connect(m_socket, &QAbstractSocket::errorOccurred, this,
          &IrcConnection::onSocketError);
  connect(m_socket, qOverload<const QList<QSslError> &>(&QSslSocket::sslErrors),
          this, &IrcConnection::onSslErrors);

  // Flood protection: drain one queued message per timer tick
  m_sendTimer.setInterval(kDrainIntervalMs);
  connect(&m_sendTimer, &QTimer::timeout, this, &IrcConnection::drainSendQueue);

  m_connectTimeoutTimer.setSingleShot(true);
  connect(&m_connectTimeoutTimer, &QTimer::timeout, this,
          &IrcConnection::handleConnectTimeout);

  // CAP/SASL negotiation timeout — if registration stalls, force CAP END
  m_regTimeoutTimer.setSingleShot(true);
  m_regTimeoutTimer.setInterval(kRegistrationTimeoutMs);
  connect(&m_regTimeoutTimer, &QTimer::timeout, this, [this]() {
    if (m_registered ||
        m_socket->state() != QAbstractSocket::ConnectedState)
      return;
    qWarning() << "[IRC] CAP/SASL negotiation timed out on" << m_host
               << "— sending CAP END to complete registration";
    m_saslInProgress = false;
    emit errorOccurred(
        tr("CAP/SASL negotiation timed out — completing registration"));
    sendRawImmediate("CAP END");
  });
}

IrcConnection::~IrcConnection() = default;

void IrcConnection::connectToServer(const QString &host, quint16 port,
                                    bool useSsl) {
  m_host = host;
  m_port = port;
  m_useSsl = useSsl;
  m_registered = false;
  m_socketReady = false;
  m_connectPending = true;
  m_disconnectNotified = false;
  m_readBuffer.clear();
  m_support = IrcSupport();

  if (m_socket->isOpen())
    m_socket->disconnectFromHost();

  m_connectTimeoutTimer.start(kConnectTimeoutMs);

  // Drop any previous connect wiring: if this object last connected in the
  // other SSL mode, the stale signal would fire registration on plain
  // `connected` before the TLS handshake completes (and a second time on
  // `encrypted`).
  disconnect(m_socket, &QSslSocket::encrypted, this,
             &IrcConnection::onSocketConnected);
  disconnect(m_socket, &QSslSocket::connected, this,
             &IrcConnection::onSocketConnected);

  if (useSsl) {
    if (!applyClientCertificate()) {
      m_connectPending = false;
      m_connectTimeoutTimer.stop();
      return;
    }
    // Connect the encrypted signal for SSL
    connect(m_socket, &QSslSocket::encrypted, this,
            &IrcConnection::onSocketConnected, Qt::UniqueConnection);
    m_socket->connectToHostEncrypted(host, port);
  } else {
    connect(m_socket, &QSslSocket::connected, this,
            &IrcConnection::onSocketConnected, Qt::UniqueConnection);
    m_socket->connectToHost(host, port);
  }
  qDebug() << "[IRC] Connecting to" << host << ":" << port
           << (useSsl ? "(SSL)" : "(plain)");
}

void IrcConnection::disconnectFromServer(const QString &quitMsg) {
  if (m_socket->isOpen()) {
    // Bypass the flood queue — the socket closes immediately after, so a
    // queued QUIT would be silently dropped.
    sendRawImmediate("QUIT :" + quitMsg);
    m_socket->flush();
    m_socket->disconnectFromHost();
  }
}

void IrcConnection::sendRaw(const QString &line) {
  if (m_socket->state() != QAbstractSocket::ConnectedState &&
      m_socket->state() != QAbstractSocket::BoundState)
    return;

  // Flood protection: burst-then-throttle.
  // Allow kBurst messages instantly, then queue the rest.
  if (m_burstRemaining > 0) {
    --m_burstRemaining;
    sendRawImmediate(line);
    if (!m_sendTimer.isActive())
      m_sendTimer.start();
  } else {
    m_sendQueue.enqueue(line);
    if (!m_sendTimer.isActive())
      m_sendTimer.start();
  }
}

void IrcConnection::sendRawImmediate(const QString &line) {
  // One IRC message. Embedded CR/LF (or NUL) would delimit extra commands.
  const QString clean = NetSafety::sanitizeIrcLine(line);
  if (clean.isEmpty())
    return;
  QByteArray data = IrcCodec::encode(clean, m_encoding);
  data.append("\r\n");
  m_socket->write(data);
  m_socket->flush();
  qDebug() << "[IRC >]" << CredentialRedactor::redactIrcLine(clean);
}

void IrcConnection::drainSendQueue() {
  if (m_sendQueue.isEmpty()) {
    // Nothing queued — replenish burst tokens and stop the timer
    m_burstRemaining = kBurst;
    m_sendTimer.stop();
    return;
  }
  // Send one queued message
  QString line = m_sendQueue.dequeue();
  sendRawImmediate(line);
}

QPair<QString, QString> IrcConnection::stripNickPrefix(const QString &nick) {
  return IrcSupport().splitNick(nick);
}

void IrcConnection::setNickname(const QString &nick) {
  if (m_nickname != nick) {
    m_nickname = nick;
    emit nicknameChanged(nick);
  }
}

void IrcConnection::setUser(const QString &user, const QString &realname) {
  m_username = user;
  m_realname = realname;
}

void IrcConnection::setPassword(const QString &pass) { m_password = pass; }

quint16 IrcConnection::socketLocalPort() const { return m_socket->localPort(); }
quint16 IrcConnection::socketPeerPort() const { return m_socket->peerPort(); }
QHostAddress IrcConnection::socketPeerAddress() const { return m_socket->peerAddress(); }

void IrcConnection::setEncoding(const QString &charset) {
  const QString name = IrcCodec::canonicalName(charset);
  m_encoding = name.isEmpty() ? QString::fromLatin1(IrcCodec::kDefault) : name;
}

void IrcConnection::setSaslAuth(const QString &method, const QString &user,
                                const QString &pass) {
  m_saslMethod = method;
  m_saslUser = user;
  m_saslPass = pass;
}

void IrcConnection::setNickServCmd(const QString &cmd) { m_nickServCmd = cmd; }

void IrcConnection::setNickServPass(const QString &pass) {
  m_nickServPass = pass;
}

void IrcConnection::setProxy(QNetworkProxy::ProxyType type, const QString &host,
                             quint16 port, const QString &user,
                             const QString &password) {
  if (type == QNetworkProxy::NoProxy) {
    m_socket->setProxy(QNetworkProxy::NoProxy);
  } else {
    QNetworkProxy proxy(type, host, port, user, password);
    m_socket->setProxy(proxy);
  }
  qDebug() << "[IRC] Proxy set:" << static_cast<int>(type) << host << port;
}

void IrcConnection::joinChannel(const QString &channel, const QString &key) {
  if (key.isEmpty())
    sendRaw("JOIN " + channel);
  else
    sendRaw("JOIN " + channel + " " + key);
}

void IrcConnection::partChannel(const QString &channel, const QString &reason) {
  if (reason.isEmpty())
    sendRaw("PART " + channel);
  else
    sendRaw("PART " + channel + " :" + reason);
}

void IrcConnection::sendMessage(const QString &target, const QString &message) {
  // IRC line limit: 512 bytes including CRLF.  The server prepends our
  // prefix (:nick!user@host) which can be up to ~70 bytes.  Leave room:
  // 512 - 2(CRLF) - 70(prefix) - len("PRIVMSG  :") = ~430 usable bytes.
  // For safety we use 400 as the max payload per chunk.
  constexpr int kMaxPayload = 400;
  QByteArray targetUtf8 = target.toUtf8();
  int overhead = QByteArray("PRIVMSG  :").size() + targetUtf8.size();
  int maxMsg = kMaxPayload - overhead;
  if (maxMsg < 50) maxMsg = 50;  // safety floor

  QByteArray msgUtf8 = message.toUtf8();
  if (msgUtf8.size() <= maxMsg) {
    sendRaw(QString("PRIVMSG %1 :%2").arg(target, message));
    return;
  }

  // Split at UTF-8 safe boundaries
  int pos = 0;
  while (pos < msgUtf8.size()) {
    int end = qMin(pos + maxMsg, (int)msgUtf8.size());
    // Don't split in the middle of a multi-byte UTF-8 sequence
    while (end > pos && end < msgUtf8.size() &&
           (msgUtf8[end] & 0xC0) == 0x80)
      --end;
    if (end == pos) end = pos + maxMsg; // pathological: force advance
    QByteArray chunk = msgUtf8.mid(pos, end - pos);
    sendRaw(QString("PRIVMSG %1 :%2").arg(target, QString::fromUtf8(chunk)));
    pos = end;
  }
}

void IrcConnection::sendNotice(const QString &target, const QString &notice) {
  sendRaw(QString("NOTICE %1 :%2").arg(target, notice));
}

void IrcConnection::changeNick(const QString &newNick) {
  sendRaw("NICK " + newNick);
}

void IrcConnection::setAway(const QString &reason) {
  sendRaw("AWAY :" + reason);
}

void IrcConnection::setBack() { sendRaw("AWAY"); }

void IrcConnection::sendCtcp(const QString &target, const QString &command,
                             const QString &args) {
  QString msg = "\x01" + command;
  if (!args.isEmpty())
    msg += " " + args;
  msg += "\x01";
  sendMessage(target, msg);
}

void IrcConnection::sendPing(const QString &token) {
  // Bypass the flood queue so lag measurement doesn't include queue latency
  if (m_socket->state() == QAbstractSocket::ConnectedState)
    sendRawImmediate("PING :" + token);
}

void IrcConnection::who(const QString &mask) { sendRaw("WHO " + mask); }

void IrcConnection::whois(const QString &nick) { sendRaw("WHOIS " + nick); }

// ── Slots ──

void IrcConnection::onReadyRead() {
  m_readBuffer += m_socket->readAll();

  // Process complete lines (terminated by \r\n or \n)
  while (true) {
    int idx = m_readBuffer.indexOf('\n');
    if (idx < 0)
      break;
    QByteArray rawLine = m_readBuffer.left(idx);
    m_readBuffer = m_readBuffer.mid(idx + 1);
    // strip trailing \r
    if (rawLine.endsWith('\r'))
      rawLine.chop(1);
    QString line = IrcCodec::decode(rawLine, m_encoding);
    if (!line.isEmpty())
      processLine(line);
  }

  // Guard against memory flood if buffer grows without newlines
  if (m_readBuffer.size() > 65536) {
    qWarning() << "[IRC] Read buffer exceeded 64KB without newline, discarding corrupted data";
    m_readBuffer.clear();
  }
}

void IrcConnection::onSocketConnected() {
  m_connectTimeoutTimer.stop();
  m_connectPending = false;
  m_disconnectNotified = false;
  m_socketReady = true;
  qDebug() << "[IRC] Socket connected to" << m_host;
  emit socketConnected();
  sendRegistration();
}

void IrcConnection::onDisconnectedSlot() {
  m_connectTimeoutTimer.stop();
  m_connectPending = false;
  m_socketReady = false;
  m_regTimeoutTimer.stop();
  bool wasRegistered = m_registered;
  m_registered = false;
  if (wasRegistered)
    emit connectionStateChanged(false);
  notifyDisconnected();
  qDebug() << "[IRC] Disconnected from" << m_host;
}

// Emit disconnectedFromServer() at most once per connection attempt, whichever
// of disconnected(), errorOccurred() or the connect timeout gets there first,
// so the manager schedules exactly one reconnect.
void IrcConnection::notifyDisconnected() {
  if (m_disconnectNotified)
    return;
  m_disconnectNotified = true;
  emit disconnectedFromServer();
}

void IrcConnection::onSocketError(QAbstractSocket::SocketError err) {
  // Only failures before the connection was established matter here. Errors
  // on an established connection are followed by disconnected(). TLS
  // handshake failures are reported by onSslErrors() and also end in
  // disconnected().
  if (!m_connectPending || m_socketReady)
    return;
  if (err == QAbstractSocket::SslHandshakeFailedError ||
      err == QAbstractSocket::SslInternalError ||
      err == QAbstractSocket::SslInvalidUserDataError)
    return;
  if (m_socket->state() != QAbstractSocket::UnconnectedState)
    return;
  m_connectPending = false;
  m_connectTimeoutTimer.stop();
  m_regTimeoutTimer.stop();
  emit errorOccurred(tr("Connection to %1 failed: %2")
                         .arg(m_host, m_socket->errorString()));
  notifyDisconnected();
}

void IrcConnection::setAllowSelfSignedCerts(bool allow) {
  m_allowSelfSignedCerts = allow;
}

void IrcConnection::setClientCertificateFiles(const QString &certPath,
                                             const QString &keyPath) {
  m_clientCertPath = certPath;
  m_clientKeyPath = keyPath;
}

void IrcConnection::handleConnectTimeout() {
  if (!m_connectPending || m_socketReady || m_registered)
    return;
  m_connectPending = false;
  emit errorOccurred(tr("Connection to %1 timed out").arg(m_host));
  m_socket->abort();
  // abort() on a socket that never connected may not emit disconnected().
  notifyDisconnected();
}

ClientCertMaterial loadClientCertificate(const QString &certPath,
                                         const QString &keyPath) {
  ClientCertMaterial out;
  if (certPath.isEmpty() && keyPath.isEmpty())
    return out;
  out.requested = true;
  if (certPath.isEmpty() || keyPath.isEmpty()) {
    out.error = QStringLiteral(
        "Client certificate and private key must both be set");
    return out;
  }

  QFile certFile(certPath);
  if (!certFile.open(QIODevice::ReadOnly)) {
    out.error = QStringLiteral("Cannot read client certificate: %1").arg(certPath);
    return out;
  }
  const QList<QSslCertificate> chain =
      QSslCertificate::fromData(certFile.readAll(), QSsl::Pem);
  if (chain.isEmpty() || chain.first().isNull()) {
    out.error = QStringLiteral("Client certificate is not a valid PEM file");
    return out;
  }

  QFile keyFile(keyPath);
  if (!keyFile.open(QIODevice::ReadOnly)) {
    out.error = QStringLiteral("Cannot read client private key: %1").arg(keyPath);
    return out;
  }
  const QByteArray keyPem = keyFile.readAll();
  const QSsl::KeyAlgorithm algorithms[] = {QSsl::Rsa, QSsl::Ec, QSsl::Dsa,
                                           QSsl::Dh};
  QSslKey key;
  for (QSsl::KeyAlgorithm alg : algorithms) {
    QSslKey candidate(keyPem, alg, QSsl::Pem);
    if (!candidate.isNull()) {
      key = candidate;
      break;
    }
  }
  if (key.isNull()) {
    out.error = QStringLiteral(
        "Client private key is not a readable unencrypted PEM key");
    return out;
  }
  out.chain = chain;
  out.key = key;
  return out;
}

bool IrcConnection::applyClientCertificate() {
  m_socket->setLocalCertificate(QSslCertificate());
  m_socket->setPrivateKey(QSslKey());
  const ClientCertMaterial material =
      loadClientCertificate(m_clientCertPath, m_clientKeyPath);
  if (!material.error.isEmpty()) {
    emit errorOccurred(material.error);
    return false;
  }
  if (!material.requested)
    return true;
  m_socket->setLocalCertificateChain(material.chain);
  m_socket->setPrivateKey(material.key);
  return true;
}

void IrcConnection::onSslErrors(const QList<QSslError> &errors) {
  if (errors.isEmpty())
    return;

  // Secure default: fail on any TLS error.
  if (!m_allowSelfSignedCerts) {
    emit errorOccurred(tr("SSL error: %1").arg(errors.first().errorString()));
    m_socket->abort();
    return;
  }

  // The preference covers self-signed certs, hostname mismatches, and
  // untrusted issuer chains. Expired certs and other hard failures still abort.
  // ignoreSslErrors(list) ignores only those entries; anything else fails the handshake.
  QList<QSslError> ignorable;
  QStringList blocked;
  for (const QSslError &e : errors) {
    if (NetSafety::isIgnorableTlsError(e.error()))
      ignorable.append(e);
    else
      blocked.append(e.errorString());
  }
  if (!blocked.isEmpty()) {
    qWarning() << "[IRC] Refusing TLS connection; error not covered by "
                  "accept-self-signed:"
               << blocked;
    emit errorOccurred(tr("SSL error: %1").arg(blocked.join(QStringLiteral("; "))));
    m_socket->abort();
    return;
  }
  for (const QSslError &e : ignorable)
    qDebug() << "[IRC] Ignoring self-signed/untrusted TLS error:" << e.errorString();
  m_socket->ignoreSslErrors(ignorable);
}

// ── IRC Protocol ──

QStringList IrcConnection::enabledCaps() const {
  QStringList caps(m_enabledCaps.cbegin(), m_enabledCaps.cend());
  caps.sort();
  return caps;
}

void IrcConnection::setAccount(const QString &nick, const QString &account) {
  const QString key = m_support.fold(nick);
  const QString acct = account == QLatin1String("*") ? QString() : account;
  if (m_accounts.value(key) == acct && (acct.isEmpty() || m_accounts.contains(key)))
    return;
  if (acct.isEmpty())
    m_accounts.remove(key);
  else
    m_accounts.insert(key, acct);
  emit accountChanged(nick, acct);
}

// WHO flags start with H (here) or G (gone). WHO carries no away message,
// so a user only known to be away from WHO has an empty message.
void IrcConnection::setAwayFromWho(const QString &nick, bool away) {
  const QString key = m_support.fold(nick);
  if (away && !m_away.contains(key)) {
    m_away.insert(key, QString());
    emit awayChanged(nick, true, QString());
  } else if (!away && m_away.remove(key)) {
    emit awayChanged(nick, false, QString());
  }
}

void IrcConnection::clearUserState() {
  m_accounts.clear();
  m_away.clear();
}

// ── SASL SCRAM-SHA-256 ──
// AUTHENTICATE payloads arrive base64 in chunks of 400; a shorter chunk (or
// "+" after an exact multiple of 400) ends the message.
void IrcConnection::handleScramAuthenticate(const QString &data) {
  const QByteArray chunk = data.toLatin1();
  if (chunk.size() == 400) {
    m_saslInbound += chunk;
    if (m_saslInbound.size() > 16384)
      abortSasl(tr("server message too long"));
    return;
  }
  if (chunk != "+")
    m_saslInbound += chunk;
  const QByteArray payload = QByteArray::fromBase64(m_saslInbound);
  m_saslInbound.clear();

  auto sendPayload = [this](const QByteArray &raw) {
    for (const QString &line : saslAuthenticateCommands(raw.toBase64()))
      sendRawImmediate(line);
  };

  switch (m_scramStep) {
  case 0: // server is ready: client-first
    m_scram = std::make_unique<ScramSha256>(m_saslUser, m_saslPass);
    m_saslPass.fill('\0');
    m_saslPass.clear();
    m_saslUser.fill('\0');
    m_saslUser.clear();
    sendPayload(m_scram->clientFirst());
    m_scramStep = 1;
    break;
  case 1: { // server-first: client-final with the proof
    QByteArray clientFinal;
    if (!m_scram || !m_scram->handleServerFirst(payload, &clientFinal)) {
      abortSasl(m_scram ? m_scram->error() : tr("unexpected message"));
      return;
    }
    sendPayload(clientFinal);
    m_scramStep = 2;
    break;
  }
  case 2: // server-final: check the server's signature
    if (!m_scram || !m_scram->verifyServerFinal(payload)) {
      abortSasl(m_scram ? m_scram->error() : tr("unexpected message"));
      return;
    }
    sendRawImmediate("AUTHENTICATE +");
    m_scramStep = 3;
    break;
  default:
    break;
  }
}

void IrcConnection::abortSasl(const QString &why) {
  qWarning() << "[IRC] SASL aborted:" << why;
  emit errorOccurred(tr("SASL SCRAM-SHA-256 failed: %1").arg(why));
  sendRawImmediate("AUTHENTICATE *"); // the server answers 906, then CAP END
  m_saslInbound.clear();
  m_scramStep = 3;
}

void IrcConnection::sendRegistration() {
  // A new connection negotiates its capabilities from scratch.
  m_scram.reset();
  m_scramStep = 0;
  m_saslInbound.clear();
  m_enabledCaps.clear();
  m_pendingCapLs.clear();
  clearUserState();

  // Watchdog: if CAP/SASL negotiation stalls, force CAP END (see ctor)
  m_regTimeoutTimer.start();

  // Registration messages bypass the flood queue — they must go immediately
  // or the server will time us out.
  sendRawImmediate("CAP LS 302");

  if (!m_password.isEmpty()) {
    // Colon-framed so passwords containing spaces survive as one parameter
    sendRawImmediate("PASS :" + m_password);
    m_password.fill('\0');
    m_password.clear();
  }

  sendRawImmediate("NICK " + m_nickname);
  sendRawImmediate("USER " + m_username + " 0 * :" + m_realname);
}

QString IrcConnection::nickFromPrefix(const QString &prefix) {
  int bang = prefix.indexOf('!');
  return (bang > 0) ? prefix.left(bang) : prefix;
}

void IrcConnection::processLine(const QString &line) {
  m_eatCurrentLine = false;
  m_serverTime = {};
  m_lastTags.clear();

  // Parse tags before emitting so slots can read server-time for this line.
  // The signal still carries the original line, tags included.
  QString rest = line;
  if (rest.startsWith('@')) {
    int sp = rest.indexOf(' ');
    if (sp > 0) {
      m_lastTags = parseTags(rest.mid(1, sp - 1));
      rest = rest.mid(sp + 1).trimmed();
      m_serverTime = parseServerTime(m_lastTags.value(QStringLiteral("time")));
    }
  }
  // Drop the timestamp once every slot queued by this line has run. A later
  // local message must not inherit it. QObject-context singleShot is
  // cancelled if this connection is destroyed first.
  const auto clearTime = qScopeGuard([this] {
    QTimer::singleShot(0, this, [this] { m_serverTime = {}; });
  });
  Q_UNUSED(clearTime);

  emit rawLineReceived(line);
  qDebug() << "[IRC <]" << CredentialRedactor::redactIrcLine(line);
  if (m_eatCurrentLine) {
    m_eatCurrentLine = false;
    return;
  }
  if (!m_lastTags.isEmpty())
    emit taggedMessageReceived(m_lastTags);

  // PING/PONG (no prefix)
  if (rest.startsWith("PING ")) {
    sendRawImmediate("PONG " + rest.mid(5));  // PONG must not be queued
    return;
  }

  // Parse: [:prefix] command [params...] [:trailing]
  QString prefix, command, trailing;
  QStringList params;

  if (rest.startsWith(':')) {
    int sp = rest.indexOf(' ');
    if (sp < 0)
      return;
    prefix = rest.mid(1, sp - 1);
    rest = rest.mid(sp + 1);
  }

  // Find trailing
  int colonIdx = rest.indexOf(" :");
  if (colonIdx >= 0) {
    trailing = rest.mid(colonIdx + 2);
    rest = rest.left(colonIdx);
  }

  QStringList tokens = rest.split(' ', Qt::SkipEmptyParts);
  if (tokens.isEmpty())
    return;
  command = tokens.takeFirst().toUpper();
  params = tokens;
  if (!trailing.isNull())
    params.append(trailing);

  // ── Handle by command ──

  // CAP negotiation
  if (command == "CAP") {
    // params: [nick] [subcommand] ... [trailing]
    QString sub = (params.size() >= 2) ? params[1].toUpper() : "";
    if (sub == "LS") {
      // Multi-line CAP LS: if the second param (after nick) is "*", more
      // lines follow.  Accumulate until the final line (no "*").
      bool more = (params.size() >= 3 && params[2] == "*");
      QString capList = params.last();

      if (more) {
        // Continuation line — accumulate caps
        if (!m_pendingCapLs.isEmpty())
          m_pendingCapLs += " ";
        m_pendingCapLs += capList;
        return;  // wait for more lines
      }

      // Final line (or single-line LS)
      if (!m_pendingCapLs.isEmpty()) {
        capList = m_pendingCapLs + " " + capList;
        m_pendingCapLs.clear();
      }

      // Cap names, without CAP 302 values ("sasl=PLAIN,EXTERNAL" -> "sasl")
      QSet<QString> offered;
      for (const QString &tok : capList.split(' ', Qt::SkipEmptyParts))
        offered.insert(tok.section('=', 0, 0).toLower());
      bool serverHasSasl = offered.contains("sasl");
      bool wantSasl = !m_saslMethod.isEmpty() && m_saslMethod != "None";

      // Build list of IRCv3 capabilities to request
      static const char *const kWanted[] = {
          "server-time",
          "multi-prefix",         // NAMES includes all mode prefixes
          "znc.in/self-message",  // ZNC relays lines we send from other clients
          "echo-message",         // the server echoes what we send
          "account-notify",       // ACCOUNT when a user logs in or out
          "extended-join",        // JOIN carries the account and realname
          "away-notify",          // AWAY when a user goes away or comes back
      };
      QStringList capsToReq;
      for (const char *cap : kWanted)
        if (offered.contains(QLatin1String(cap)))
          capsToReq << QLatin1String(cap);
      if (serverHasSasl && wantSasl)
        capsToReq << "sasl";

      if (!capsToReq.isEmpty()) {
        if (capsToReq.contains("sasl"))
          m_saslInProgress = true;
        sendRawImmediate("CAP REQ :" + capsToReq.join(' '));
        qDebug() << "[IRC] Requesting capabilities:" << capsToReq;
      } else {
        sendRawImmediate("CAP END");
      }
    } else if (sub == "ACK") {
      QString acked = params.last();
      bool ackedSasl = false;
      for (const QString &tok : acked.split(' ', Qt::SkipEmptyParts)) {
        const QString cap = tok.section('=', 0, 0).toLower();
        if (cap.startsWith('-')) {
          m_enabledCaps.remove(cap.mid(1));
        } else {
          m_enabledCaps.insert(cap);
          if (cap == QLatin1String("sasl"))
            ackedSasl = true;
        }
      }
      if (ackedSasl) {
        // Start SASL authentication
        if (m_saslMethod == "PLAIN") {
          sendRawImmediate("AUTHENTICATE PLAIN");
        } else if (m_saslMethod == "EXTERNAL") {
          sendRawImmediate("AUTHENTICATE EXTERNAL");
        } else if (m_saslMethod == "SCRAM-SHA-256") {
          m_scram.reset();
          m_scramStep = 0;
          m_saslInbound.clear();
          sendRawImmediate("AUTHENTICATE SCRAM-SHA-256");
        } else {
          // Unsupported method, just end
          qDebug() << "[IRC] Unsupported SASL method:" << m_saslMethod;
          m_saslInProgress = false;
          sendRawImmediate("CAP END");
        }
      } else {
        sendRawImmediate("CAP END");
      }
    } else if (sub == "NAK") {
      m_saslInProgress = false;
      sendRawImmediate("CAP END");
    }
    return;
  }

  // AUTHENTICATE challenge
  if (command == "AUTHENTICATE") {
    if (m_saslMethod == "SCRAM-SHA-256") {
      handleScramAuthenticate(params.value(0));
      return;
    }
    if (params.size() >= 1 && params[0] == "+") {
      if (m_saslMethod == "PLAIN") {
        // SASL PLAIN: base64(authzid \0 authcid \0 password)
        // Responses longer than 400 bytes are split per the IRCv3 SASL spec.
        QString authStr =
            m_saslUser + QChar('\0') + m_saslUser + QChar('\0') + m_saslPass;
        QByteArray encoded = authStr.toUtf8().toBase64();
        const QStringList lines = saslAuthenticateCommands(encoded);
        for (const QString &line : lines)
          sendRawImmediate(line);
        qDebug() << "[IRC] Sent SASL PLAIN response in" << lines.size()
                 << "AUTHENTICATE line(s)";
        // Zero credentials from memory immediately after use
        m_saslPass.fill('\0');
        m_saslPass.clear();
        m_saslUser.fill('\0');
        m_saslUser.clear();
      } else if (m_saslMethod == "EXTERNAL") {
        sendRawImmediate("AUTHENTICATE +");
        qDebug() << "[IRC] Sent SASL EXTERNAL (empty)";
      }
    }
    return;
  }

  // Numeric replies
  bool isNumeric = false;
  int numeric = command.toInt(&isNumeric);

  if (isNumeric) {
    // Strip the first param (our nick) for the signal
    QStringList numParams = params;
    if (!numParams.isEmpty())
      numParams.removeFirst(); // remove our nick
    QString numTrailing = numParams.isEmpty() ? QString() : numParams.last();

    // RPL_ISUPPORT (005) before listeners, so mode and identity handlers
    // on this same delivery already see PREFIX / CHANTYPES / CASEMAPPING.
    if (numeric == 5)
      m_support.apply005(numParams);

    // WHO replies tell us who is away (and, with WHOX, their account).
    // RPL_WHOREPLY 352: <channel> <user> <host> <server> <nick> <flags> :<hops> <realname>
    if (numeric == 352 && numParams.size() >= 6) {
      setAwayFromWho(numParams[4], numParams[5].startsWith('G'));
    }
    // RPL_WHOSPCRPL 354 for our "%tcnuhfa,152":
    // <token> <channel> <user> <host> <nick> <flags> <account>
    else if (numeric == 354 && numParams.size() >= 7 &&
             numParams[0] == QLatin1String(kWhoxToken)) {
      setAwayFromWho(numParams[4], numParams[5].startsWith('G'));
      setAccount(numParams[4], numParams[6] == QLatin1String("0") ? QString() : numParams[6]);
    }

    emit numericReceived(numeric, numParams, numTrailing);

    // RPL_WELCOME (001) — registration complete
    if (numeric == 1) {
      m_regTimeoutTimer.stop();
      m_registered = true;
      m_saslInProgress = false;
      m_nickRetries = 0;
      // Update our nick from the server's response (params[0] is our actual
      // nick)
      if (!params.isEmpty()) {
        QString actualNick = params.first();
        if (actualNick != m_nickname) {
          m_nickname = actualNick;
          emit nicknameChanged(m_nickname);
        }
      }
      emit registered();
      emit connectionStateChanged(true);
      qDebug() << "[IRC] Registered as" << m_nickname << "on" << m_host;

      // Auto-identify via NickServ if configured
      if (!m_nickServPass.isEmpty()) {
        QString cmd = m_nickServCmd;
        if (cmd.isEmpty())
          cmd = "/msg NickServ IDENTIFY %p";
        cmd.replace("%p", m_nickServPass);
        cmd.replace("%n", m_nickname);
        // Parse and send the command
        if (cmd.startsWith("/msg ", Qt::CaseInsensitive)) {
          QString rest = cmd.mid(5).trimmed();
          QString target = rest.section(' ', 0, 0);
          QString msg = rest.section(' ', 1);
          if (!target.isEmpty() && !msg.isEmpty())
            sendMessage(target, msg);
        } else if (cmd.startsWith("/nickserv ", Qt::CaseInsensitive)) {
          QString msg = cmd.mid(10).trimmed();
          if (!msg.isEmpty())
            sendMessage("NickServ", msg);
        } else if (cmd.startsWith("/")) {
          sendRaw(cmd.mid(1));
        }
        // Zero NickServ password from memory immediately after use
        m_nickServPass.fill('\0');
        m_nickServPass.clear();
        qDebug() << "[IRC] Sent NickServ auto-identify for" << m_nickname;
      }
    }
    // RPL_SASLSUCCESS (903)
    else if (numeric == 903) {
      m_saslInProgress = false;
      qDebug() << "[IRC] SASL authentication successful";
      if (m_saslMethod == "SCRAM-SHA-256" && !(m_scram && m_scram->serverVerified()))
        emit errorOccurred(tr("SASL SCRAM-SHA-256: the server reported success without "
                              "proving it knows your password"));
      m_scram.reset();
      sendRawImmediate("CAP END");
    }
    // ERR_SASLFAIL (904), ERR_SASLTOOLONG (905), ERR_SASLABORTED (906),
    // ERR_SASLALREADY (907)
    else if (numeric == 904 || numeric == 905 || numeric == 906 ||
             numeric == 907) {
      m_saslInProgress = false;
      qDebug() << "[IRC] SASL authentication failed (" << numeric << ")";
      emit errorOccurred("SASL authentication failed (" +
                         QString::number(numeric) + "): " + numTrailing);
      sendRawImmediate("CAP END");
    }
    // RPL_TOPIC (332)
    else if (numeric == 332 && numParams.size() >= 2) {
      emit topicReceived(numParams[0], numParams[1]);
    }
    // RPL_TOPICWHOTIME (333)
    else if (numeric == 333 && numParams.size() >= 3) {
      emit topicWhoTimeReceived(numParams[0], numParams[1], numParams[2]);
    }
    // RPL_NAMREPLY (353)
    else if (numeric == 353) {
      // params after strip: [=/*/@] #channel :names
      // numParams might be: ["=", "#channel", "nick1 nick2 ..."]
      // or: ["#channel", "nick1 nick2 ..."]
      QString channel;
      QString namesList;
      if (numParams.size() >= 3) {
        channel = numParams[1];
        namesList = numParams[2];
      } else if (numParams.size() >= 2) {
        channel = numParams[0];
        namesList = numParams[1];
      }
      if (!channel.isEmpty()) {
        QStringList names = namesList.split(' ', Qt::SkipEmptyParts);
        // If this is the first 353 for a new names sequence, start fresh.
        const QString key = m_support.fold(channel);
        if (!m_namesStarted.contains(key)) {
          m_channelNames[key] = QStringList();
          m_namesStarted.insert(key);
        }
        m_channelNames[key] += names;
      }
    }
    // RPL_ENDOFNAMES (366)
    else if (numeric == 366) {
      QString channel = numParams.isEmpty() ? "" : numParams[0];
      const QString key = m_support.fold(channel);
      if (m_channelNames.contains(key)) {
        emit namesReceived(channel, m_channelNames[key]);
        m_channelNames.remove(key);
        m_namesStarted.remove(key);
      }
    }
    // ERR_NICKNAMEINUSE (433)
    else if (numeric == 433) {
      static const int kMaxNickRetries = 3;
      if (m_registered) {
        // A manual /nick collided — the server keeps our current nick, so
        // don't mutate m_nickname or auto-retry; just surface the error.
        emit errorOccurred(tr("Nickname is already in use."));
      } else if (m_nickRetries < kMaxNickRetries) {
        ++m_nickRetries;
        m_nickname += "_";
        sendRaw("NICK " + m_nickname);
        emit nicknameChanged(m_nickname);
      } else {
        emit errorOccurred(
            tr("Nickname in use and all alternatives exhausted. "
               "Please choose a different nickname."));
      }
    }
    return;
  }

  // ── Named commands ──

  if (command == "PRIVMSG") {
    if (params.size() < 2)
      return;
    QString target = params[0];
    QString msg = params[1];
    // Check for CTCP
    if (msg.startsWith('\x01') && msg.endsWith('\x01')) {
      QString ctcp = msg.mid(1, msg.length() - 2);
      int sp = ctcp.indexOf(' ');
      QString ctcpCmd = (sp >= 0) ? ctcp.left(sp).toUpper() : ctcp.toUpper();
      QString ctcpArgs = (sp >= 0) ? ctcp.mid(sp + 1) : "";
      // Auto-reply to common CTCPs
      QString nick = nickFromPrefix(prefix);
      const bool autoReplyCmd = ctcpCmd == "VERSION" || ctcpCmd == "PING" ||
                                ctcpCmd == "TIME";
      if (m_support.same(nick, m_nickname)) {
        // Relayed copy of a CTCP we sent from another client: never auto-reply.
      } else if (autoReplyCmd && m_ctcpReplyPolicy &&
                 !m_ctcpReplyPolicy(prefix, ctcpCmd)) {
        // Suppressed by the user's settings or an ignore: no reply at all.
      } else if (ctcpCmd == "VERSION") {
        sendRaw("NOTICE " + nick +
                " :\x01VERSION NUchat " NUCHAT_VERSION " (Qt6)\x01");
      } else if (ctcpCmd == "PING") {
        sendRaw("NOTICE " + nick + " :\x01PING " + ctcpArgs + "\x01");
      } else if (ctcpCmd == "TIME") {
        sendRaw("NOTICE " + nick + " :\x01TIME " +
                QDateTime::currentDateTime().toString() + "\x01");
      }
      emit ctcpReceived(prefix, target, ctcpCmd, ctcpArgs);
      return;
    }
    emit privmsgReceived(prefix, target, msg);
  } else if (command == "NOTICE") {
    if (params.size() < 2)
      return;
    emit noticeReceived(prefix, params[0], params[1]);
  } else if (command == "INVITE") {
    if (params.size() >= 2)
      emit inviteReceived(prefix, params[0], params[1]);
  } else if (command == "JOIN") {
    QString channel = params.isEmpty() ? "" : params[0];
    // extended-join: JOIN <channel> <account|*> :<realname>
    if (params.size() >= 3 && m_enabledCaps.contains("extended-join"))
      setAccount(nickFromPrefix(prefix), params[1]);
    emit joinReceived(prefix, channel);
    // If it's us joining, init names list
    if (m_support.same(nickFromPrefix(prefix), m_nickname)) {
      const QString key = m_support.fold(channel);
      m_channelNames[key] = QStringList();
      m_namesStarted.remove(key);  // allow fresh tracking on next 353
    }
  } else if (command == "PART") {
    QString channel = params.isEmpty() ? "" : params[0];
    QString reason = (params.size() >= 2) ? params[1] : "";
    emit partReceived(prefix, channel, reason);
  } else if (command == "QUIT") {
    QString reason = params.isEmpty() ? "" : params[0];
    emit quitReceived(prefix, reason);
    const QString key = m_support.fold(nickFromPrefix(prefix));
    m_accounts.remove(key);
    m_away.remove(key);
  } else if (command == "ACCOUNT") {
    // account-notify: ACCOUNT <account|*>
    if (!params.isEmpty())
      setAccount(nickFromPrefix(prefix), params[0]);
  } else if (command == "AWAY") {
    // away-notify: AWAY :<message> when going away, bare AWAY when back
    const QString nick = nickFromPrefix(prefix);
    const QString key = m_support.fold(nick);
    const QString message = params.isEmpty() ? QString() : params[0];
    if (message.isEmpty()) {
      if (m_away.remove(key))
        emit awayChanged(nick, false, QString());
    } else if (!m_away.contains(key) || m_away.value(key) != message) {
      m_away.insert(key, message);
      emit awayChanged(nick, true, message);
    }
  } else if (command == "KICK") {
    if (params.size() < 2)
      return;
    QString channel = params[0];
    QString kicked = params[1];
    QString reason = (params.size() >= 3) ? params[2] : "";
    emit kickReceived(prefix, channel, kicked, reason);
  } else if (command == "NICK") {
    QString newNick = params.isEmpty() ? "" : params[0];
    QString oldNick = nickFromPrefix(prefix);
    if (m_support.same(oldNick, m_nickname)) {
      m_nickname = newNick;
      emit nicknameChanged(m_nickname);
    }
    // Account and away state follow the nick.
    const QString oldKey = m_support.fold(oldNick), newKey = m_support.fold(newNick);
    if (oldKey != newKey) {
      if (m_accounts.contains(oldKey))
        m_accounts.insert(newKey, m_accounts.take(oldKey));
      else
        m_accounts.remove(newKey);
      if (m_away.contains(oldKey))
        m_away.insert(newKey, m_away.take(oldKey));
      else
        m_away.remove(newKey);
    }
    emit nickChanged(oldNick, newNick);
  } else if (command == "TOPIC") {
    if (params.size() >= 2)
      emit topicReceived(params[0], params[1]);
  } else if (command == "MODE") {
    if (params.size() >= 2) {
      QString target = params[0];
      QString modeStr = params[1];
      QStringList modeParams = params.mid(2);
      emit modeReceived(prefix, target, modeStr, modeParams);
    }
  } else if (command == "ERROR") {
    emit errorOccurred(params.isEmpty() ? "Unknown error" : params.join(" "));
  }
}

// ── IRCv3 message-tags parser ──
// Parse "tag1=val;tag2;tag3=escaped\\svalue" into QMap
QMap<QString, QString> IrcConnection::parseTags(const QString &tagStr) {
  QMap<QString, QString> tags;
  const auto parts = tagStr.split(';', Qt::SkipEmptyParts);
  for (const QString &part : parts) {
    int eq = part.indexOf('=');
    if (eq >= 0) {
      QString key = part.left(eq);
      QString val = part.mid(eq + 1);
      // IRCv3 tag value unescaping: \: = ; \s = space \\ = \ \r \n
      // Must be a single left-to-right pass — sequential replace() would
      // decode the escaped backslash in "\\s" and then re-interpret it.
      QString out;
      out.reserve(val.size());
      for (int i = 0; i < val.size(); ++i) {
        QChar c = val.at(i);
        if (c != QLatin1Char('\\')) {
          out += c;
          continue;
        }
        if (i + 1 >= val.size())
          break; // lone trailing backslash: no output character (per spec)
        QChar n = val.at(++i);
        if (n == QLatin1Char(':'))
          out += QLatin1Char(';');
        else if (n == QLatin1Char('s'))
          out += QLatin1Char(' ');
        else if (n == QLatin1Char('r'))
          out += QLatin1Char('\r');
        else if (n == QLatin1Char('n'))
          out += QLatin1Char('\n');
        else if (n == QLatin1Char('\\'))
          out += QLatin1Char('\\');
        else
          out += n; // invalid escape: drop the backslash, keep the character
      }
      tags[key] = out;
    } else {
      tags[part] = QString();  // boolean tag (no value)
    }
  }
  return tags;
}
