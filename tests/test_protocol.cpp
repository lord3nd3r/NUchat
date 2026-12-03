#include <QtTest>
#include "DccManager.h"
#include "IRCConnectionManager.h"
#include "IrcConnection.h"
#include "IrcIdentity.h"
#include "SaslScram.h"
#include "IrcCodec.h"
#include "MessageModel.h"
#include "ServerChannelModel.h"
#include "SpellDict.h"
#include <QDir>
#include <QFile>
#include <QHostAddress>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QCryptographicHash>
#include <QMessageAuthenticationCode>
#include <QPasswordDigestor>
#include <QTemporaryDir>

class IrcConnectionTestable : public IrcConnection {
public:
  using IrcConnection::IrcConnection;
  void feedLine(const QString &line) { processLine(line); }
  void forceConnectTimeout() { handleConnectTimeout(); }
  void armConnect() {
    m_connectPending = true;
    m_socketReady = false;
    m_host = QStringLiteral("irc.example");
  }
};

class TestProtocol : public QObject {
  Q_OBJECT

private slots:
  void init() { IrcNetworkRegistry::clear(); }

  void testCaseMappingRfc1459() {
    QCOMPARE(ircCaseMappingFromToken(QStringLiteral("rfc1459")),
             IrcCaseMapping::Rfc1459);
    QCOMPARE(ircCaseMappingFromToken(QStringLiteral("strict-rfc1459")),
             IrcCaseMapping::StrictRfc1459);
    QCOMPARE(ircCaseMappingFromToken(QStringLiteral("ascii")),
             IrcCaseMapping::Ascii);
    QCOMPARE(ircCaseMappingFromToken(QStringLiteral("unknown")),
             IrcCaseMapping::Rfc1459);

    QVERIFY(ircEquals(QStringLiteral("Nick^"), QStringLiteral("nick~"),
                      IrcCaseMapping::Rfc1459));
    QVERIFY(ircEquals(QStringLiteral("#Chan["), QStringLiteral("#chan{"),
                      IrcCaseMapping::Rfc1459));
    QVERIFY(!ircEquals(QStringLiteral("Nick^"), QStringLiteral("nick~"),
                       IrcCaseMapping::StrictRfc1459));
    QVERIFY(ircEquals(QStringLiteral("#Chan["), QStringLiteral("#chan{"),
                      IrcCaseMapping::StrictRfc1459));
    QVERIFY(!ircEquals(QStringLiteral("Nick^"), QStringLiteral("nick~"),
                       IrcCaseMapping::Ascii));
    QVERIFY(!ircEquals(QStringLiteral("#Chan["), QStringLiteral("#chan{"),
                       IrcCaseMapping::Ascii));
    QVERIFY(ircEquals(QStringLiteral("Alice"), QStringLiteral("alice"),
                      IrcCaseMapping::Ascii));
  }

  void testIsupportTokens() {
    IrcSupport support;
    support.apply005(QStringList()
                     << QStringLiteral("PREFIX=(ov)@+")
                     << QStringLiteral("CHANTYPES=#&+")
                     << QStringLiteral("CHANMODES=beI,k,l,imnpst")
                     << QStringLiteral("CASEMAPPING=ascii")
                     << QStringLiteral("are supported by this server"));
    QCOMPARE(support.prefixModes(), QStringLiteral("ov"));
    QCOMPARE(support.prefixSymbols(), QStringLiteral("@+"));
    QCOMPARE(support.prefixForMode(QLatin1Char('o')), QLatin1Char('@'));
    QCOMPARE(support.prefixForMode(QLatin1Char('v')), QLatin1Char('+'));
    QVERIFY(support.prefixForMode(QLatin1Char('q')).isNull());
    QVERIFY(support.isChannel(QStringLiteral("+chat")));
    QVERIFY(support.isChannel(QStringLiteral("#chat")));
    QVERIFY(!support.isChannel(QStringLiteral("nick")));
    QCOMPARE(support.caseMapping(), IrcCaseMapping::Ascii);
    QVERIFY(support.modeTakesParam(QLatin1Char('b'), false));
    QVERIFY(support.modeTakesParam(QLatin1Char('k'), false));
    QVERIFY(support.modeTakesParam(QLatin1Char('l'), true));
    QVERIFY(!support.modeTakesParam(QLatin1Char('l'), false));
    QVERIFY(!support.modeTakesParam(QLatin1Char('i'), true));
    const auto split = support.splitNick(QStringLiteral("@+alice"));
    QCOMPARE(split.first, QStringLiteral("@+"));
    QCOMPARE(split.second, QStringLiteral("alice"));
  }

  void testIsupportMonitorToken() {
    IrcSupport none;
    QVERIFY(!none.hasMonitor());
    IrcSupport limited;
    limited.apply005(QStringList() << QStringLiteral("MONITOR=100")
                                   << QStringLiteral("are supported by this server"));
    QVERIFY(limited.hasMonitor());
    QCOMPARE(limited.monitorLimit(), 100);
    IrcSupport unlimited;
    unlimited.apply005(QStringList() << QStringLiteral("MONITOR"));
    QVERIFY(unlimited.hasMonitor());
    QCOMPARE(unlimited.monitorLimit(), 0);
    unlimited.apply005(QStringList() << QStringLiteral("-MONITOR"));
    QVERIFY(!unlimited.hasMonitor());
  }

  void testIsupportWhoxToken() {
    IrcSupport s;
    QVERIFY(!s.hasWhox());
    s.apply005(QStringList() << QStringLiteral("WHOX") << QStringLiteral("are supported"));
    QVERIFY(s.hasWhox());
  }

  void testDefaultModesMatchPreviousHardCoding() {
    IrcSupport support;
    QVERIFY(support.isChannel(QStringLiteral("#a")));
    QVERIFY(support.isChannel(QStringLiteral("&a")));
    QVERIFY(!support.isChannel(QStringLiteral("+a")));
    QCOMPARE(support.prefixForMode(QLatin1Char('q')), QLatin1Char('~'));
    QCOMPARE(support.prefixForMode(QLatin1Char('o')), QLatin1Char('@'));
    QVERIFY(support.modeTakesParam(QLatin1Char('I'), false));
    QVERIFY(support.modeTakesParam(QLatin1Char('k'), false));
    QVERIFY(support.modeTakesParam(QLatin1Char('f'), true));
    QVERIFY(!support.modeTakesParam(QLatin1Char('f'), false));
    QVERIFY(support.modeTakesParam(QLatin1Char('j'), true));
    QVERIFY(!support.modeTakesParam(QLatin1Char('n'), true));
  }

  void testSaslChunking() {
    QCOMPARE(saslAuthenticateCommands(QByteArray()),
             QStringList() << QStringLiteral("AUTHENTICATE +"));
    const QStringList one =
        saslAuthenticateCommands(QByteArray("abc"));
    QCOMPARE(one, QStringList() << QStringLiteral("AUTHENTICATE abc"));

    const QByteArray exact(400, 'A');
    const QStringList split = saslAuthenticateCommands(exact);
    QCOMPARE(split.size(), 2);
    QCOMPARE(split.at(0).size(), QStringLiteral("AUTHENTICATE ").size() + 400);
    QCOMPARE(split.at(1), QStringLiteral("AUTHENTICATE +"));

    const QByteArray over = exact + 'B';
    const QStringList longer = saslAuthenticateCommands(over);
    QCOMPARE(longer.size(), 2);
    QVERIFY(!longer.at(1).endsWith(QLatin1Char('+')));
    QCOMPARE(longer.at(1), QStringLiteral("AUTHENTICATE B"));
  }

  void testTimerAndReconnectBounds() {
    QCOMPARE(timerIntervalMs(1.5), 1500);
    QCOMPARE(timerIntervalMs(0.0), -1);
    QCOMPARE(timerIntervalMs(-3), -1);
    QVERIFY(timerIntervalMs(1e20) < 0);
    QVERIFY(timerIntervalMs(3000000.0) < 0);

    QCOMPARE(reconnectDelayMs(10, 1), 10000);
    QCOMPARE(reconnectDelayMs(10, 2), 20000);
    QCOMPARE(reconnectDelayMs(10, 3), 40000);
    QCOMPARE(reconnectDelayMs(10, 30), 15 * 60 * 1000);
    QCOMPARE(reconnectDelayMs(2000000000, 8), 15 * 60 * 1000);
  }

  void testClassifyOutbound() {
    const OutboundLine slash = classifyOutbound(QStringLiteral("//hello"));
    QCOMPARE(int(slash.kind), int(OutboundKind::Literal));
    QCOMPARE(slash.literal, QStringLiteral("/hello"));

    const OutboundLine path = classifyOutbound(QStringLiteral("/etc/passwd"));
    QCOMPARE(int(path.kind), int(OutboundKind::Literal));
    QCOMPARE(path.literal, QStringLiteral("/etc/passwd"));

    const OutboundLine cmd = classifyOutbound(QStringLiteral("/msg Bob hi there"));
    QCOMPARE(int(cmd.kind), int(OutboundKind::Command));
    QCOMPARE(cmd.command, QStringLiteral("MSG"));
    QCOMPARE(cmd.args, QStringLiteral("Bob hi there"));

    const OutboundLine plain = classifyOutbound(QStringLiteral("hello"));
    QCOMPARE(int(plain.kind), int(OutboundKind::Literal));
    QCOMPARE(plain.literal, QStringLiteral("hello"));
  }

  void testServerTimeParse() {
    const QDateTime dt = parseServerTime(QStringLiteral("2011-10-19T16:40:51.620Z"));
    QVERIFY(dt.isValid());
    QCOMPARE(dt.toUTC().date(), QDate(2011, 10, 19));
    QCOMPARE(dt.toUTC().time().hour(), 16);
    QVERIFY(!parseServerTime(QString()).isValid());
    QVERIFY(!parseServerTime(QStringLiteral("yesterday")).isValid());
  }

  void testSpellDictionarySearch() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QFile dic(dir.filePath(QStringLiteral("en_US.dic")));
    QFile aff(dir.filePath(QStringLiteral("en_US.aff")));
    QVERIFY(dic.open(QIODevice::WriteOnly));
    QVERIFY(aff.open(QIODevice::WriteOnly));
    dic.write("1\nhello\n");
    aff.write("SET UTF-8\n");
    dic.close();
    aff.close();

    const auto found = locateHunspellDictionary(QStringLiteral("en-US"),
                                                QStringList() << dir.path());
    QCOMPARE(found.first, dic.fileName());
    QCOMPARE(found.second, aff.fileName());

    const auto missing = locateHunspellDictionary(QStringLiteral("zz_ZZ"),
                                                  QStringList() << dir.path());
    QVERIFY(missing.first.isEmpty());

    const QStringList roots = spellDictionaryRoots();
    QVERIFY(!roots.isEmpty());
#if defined(Q_OS_WIN)
    QVERIFY(roots.join(QLatin1Char('\n')).contains(QStringLiteral("hunspell")));
#elif defined(Q_OS_MAC)
    QVERIFY(roots.contains(QStringLiteral("/opt/homebrew/share/hunspell")) ||
            roots.contains(QStringLiteral("/usr/local/share/hunspell")));
#else
    QVERIFY(roots.contains(QStringLiteral("/usr/share/hunspell")));
    QVERIFY(roots.contains(QStringLiteral("/usr/share/myspell/dicts")));
#endif
  }

  void testDccAddressAndPorts() {
    const auto ephemeral = dccPortCandidates(0, 0);
    QCOMPARE(ephemeral, QList<quint16>() << 0);
    const auto range = dccPortCandidates(41000, 41002);
    QCOMPARE(range.size(), 3);
    QCOMPARE(range.at(0), quint16(41000));
    QCOMPARE(range.at(2), quint16(41002));
    QCOMPARE(dccPortCandidates(41000, 42000, 2).size(), 2);

    const auto manual = dccAdvertisedAddress(2, 1, QStringLiteral("198.51.100.10"));
    QVERIFY(manual.ok);
    QCOMPARE(manual.ipv4, QHostAddress(QStringLiteral("198.51.100.10")).toIPv4Address());
    QVERIFY(!dccAdvertisedAddress(2, 1, QStringLiteral("not-an-ip")).ok);
    QVERIFY(!dccAdvertisedAddress(2, 1, QString()).ok);
    const auto automatic = dccAdvertisedAddress(0, 0x7f000001, QString());
    QVERIFY(automatic.ok);
    QCOMPARE(automatic.ipv4, quint32(0x7f000001));
    const auto fromServer = dccAdvertisedAddress(1, 0x0a000001, QStringLiteral("1.2.3.4"));
    QVERIFY(fromServer.ok);
    QCOMPARE(fromServer.ipv4, quint32(0x0a000001));
  }

  void testDccListensInRange() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("offer.bin"));
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write("hi");
    file.close();

    DccTransfer transfer;
    transfer.startSend(path, 0, QHostAddress(QHostAddress::LocalHost), 42000, 42010);
    QCOMPARE(transfer.state, DccTransfer::Pending);
    QVERIFY(transfer.peerPort >= 42000 && transfer.peerPort <= 42010);
    transfer.cancel();
  }

  void testClientCertLoad() {
    const ClientCertMaterial none = loadClientCertificate(QString(), QString());
    QVERIFY(none.error.isEmpty());
    QVERIFY(!none.requested);

    const ClientCertMaterial half =
        loadClientCertificate(QStringLiteral("/tmp/cert.pem"), QString());
    QVERIFY(!half.error.isEmpty());

    const ClientCertMaterial missing = loadClientCertificate(
        QStringLiteral("/no/such/cert.pem"), QStringLiteral("/no/such/key.pem"));
    QVERIFY(missing.error.contains(QStringLiteral("Cannot read")));
  }

  void testConnectTimeout() {
    IrcConnectionTestable conn;
    QSignalSpy spy(&conn, &IrcConnection::errorOccurred);
    conn.armConnect();
    conn.forceConnectTimeout();
    QCOMPARE(spy.count(), 1);
    QVERIFY(spy.first().at(0).toString().contains(QStringLiteral("timed out")));
    conn.forceConnectTimeout();
    QCOMPARE(spy.count(), 1);
  }

  void testRefusedConnectEmitsDisconnectOnce() {
    // A closed localhost port is refused immediately: Qt emits errorOccurred
    // but never disconnected(), so the connection must report it itself.
    quint16 port = 0;
    {
      QTcpServer probe;
      QVERIFY(probe.listen(QHostAddress::LocalHost, 0));
      port = probe.serverPort();
    }
    IrcConnection conn;
    QSignalSpy gone(&conn, &IrcConnection::disconnectedFromServer);
    conn.connectToServer(QStringLiteral("127.0.0.1"), port, false);
    QTRY_VERIFY_WITH_TIMEOUT(gone.count() >= 1, 5000);
    QTest::qWait(200);
    // What matters is exactly one disconnect, so exactly one reconnect is
    // scheduled. Whether an error message is also emitted depends on the
    // platform's socket backend (macOS reports the refusal differently).
    QCOMPARE(gone.count(), 1);
  }

  void testLiteralSlashAndIsupportInManager() {
    IRCConnectionManager mgr;
    MessageModel model;
    ServerChannelModel tree;
    mgr.setMessageModel(&model);
    mgr.setServerChannelModel(&tree);

    auto *conn = new IrcConnectionTestable;
    conn->setNickname(QStringLiteral("Alice"));
    mgr.m_connections.append(conn);
    mgr.m_connToName.insert(conn, QStringLiteral("alpha"));
    mgr.wireConnection(conn);
    mgr.m_activeServer = QStringLiteral("alpha");
    mgr.m_activeChannel = QStringLiteral("#room");

    mgr.sendMessage(QStringLiteral("#room"), QStringLiteral("//hello"));
    QVERIFY(historyContains(mgr, QStringLiteral("#room"), QStringLiteral("<Alice> /hello")));

    mgr.sendMessage(QStringLiteral("#room"), QStringLiteral("/etc/passwd"));
    QVERIFY(historyContains(mgr, QStringLiteral("#room"),
                            QStringLiteral("<Alice> /etc/passwd")));

    mgr.sendMessage(QStringLiteral("#room"), QStringLiteral("/ECHO kept-local"));
    QVERIFY(modelText(model).contains(QStringLiteral("kept-local")));

    mgr.sendMessage(QStringLiteral("#room"),
                    QStringLiteral("/TIMER 9000000 /ECHO too-far"));
    QVERIFY(modelText(model).contains(QStringLiteral("too large")));

    conn->feedLine(QStringLiteral(
        ":irc.example 005 Alice PREFIX=(y)~ CHANTYPES=#&+ "
        "CHANMODES=b,k,l,nt CASEMAPPING=ascii :are supported by this server"));
    QCOMPARE(conn->support().caseMapping(), IrcCaseMapping::Ascii);
    QVERIFY(conn->support().isChannel(QStringLiteral("+lounge")));
    QVERIFY(!conn->support().same(QStringLiteral("A^"), QStringLiteral("a~")));

    conn->feedLine(QStringLiteral(":irc.example 353 Alice = #room :alice"));
    conn->feedLine(QStringLiteral(":irc.example 366 Alice #room :End of /NAMES list"));
    conn->feedLine(QStringLiteral(":op!o@h MODE #room +y alice"));
    const auto users =
        mgr.m_users.value(IRCConnectionManager::ChannelKey{QStringLiteral("alpha"),
                                                           QStringLiteral("#room")});
    QCOMPARE(users, QStringList() << QStringLiteral("~alice"));

    conn->feedLine(QStringLiteral(
        "@time=2011-10-19T16:40:51.620Z :bob!b@h PRIVMSG #room :from-server"));
    const QDateTime expected =
        QDateTime::fromString(QStringLiteral("2011-10-19T16:40:51.620Z"),
                              Qt::ISODateWithMs)
            .toLocalTime();
    bool stamped = false;
    const auto hist =
        mgr.m_history.value(IRCConnectionManager::ChannelKey{QStringLiteral("alpha"),
                                                             QStringLiteral("#room")});
    for (const auto &msg : hist) {
      if (msg.text.contains(QStringLiteral("from-server"))) {
        QCOMPARE(msg.timestamp, expected.toString(Qt::ISODate));
        stamped = true;
      }
    }
    QVERIFY(stamped);
    QVERIFY(modelText(model).contains(QStringLiteral("from-server")));
  }

private:
  static bool historyContains(IRCConnectionManager &mgr, const QString &channel,
                              const QString &needle) {
    const IRCConnectionManager::ChannelKey key{QStringLiteral("alpha"), channel};
    const auto it = mgr.m_history.constFind(key);
    if (it == mgr.m_history.constEnd())
      return false;
    for (const auto &msg : *it) {
      if (msg.text.contains(needle))
        return true;
    }
    return false;
  }

  static QString modelText(const MessageModel &model) {
    QString out;
    for (int i = 0; i < model.rowCount(); ++i)
      out += model.data(model.index(i), MessageModel::TextRole).toString();
    return out;
  }

private slots:
  // ── Text encoding ──
  void testIrcCodecDecodeWithFallback() {
    // Valid UTF-8 is UTF-8 on any network.
    const QByteArray utf8 = QString::fromUtf8("caf\u00e9 \u20ac").toUtf8();
    QCOMPARE(IrcCodec::decode(utf8, "UTF-8"), QString::fromUtf8("caf\u00e9 \u20ac"));
    QCOMPARE(IrcCodec::decode(utf8, "ISO-8859-1"), QString::fromUtf8("caf\u00e9 \u20ac"));
    // Invalid UTF-8 on a UTF-8 network: windows-1252 (0x80 is the euro sign).
    QCOMPARE(IrcCodec::decode(QByteArray("caf\xe9 \x80"), "UTF-8"),
             QString::fromUtf8("caf\u00e9 \u20ac"));
    // On a legacy network: that charset.
    QCOMPARE(IrcCodec::decode(QByteArray("caf\xe9"), "ISO-8859-15"), QString::fromUtf8("caf\u00e9"));
    QCOMPARE(IrcCodec::decode(QByteArray("\xa4"), "ISO-8859-15"), QString::fromUtf8("\u20ac"));
    QCOMPARE(IrcCodec::decode(QByteArray("\xe9"), "ISO-8859-1"), QString::fromUtf8("\u00e9"));
    if (!IrcCodec::canonicalName("KOI8-R").isEmpty())
      QCOMPARE(IrcCodec::decode(QByteArray("\xf0\xd2\xc9\xd7\xc5\xd4"), "KOI8-R"),
               QString::fromUtf8("\u041f\u0440\u0438\u0432\u0435\u0442"));
  }

  void testIrcCodecEncodeAndNames() {
    QCOMPARE(IrcCodec::encode(QString::fromUtf8("caf\u00e9"), "UTF-8"), QByteArray("caf\xc3\xa9"));
    QCOMPARE(IrcCodec::encode(QString::fromUtf8("caf\u00e9"), "ISO-8859-1"), QByteArray("caf\xe9"));
    QCOMPARE(IrcCodec::encode(QString::fromUtf8("\u20ac5"), "windows-1252"), QByteArray("\x80" "5"));
    QCOMPARE(IrcCodec::encode(QString::fromUtf8("\u20ac"), "ISO-8859-15"), QByteArray("\xa4"));
    QCOMPARE(IrcCodec::canonicalName("latin9"), QString("ISO-8859-15"));
    QCOMPARE(IrcCodec::canonicalName("utf8"), QString("UTF-8"));
    QCOMPARE(IrcCodec::canonicalName(""), QString("UTF-8"));
    QCOMPARE(IrcCodec::canonicalName("latin1"), QString("ISO-8859-1"));
    QCOMPARE(IrcCodec::canonicalName("cp1252"), QString("windows-1252"));
    QVERIFY(IrcCodec::canonicalName("no-such-charset-xyz").isEmpty());
    const QStringList offered = IrcCodec::offeredCharsets();
    QCOMPARE(offered.first(), QString("UTF-8"));
    QVERIFY(offered.contains("windows-1252"));
    QVERIFY(offered.contains("ISO-8859-1"));
    for (const QString &c : offered)
      QCOMPARE(IrcCodec::canonicalName(c), c);
  }

  // A connection reads and writes in its network's charset.
  void testConnectionUsesNetworkCharset() {
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost, 0));
    IrcConnectionTestable conn;
    conn.setNickname("Alice");
    conn.setEncoding("latin1");
    QCOMPARE(conn.encoding(), QString("ISO-8859-1"));
    QSignalSpy msgs(&conn, &IrcConnection::privmsgReceived);
    conn.connectToServer("127.0.0.1", server.serverPort(), false);
    QTRY_VERIFY_WITH_TIMEOUT(server.hasPendingConnections(), 5000);
    QTcpSocket *peer = server.nextPendingConnection();
    QByteArray rx;
    QTRY_VERIFY_WITH_TIMEOUT((rx += peer->readAll(), rx.contains("CAP LS")), 5000);
    peer->write(":bob!b@h PRIVMSG #c :caf\xe9\r\n");
    peer->write(":bob!b@h PRIVMSG #c :caf\xc3\xa9 utf8\r\n");
    QTRY_COMPARE_WITH_TIMEOUT(msgs.count(), 2, 5000);
    QCOMPARE(msgs.at(0).at(2).toString(), QString::fromUtf8("caf\u00e9"));
    QCOMPARE(msgs.at(1).at(2).toString(), QString::fromUtf8("caf\u00e9 utf8"));
    conn.sendRaw(QString::fromUtf8("PRIVMSG #c :na\u00efve"));
    QTRY_VERIFY_WITH_TIMEOUT((rx += peer->readAll(), rx.contains("PRIVMSG #c :na\xefve\r\n")), 5000);
    conn.setEncoding("bogus-charset");
    QCOMPARE(conn.encoding(), QString("UTF-8"));
    conn.disconnectFromServer();
  }

  // ── SASL SCRAM-SHA-256 (RFC 7677 section 3 test vector) ──
  void testScramRfc7677Vector() {
    ScramSha256 scram(QStringLiteral("user"), QStringLiteral("pencil"),
                      QByteArray("rOprNGfwEbeRWgbNEkqO"));
    QCOMPARE(scram.clientFirst(), QByteArray("n,,n=user,r=rOprNGfwEbeRWgbNEkqO"));
    QByteArray clientFinal;
    QVERIFY(scram.handleServerFirst(
        "r=rOprNGfwEbeRWgbNEkqO%hvYDpWUa2RaTCAfuxFIlj)hNlF$k0,"
        "s=W22ZaJ0SNY7soEsUEjb6gQ==,i=4096",
        &clientFinal));
    QCOMPARE(clientFinal,
             QByteArray("c=biws,r=rOprNGfwEbeRWgbNEkqO%hvYDpWUa2RaTCAfuxFIlj)hNlF$k0,"
                        "p=dHzbZapWIk4jUhN+Ute9ytag9zjfMHgsqmmiz7AndVQ="));
    QVERIFY(!scram.serverVerified());
    QVERIFY(scram.verifyServerFinal("v=6rriTRBi23WpRR/wtup+mMhUZUn/dB5nLTJRsjl95G4="));
    QVERIFY(scram.serverVerified());
  }

  void testScramRejectsBadServers() {
    const QByteArray goodFirst =
        "r=rOprNGfwEbeRWgbNEkqO%hvYDpWUa2RaTCAfuxFIlj)hNlF$k0,"
        "s=W22ZaJ0SNY7soEsUEjb6gQ==,i=4096";
    QByteArray out;
    {   // wrong server signature
      ScramSha256 s("user", "pencil", "rOprNGfwEbeRWgbNEkqO");
      QVERIFY(s.handleServerFirst(goodFirst, &out));
      QVERIFY(!s.verifyServerFinal("v=AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA="));
      QVERIFY(!s.serverVerified());
      QVERIFY(s.error().contains("signature"));
    }
    {   // server error in server-final
      ScramSha256 s("user", "pencil", "rOprNGfwEbeRWgbNEkqO");
      QVERIFY(s.handleServerFirst(goodFirst, &out));
      QVERIFY(!s.verifyServerFinal("e=invalid-proof"));
      QVERIFY(s.error().contains("invalid-proof"));
    }
    {   // nonce that does not extend ours
      ScramSha256 s("user", "pencil", "rOprNGfwEbeRWgbNEkqO");
      QVERIFY(!s.handleServerFirst("r=somethingElse,s=W22ZaJ0SNY7soEsUEjb6gQ==,i=4096", &out));
      QVERIFY(!s.handleServerFirst("r=rOprNGfwEbeRWgbNEkqO,s=W22ZaJ0SNY7soEsUEjb6gQ==,i=4096", &out));
    }
    {   // too few or too many iterations, missing salt, extensions
      ScramSha256 s("user", "pencil", "abc");
      QVERIFY(!s.handleServerFirst("r=abcdef,s=W22ZaJ0SNY7soEsUEjb6gQ==,i=1", &out));
      QVERIFY(!s.handleServerFirst("r=abcdef,s=W22ZaJ0SNY7soEsUEjb6gQ==,i=999999999", &out));
      QVERIFY(!s.handleServerFirst("r=abcdef,i=4096", &out));
      QVERIFY(!s.handleServerFirst("m=ext,r=abcdef,s=W22ZaJ0SNY7soEsUEjb6gQ==,i=4096", &out));
      QVERIFY(!s.verifyServerFinal("v=xyz")); // before server-first
    }
    QCOMPARE(ScramSha256::escapeUsername("a=b,c"), QByteArray("a=3Db=2Cc"));
    // Random nonces differ
    QVERIFY(ScramSha256("u", "p").clientFirst() != ScramSha256("u", "p").clientFirst());
  }

  // The whole AUTHENTICATE exchange against a scripted server, with the
  // server-first message split into 400-byte chunks.
  void testScramOverAuthenticate() {
    for (const bool goodServer : {true, false}) {
      QTcpServer server;
      QVERIFY(server.listen(QHostAddress::LocalHost, 0));
      IrcConnectionTestable conn;
      conn.setNickname("Alice");
      conn.setSaslAuth("SCRAM-SHA-256", "alice", "s3cret pass");
      QSignalSpy errors(&conn, &IrcConnection::errorOccurred);
      conn.connectToServer("127.0.0.1", server.serverPort(), false);
      QTRY_VERIFY_WITH_TIMEOUT(server.hasPendingConnections(), 5000);
      QTcpSocket *peer = server.nextPendingConnection();
      QByteArray rx;
      auto lineAfter = [&](const QByteArray &prefix, int from) -> QByteArray {
        const int i = rx.indexOf(prefix, from);
        if (i < 0) return QByteArray();
        const int e = rx.indexOf("\r\n", i);
        return e < 0 ? QByteArray() : rx.mid(i + prefix.size(), e - i - prefix.size());
      };
      QTRY_VERIFY_WITH_TIMEOUT((rx += peer->readAll(), rx.contains("CAP LS 302")), 5000);
      conn.feedLine(":srv CAP * LS :sasl=PLAIN,SCRAM-SHA-256");
      QTRY_VERIFY_WITH_TIMEOUT((rx += peer->readAll(), rx.contains("CAP REQ :sasl")), 5000);
      conn.feedLine(":srv CAP Alice ACK :sasl");
      QTRY_VERIFY_WITH_TIMEOUT((rx += peer->readAll(),
                                rx.contains("AUTHENTICATE SCRAM-SHA-256\r\n")), 5000);
      int mark = rx.size();
      conn.feedLine("AUTHENTICATE +");
      QTRY_VERIFY_WITH_TIMEOUT((rx += peer->readAll(), !lineAfter("AUTHENTICATE ", mark).isEmpty()), 5000);
      const QByteArray clientFirst = QByteArray::fromBase64(lineAfter("AUTHENTICATE ", mark));
      QVERIFY2(clientFirst.startsWith("n,,n=alice,r="), clientFirst.constData());
      const QByteArray clientNonce = clientFirst.mid(clientFirst.indexOf("r=") + 2);

      // Server side, computed independently. A long salt makes the
      // base64 message longer than 400 bytes.
      QByteArray salt(400, 'S');
      const QByteArray serverFirst = "r=" + clientNonce + "SRV,s=" + salt.toBase64() + ",i=4096";
      const QByteArray b64 = serverFirst.toBase64();
      QVERIFY(b64.size() > 400);
      mark = rx.size();
      for (int i = 0; i < b64.size(); i += 400)
        conn.feedLine("AUTHENTICATE " + QString::fromLatin1(b64.mid(i, 400)));
      if (b64.size() % 400 == 0)
        conn.feedLine("AUTHENTICATE +");
      QTRY_VERIFY_WITH_TIMEOUT((rx += peer->readAll(), !lineAfter("AUTHENTICATE ", mark).isEmpty()), 5000);
      const QByteArray clientFinal = QByteArray::fromBase64(lineAfter("AUTHENTICATE ", mark));
      const QByteArray withoutProof = "c=biws,r=" + clientNonce + "SRV";
      QVERIFY(clientFinal.startsWith(withoutProof + ",p="));
      const QByteArray salted = QPasswordDigestor::deriveKeyPbkdf2(
          QCryptographicHash::Sha256, "s3cret pass", salt, 4096, 32);
      auto mac = [](const QByteArray &k, const QByteArray &d) {
        return QMessageAuthenticationCode::hash(d, k, QCryptographicHash::Sha256);
      };
      const QByteArray clientKey = mac(salted, "Client Key");
      const QByteArray authMessage = clientFirst.mid(3) + ',' + serverFirst + ',' + withoutProof;
      const QByteArray sig = mac(QCryptographicHash::hash(clientKey, QCryptographicHash::Sha256), authMessage);
      QByteArray proof(32, '\0');
      for (int i = 0; i < 32; ++i) proof[i] = char(clientKey[i] ^ sig[i]);
      QCOMPARE(clientFinal.mid(withoutProof.size() + 3), proof.toBase64());
      QVERIFY(!rx.contains("s3cret")); // the password never goes out

      QByteArray v = mac(mac(salted, "Server Key"), authMessage);
      if (!goodServer) v[0] = char(v[0] ^ 1);
      mark = rx.size();
      conn.feedLine("AUTHENTICATE " + QString::fromLatin1(("v=" + v.toBase64()).toBase64()));
      if (goodServer) {
        QTRY_VERIFY_WITH_TIMEOUT((rx += peer->readAll(), rx.indexOf("AUTHENTICATE +\r\n", mark) >= 0), 5000);
        conn.feedLine(":srv 903 Alice :SASL authentication successful");
        QTRY_VERIFY_WITH_TIMEOUT((rx += peer->readAll(), rx.indexOf("CAP END", mark) >= 0), 5000);
        QCOMPARE(errors.count(), 0);
      } else {
        QTRY_VERIFY_WITH_TIMEOUT((rx += peer->readAll(), rx.indexOf("AUTHENTICATE *\r\n", mark) >= 0), 5000);
        QVERIFY(errors.count() >= 1);
        QVERIFY(errors.last().at(0).toString().contains("signature"));
      }
      conn.disconnectFromServer();
    }
  }

};

QTEST_MAIN(TestProtocol)
#include "test_protocol.moc"
