#include <QtTest>
#include <QTcpServer>
#include <QTcpSocket>
#include "IRCConnectionManager.h"
#include "DccManager.h"
#include "IrcConnection.h"
#include "MessageModel.h"
#include "ServerChannelModel.h"
#include "Settings.h"
#include "IdentServer.h"

// Exposes processLine() so a test can feed raw server lines.
class IrcConnectionTestable : public IrcConnection
{
public:
    using IrcConnection::IrcConnection;
    void feedLine(const QString &line) { processLine(line); }
};

class ManagerRoutingTest : public QObject
{
    Q_OBJECT

    static bool historyHas(IRCConnectionManager &mgr, const QString &server,
                           const QString &channel, const QString &needle)
    {
        const IRCConnectionManager::ChannelKey key{server, channel};
        const auto it = mgr.m_history.constFind(key);
        if (it == mgr.m_history.constEnd())
            return false;
        for (const auto &msg : *it) {
            if (msg.text.contains(needle))
                return true;
        }
        return false;
    }

    static QString modelText(const MessageModel &model)
    {
        QString out;
        for (int i = 0; i < model.rowCount(); ++i)
            out += model.data(model.index(i), MessageModel::TextRole).toString();
        return out;
    }

    static IrcConnection *attach(IRCConnectionManager &mgr, ServerChannelModel &tree,
                                 const QString &name)
    {
        auto *conn = new IrcConnectionTestable;
        conn->setNickname(QStringLiteral("Alice"));
        mgr.m_connections.append(conn);
        mgr.m_connToName.insert(conn, name);
        mgr.wireConnection(conn);
        tree.addServer(name);
        return conn;
    }

    static void emitNumeric(IrcConnection *conn, int code, const QStringList &params,
                            const QString &trailing)
    {
        conn->numericReceived(code, params, trailing);
    }

private slots:
    void initTestCase()
    {
        QCoreApplication::setOrganizationName("NUchatTestRoute");
        QCoreApplication::setApplicationName("NUchatTestRoute");
        QSettings::setDefaultFormat(QSettings::IniFormat);
        m_tempDir.reset(new QTemporaryDir());
        QVERIFY(m_tempDir->isValid());
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope,
                           m_tempDir->path());
    }

    void testWhowasStaysOnOriginServer()
    {
        IRCConnectionManager mgr;
        MessageModel model;
        ServerChannelModel tree;
        mgr.setMessageModel(&model);
        mgr.setServerChannelModel(&tree);
        IrcConnection *alpha = attach(mgr, tree, QStringLiteral("alpha"));
        attach(mgr, tree, QStringLiteral("beta"));

        mgr.m_activeServer = QStringLiteral("beta");
        mgr.m_activeChannel = QStringLiteral("#other");
        model.setBufferContext(QStringLiteral("beta"), QStringLiteral("#other"));

        emitNumeric(alpha, 314,
                    QStringList() << QStringLiteral("x") << QStringLiteral("oldnick")
                                  << QStringLiteral("u") << QStringLiteral("h"),
                    QStringLiteral("real"));

        QVERIFY(!modelText(model).contains(QStringLiteral("WHOWAS")));
        QVERIFY(!historyHas(mgr, QStringLiteral("beta"), QStringLiteral("#other"),
                            QStringLiteral("WHOWAS")));
        QVERIFY(historyHas(mgr, QStringLiteral("alpha"), QStringLiteral("alpha"),
                           QStringLiteral("[WHOWAS] oldnick was u@h : real")));

        mgr.switchToChannel(QStringLiteral("alpha"), QStringLiteral("#here"));
        emitNumeric(alpha, 314,
                    QStringList() << QStringLiteral("x") << QStringLiteral("othernick")
                                  << QStringLiteral("u") << QStringLiteral("h"),
                    QStringLiteral("name"));
        QVERIFY(modelText(model).contains(QStringLiteral("othernick")));
        QVERIFY(historyHas(mgr, QStringLiteral("alpha"), QStringLiteral("#here"),
                           QStringLiteral("othernick")));
        QVERIFY(!historyHas(mgr, QStringLiteral("beta"), QStringLiteral("#other"),
                            QStringLiteral("othernick")));
    }

    void testAwayStateIsPerServer()
    {
        IRCConnectionManager mgr;
        MessageModel model;
        ServerChannelModel tree;
        mgr.setMessageModel(&model);
        mgr.setServerChannelModel(&tree);
        IrcConnection *alpha = attach(mgr, tree, QStringLiteral("alpha"));
        IrcConnection *beta = attach(mgr, tree, QStringLiteral("beta"));

        mgr.m_activeServer = QStringLiteral("alpha");
        mgr.m_activeChannel = QStringLiteral("#chan");
        QVERIFY(mgr.handleSlashCommand(alpha, QStringLiteral("#chan"),
                                        QStringLiteral("AWAY"),
                                        QStringLiteral("lunch")));
        QVERIFY(mgr.isAway());
        QVERIFY(mgr.m_awayByServer.value(QStringLiteral("alpha")).away);
        QVERIFY(!mgr.m_awayByServer.value(QStringLiteral("beta")).away);

        mgr.appendToChannel(QStringLiteral("alpha"), QStringLiteral("#chan"),
                            QStringLiteral("chat"),
                            QStringLiteral("<bob> while away"));
        QCOMPARE(mgr.awayLog().size(), 1);
        QCOMPARE(mgr.awayLog().at(0).toMap().value(QStringLiteral("message")).toString(),
                 QStringLiteral("<bob> while away"));

        emitNumeric(beta, 306, QStringList(), QStringLiteral("You are away"));
        QVERIFY(mgr.isAway());
        QVERIFY(mgr.m_awayByServer.value(QStringLiteral("beta")).away);
        QCOMPARE(mgr.m_awayByServer.value(QStringLiteral("beta")).log.size(), 0);
        QVERIFY(!modelText(model).contains(QStringLiteral("You are away")));
        QVERIFY(historyHas(mgr, QStringLiteral("beta"), QStringLiteral("beta"),
                           QStringLiteral("You are away")));

        mgr.m_activeServer = QStringLiteral("beta");
        mgr.m_activeChannel = QStringLiteral("beta");
        QVERIFY(mgr.isAway());
        QCOMPARE(mgr.awayLog().size(), 0);
        mgr.appendToChannel(QStringLiteral("alpha"), QStringLiteral("#chan"),
                            QStringLiteral("chat"),
                            QStringLiteral("<bob> still on alpha"));
        QCOMPARE(mgr.awayLog().size(), 0);
        QCOMPARE(mgr.m_awayByServer.value(QStringLiteral("alpha")).log.size(), 2);

        const int rowsBefore = model.rowCount();
        emitNumeric(alpha, 305, QStringList(), QString());
        QCOMPARE(model.rowCount(), rowsBefore);
        QVERIFY(!mgr.m_awayByServer.value(QStringLiteral("alpha")).away);
        QVERIFY(mgr.m_awayByServer.value(QStringLiteral("beta")).away);
        QVERIFY(historyHas(mgr, QStringLiteral("alpha"), QStringLiteral("alpha"),
                           QStringLiteral("You are no longer marked as being away")));
        QCOMPARE(mgr.m_awayByServer.value(QStringLiteral("alpha")).log.size(), 2);

        mgr.m_activeServer = QStringLiteral("alpha");
        QVERIFY(!mgr.isAway());
        QCOMPARE(mgr.awayLog().size(), 2);
        QVERIFY(mgr.handleSlashCommand(alpha, QStringLiteral("#chan"),
                                        QStringLiteral("BACK"), QString()));
        QVERIFY(!mgr.isAway());
        QVERIFY(mgr.m_awayByServer.value(QStringLiteral("beta")).away);
    }

    void testUnreadAndTreeAreCaseInsensitive()
    {
        IRCConnectionManager mgr;
        MessageModel model;
        ServerChannelModel tree;
        mgr.setMessageModel(&model);
        mgr.setServerChannelModel(&tree);
        attach(mgr, tree, QStringLiteral("Alpha"));

        mgr.m_activeServer = QStringLiteral("beta");
        mgr.m_activeChannel = QStringLiteral("#other");
        mgr.appendToChannel(QStringLiteral("Alpha"), QStringLiteral("#Foo"),
                            QStringLiteral("chat"), QStringLiteral("<bob> hi"));
        QVERIFY(mgr.hasUnread(QStringLiteral("alpha"), QStringLiteral("#foo")));
        QVERIFY(historyHas(mgr, QStringLiteral("alpha"), QStringLiteral("#FOO"),
                           QStringLiteral("<bob> hi")));

        tree.addChannel(QStringLiteral("Alpha"), QStringLiteral("#Foo"));
        tree.addChannel(QStringLiteral("alpha"), QStringLiteral("#foo"));
        QVERIFY(tree.hasChannel(QStringLiteral("ALPHA"), QStringLiteral("#FOO")));
        QCOMPARE(tree.item(0)->rowCount(), 1);
        tree.removeChannel(QStringLiteral("alpha"), QStringLiteral("#foo"));
        QVERIFY(!tree.hasChannel(QStringLiteral("Alpha"), QStringLiteral("#Foo")));
    }

    void testSelfJoinMatchesNickCase()
    {
        IRCConnectionManager mgr;
        MessageModel model;
        ServerChannelModel tree;
        Settings settings;
        settings.setBool(QStringLiteral("ui/tabsInBackground"), false);
        mgr.setMessageModel(&model);
        mgr.setServerChannelModel(&tree);
        mgr.setSettings(&settings);
        IrcConnection *conn = attach(mgr, tree, QStringLiteral("alpha"));
        conn->setNickname(QStringLiteral("Alice"));

        QSignalSpy joined(&mgr, &IRCConnectionManager::channelJoined);
        conn->joinReceived(QStringLiteral("ALICE!a@b"), QStringLiteral("#foo"));
        QCOMPARE(joined.count(), 1);
        QVERIFY(tree.hasChannel(QStringLiteral("alpha"), QStringLiteral("#FOO")));
        QCOMPARE(mgr.m_activeChannel, QStringLiteral("#foo"));

        conn->joinReceived(QStringLiteral("alice!a@b"), QStringLiteral("#Foo"));
        QCOMPARE(tree.item(0)->rowCount(), 1);
        QCOMPARE(joined.count(), 2);
    }

    void testTopicSignalIsEscapedHtml()
    {
        IRCConnectionManager mgr;
        MessageModel model;
        ServerChannelModel tree;
        Settings settings;
        mgr.setMessageModel(&model);
        mgr.setServerChannelModel(&tree);
        mgr.setSettings(&settings);
        IrcConnection *conn = attach(mgr, tree, QStringLiteral("alpha"));
        mgr.m_activeServer = QStringLiteral("alpha");
        mgr.m_activeChannel = QStringLiteral("#foo");

        QSignalSpy topicSpy(&mgr, &IRCConnectionManager::channelTopicChanged);
        conn->topicReceived(
            QStringLiteral("#foo"),
            QStringLiteral("<img src=x onerror=alert(1)> <a href=\"file:///etc\">x</a>"));
        QCOMPARE(topicSpy.count(), 1);
        const QString html = topicSpy.first().at(0).toString();
        QVERIFY(!html.contains(QStringLiteral("<img")));
        QVERIFY(!html.contains(QStringLiteral("<a href=\"file")));
        QVERIFY(html.contains(QStringLiteral("&lt;img")));
        // Same output as the buffer-switch path
        QCOMPARE(html, mgr.channelTopic());
    }

    void testExternalUrlAllowlist()
    {
        QVERIFY(IRCConnectionManager::isSafeExternalUrl(QStringLiteral("https://example.com/a?b=1")));
        QVERIFY(IRCConnectionManager::isSafeExternalUrl(QStringLiteral("HTTP://example.com")));
        QVERIFY(IRCConnectionManager::isSafeExternalUrl(QStringLiteral("ircs://irc.example.net:6697/#chan")));
        QVERIFY(IRCConnectionManager::isSafeExternalUrl(QStringLiteral("mailto:a@b.c")));
        QVERIFY(!IRCConnectionManager::isSafeExternalUrl(QStringLiteral("file:///etc/passwd")));
        QVERIFY(!IRCConnectionManager::isSafeExternalUrl(QStringLiteral("javascript:alert(1)")));
        QVERIFY(!IRCConnectionManager::isSafeExternalUrl(QStringLiteral("smb://host/share")));
        QVERIFY(!IRCConnectionManager::isSafeExternalUrl(QStringLiteral("example.com")));
        QVERIFY(!IRCConnectionManager::isSafeExternalUrl(QString()));
    }

    void testTabsInBackgroundDoesNotStealFocus()
    {
        IRCConnectionManager mgr;
        ServerChannelModel tree;
        Settings settings;
        settings.setBool(QStringLiteral("ui/tabsInBackground"), true);
        mgr.setServerChannelModel(&tree);
        mgr.setSettings(&settings);
        IrcConnection *conn = attach(mgr, tree, QStringLiteral("alpha"));
        mgr.m_activeServer = QStringLiteral("alpha");
        mgr.m_activeChannel = QStringLiteral("alpha");

        conn->joinReceived(QStringLiteral("Alice!a@b"), QStringLiteral("#foo"));
        QCOMPARE(mgr.m_activeServer, QStringLiteral("alpha"));
        QCOMPARE(mgr.m_activeChannel, QStringLiteral("alpha"));
        QVERIFY(tree.hasChannel(QStringLiteral("alpha"), QStringLiteral("#foo")));
    }

    void testUnmappedConnectionDoesNotLogUnknown()
    {
        IRCConnectionManager mgr;
        MessageModel model;
        ServerChannelModel tree;
        mgr.setMessageModel(&model);
        mgr.setServerChannelModel(&tree);
        IrcConnection *conn = attach(mgr, tree, QStringLiteral("alpha"));
        mgr.m_connToName.remove(conn);

        emitNumeric(conn, 314,
                    QStringList() << QStringLiteral("x") << QStringLiteral("ghost")
                                  << QStringLiteral("u") << QStringLiteral("h"),
                    QStringLiteral("real"));
        QVERIFY(!modelText(model).contains(QStringLiteral("WHOWAS")));
        QVERIFY(!modelText(model).contains(QStringLiteral("unknown")));
        for (auto it = mgr.m_history.cbegin(); it != mgr.m_history.cend(); ++it) {
            QVERIFY(it.key().server.compare(QStringLiteral("unknown"),
                                             Qt::CaseInsensitive) != 0);
            for (const auto &msg : it.value())
                QVERIFY(!msg.text.contains(QStringLiteral("ghost")));
        }
    }

    void testUrlGrabberLegacyKey()
    {
        IRCConnectionManager mgr;
        Settings settings;
        settings.remove(QStringLiteral("url/autoGrab"));
        settings.setBool(QStringLiteral("url/grabber"), false);
        mgr.setSettings(&settings);
        mgr.appendToChannel(QStringLiteral("alpha"), QStringLiteral("#pub"),
                            QStringLiteral("chat"),
                            QStringLiteral("<bob> https://example.com/a"));
        QCOMPARE(mgr.grabbedUrls().size(), 0);

        settings.setBool(QStringLiteral("url/autoGrab"), true);
        mgr.appendToChannel(QStringLiteral("alpha"), QStringLiteral("#pub"),
                            QStringLiteral("chat"),
                            QStringLiteral("<bob> https://example.com/b"));
        QCOMPARE(mgr.grabbedUrls().size(), 1);
        QCOMPARE(mgr.grabbedUrls().at(0).toMap().value(QStringLiteral("url")).toString(),
                 QStringLiteral("https://example.com/b"));
    }

    void testEmbedIsReplayedOnChannelSwitch()
    {
        IRCConnectionManager mgr;
        MessageModel model;
        mgr.setMessageModel(&model);
        model.embedReady(QStringLiteral("alpha"), QStringLiteral("#one"),
                         QStringLiteral("<img src=\"file:///tmp/pic.png\">"));
        QVERIFY(historyHas(mgr, QStringLiteral("alpha"), QStringLiteral("#one"),
                           QStringLiteral("file:///tmp/pic.png")));

        mgr.m_activeServer = QStringLiteral("beta");
        mgr.m_activeChannel = QStringLiteral("#other");
        mgr.switchToChannel(QStringLiteral("alpha"), QStringLiteral("#one"));
        QCOMPARE(model.rowCount(), 1);
        QCOMPARE(model.data(model.index(0), MessageModel::TypeRole).toString(),
                 QStringLiteral("embed"));
        QVERIFY(modelText(model).contains(QStringLiteral("file:///tmp/pic.png")));
    }

    // ── Ignore types ────────────────────────────────────────────────────────

    static IRCConnectionManager::IgnoreType I(int t)
    {
        return static_cast<IRCConnectionManager::IgnoreType>(t);
    }

    void testIgnoreTypeParsing()
    {
        using M = IRCConnectionManager;
        QCOMPARE(M::parseIgnoreTypes(QStringList() << "ctcp"), int(M::IgnoreCtcp));
        QCOMPARE(M::parseIgnoreTypes(QStringList() << "Priv" << "NOTI"),
                 int(M::IgnorePriv | M::IgnoreNotice));
        QCOMPARE(M::parseIgnoreTypes(QStringList() << "CTCP,dcc,Invi"),
                 int(M::IgnoreCtcp | M::IgnoreDcc | M::IgnoreInvite));
        QCOMPARE(M::parseIgnoreTypes(QStringList() << "all"), int(M::IgnoreAll));
        QStringList unknown;
        QCOMPARE(M::parseIgnoreTypes(QStringList() << "CTCP" << "bogus", &unknown),
                 int(M::IgnoreCtcp));
        QCOMPARE(unknown, QStringList() << "bogus");
        QCOMPARE(M::parseIgnoreTypes(QStringList()), 0);

        QCOMPARE(M::ignoreTypesToString(M::IgnoreAll), QStringLiteral("ALL"));
        QCOMPARE(M::ignoreTypesToString(M::IgnoreCtcp | M::IgnorePriv),
                 QStringLiteral("PRIV,CTCP"));
        QCOMPARE(M::normalizeIgnoreMask(QStringLiteral("Bob")), QStringLiteral("Bob!*@*"));
        QCOMPARE(M::normalizeIgnoreMask(QStringLiteral("*!*@*")), QStringLiteral("*!*@*"));
        QCOMPARE(M::normalizeIgnoreMask(QStringLiteral("*@host")), QStringLiteral("*@host"));
    }

    void testIgnoreMaskAndTypeMatching()
    {
        using M = IRCConnectionManager;
        IRCConnectionManager mgr;
        Settings settings;
        settings.remove(QStringLiteral("ignore/migrated"));
        settings.remove(QStringLiteral("ignore/list"));
        settings.remove(QStringLiteral("ignore/entries"));
        mgr.setSettings(&settings);

        mgr.addIgnoreTypes(QStringLiteral("*!*@*"), QStringList() << "CTCP");
        QVERIFY(mgr.isIgnored(QStringLiteral("a!b@c"), M::IgnoreCtcp));
        QVERIFY(!mgr.isIgnored(QStringLiteral("a!b@c"), M::IgnorePriv));
        QVERIFY(!mgr.isIgnored(QStringLiteral("a!b@c"), M::IgnoreChan));
        QVERIFY(!mgr.isIgnored(QStringLiteral("a!b@c"), M::IgnoreNotice));
        // A server prefix is never ignored, even by *!*@*.
        QVERIFY(!mgr.isIgnored(QStringLiteral("irc.example.net"), M::IgnoreCtcp));

        // A bare nick is nick!*@*, case-insensitive, and ALL by default.
        mgr.addIgnore(QStringLiteral("Bob"));
        for (int t : {M::IgnorePriv, M::IgnoreChan, M::IgnoreNotice, M::IgnoreCtcp,
                      M::IgnoreInvite, M::IgnoreDcc})
            QVERIFY(mgr.isIgnored(QStringLiteral("bob!u@h"), I(t)));
        QVERIFY(!mgr.isIgnored(QStringLiteral("bobby!u@h"), M::IgnorePriv));

        // A full mask must match user and host too.
        mgr.addIgnoreTypes(QStringLiteral("eve!bad@*.evil.net"), QStringList() << "priv");
        QVERIFY(mgr.isIgnored(QStringLiteral("eve!bad@x.evil.net"), M::IgnorePriv));
        QVERIFY(!mgr.isIgnored(QStringLiteral("eve!good@x.evil.net"), M::IgnorePriv));
        QVERIFY(!mgr.isIgnored(QStringLiteral("eve!bad@x.evil.net"), M::IgnoreChan));

        // Re-adding a mask replaces its types.
        mgr.addIgnoreTypes(QStringLiteral("EVE!bad@*.evil.net"), QStringList() << "CHAN");
        QVERIFY(!mgr.isIgnored(QStringLiteral("eve!bad@x.evil.net"), M::IgnorePriv));
        QVERIFY(mgr.isIgnored(QStringLiteral("eve!bad@x.evil.net"), M::IgnoreChan));
        QCOMPARE(mgr.ignoreList().size(), 3);

        // removeIgnoreTypes takes only those types off; ALL minus CTCP is the rest.
        mgr.removeIgnore(QStringLiteral("*!*@*")); // the CTCP-for-everyone entry
        mgr.removeIgnoreTypes(QStringLiteral("bob"), QStringList() << "CTCP");
        QVERIFY(!mgr.isIgnored(QStringLiteral("bob!u@h"), M::IgnoreCtcp));
        QVERIFY(mgr.isIgnored(QStringLiteral("bob!u@h"), M::IgnorePriv));
        mgr.removeIgnoreTypes(QStringLiteral("eve!bad@*.evil.net"), QStringList() << "CHAN");
        QCOMPARE(mgr.ignoreList().size(), 1); // last type gone: entry removed
        mgr.removeIgnore(QStringLiteral("bob"));
        QVERIFY(!mgr.isIgnored(QStringLiteral("bob!u@h"), M::IgnorePriv));
        mgr.clearIgnoreList();
        QCOMPARE(mgr.ignoreList().size(), 0);
        QVERIFY(!mgr.isIgnored(QStringLiteral("a!b@c"), M::IgnoreCtcp));
    }

    void testIgnoreMigrationFromOldList()
    {
        using M = IRCConnectionManager;
        Settings settings;
        settings.remove(QStringLiteral("ignore/migrated"));
        settings.remove(QStringLiteral("ignore/entries"));
        settings.setValue(QStringLiteral("ignore/list"),
                          QStringList() << "spam!*@*" << "*!*@bad.host");
        {
            IRCConnectionManager mgr;
            mgr.setSettings(&settings);
            QCOMPARE(mgr.ignoreList(), QStringList() << "spam!*@*" << "*!*@bad.host");
            const QVariantList entries = mgr.ignoreEntries();
            QCOMPARE(entries.size(), 2);
            QCOMPARE(entries.at(0).toMap().value("types").toString(), QStringLiteral("ALL"));
            QVERIFY(mgr.isIgnored(QStringLiteral("spam!u@h"), M::IgnoreChan));
            QVERIFY(mgr.isIgnored(QStringLiteral("x!y@bad.host"), M::IgnoreCtcp));
            mgr.addIgnoreTypes(QStringLiteral("ctcponly"), QStringList() << "CTCP");
        }
        // Types survive a restart; the old key only lists ALL entries so an
        // older build never hides more than the user asked for.
        QVERIFY(settings.getBool(QStringLiteral("ignore/migrated"), false));
        QCOMPARE(settings.value(QStringLiteral("ignore/list")).toStringList(),
                 QStringList() << "spam!*@*" << "*!*@bad.host");
        {
            IRCConnectionManager mgr;
            mgr.setSettings(&settings);
            QCOMPARE(mgr.ignoreList().size(), 3);
            QVERIFY(mgr.isIgnored(QStringLiteral("ctcponly!u@h"), M::IgnoreCtcp));
            QVERIFY(!mgr.isIgnored(QStringLiteral("ctcponly!u@h"), M::IgnorePriv));
            mgr.clearIgnoreList();
        }
        {
            // Clearing must not resurrect the old list.
            IRCConnectionManager mgr;
            mgr.setSettings(&settings);
            QCOMPARE(mgr.ignoreList().size(), 0);
        }
    }

    void testCtcpIgnoreKeepsActionsAndHidesRequests()
    {
        IRCConnectionManager mgr;
        Settings settings;
        settings.remove(QStringLiteral("ignore/migrated"));
        settings.remove(QStringLiteral("ignore/list"));
        settings.remove(QStringLiteral("ignore/entries"));
        mgr.setSettings(&settings);
        MessageModel model;
        ServerChannelModel tree;
        mgr.setMessageModel(&model);
        mgr.setServerChannelModel(&tree);
        IrcConnection *conn = attach(mgr, tree, QStringLiteral("alpha"));
        const QString who = QStringLiteral("carol!c@host");

        mgr.addIgnoreTypes(QStringLiteral("*!*@*"), QStringList() << "CTCP");
        conn->ctcpReceived(who, QStringLiteral("Alice"), QStringLiteral("VERSION"), QString());
        conn->ctcpReceived(who, QStringLiteral("#chan"), QStringLiteral("PING"), QStringLiteral("123"));
        conn->noticeReceived(who, QStringLiteral("Alice"),
                             QStringLiteral("\x01VERSION SomeClient 1.0\x01"));
        QVERIFY(!historyHas(mgr, QStringLiteral("alpha"), QStringLiteral("alpha"), QStringLiteral("carol")));
        QVERIFY(!modelText(model).contains(QStringLiteral("carol")));

        // /me, plain messages and plain notices still get through.
        conn->ctcpReceived(who, QStringLiteral("#chan"), QStringLiteral("ACTION"), QStringLiteral("waves"));
        conn->ctcpReceived(who, QStringLiteral("Alice"), QStringLiteral("ACTION"), QStringLiteral("pokes"));
        conn->privmsgReceived(who, QStringLiteral("#chan"), QStringLiteral("hello"));
        conn->noticeReceived(who, QStringLiteral("Alice"), QStringLiteral("plain notice"));
        QVERIFY(historyHas(mgr, QStringLiteral("alpha"), QStringLiteral("#chan"), QStringLiteral("* carol waves")));
        QVERIFY(historyHas(mgr, QStringLiteral("alpha"), QStringLiteral("carol"), QStringLiteral("* carol pokes")));
        QVERIFY(historyHas(mgr, QStringLiteral("alpha"), QStringLiteral("#chan"), QStringLiteral("<carol> hello")));
        QVERIFY(historyHas(mgr, QStringLiteral("alpha"), QStringLiteral("alpha"), QStringLiteral("-carol- plain notice")));

        // Without a CTCP ignore the request is shown as before.
        mgr.clearIgnoreList();
        conn->ctcpReceived(who, QStringLiteral("Alice"), QStringLiteral("VERSION"), QString());
        QVERIFY(historyHas(mgr, QStringLiteral("alpha"), QStringLiteral("alpha"),
                           QStringLiteral("CTCP VERSION from carol")));
    }

    void testIgnoreTypesPerMessageKind()
    {
        IRCConnectionManager mgr;
        Settings settings;
        settings.remove(QStringLiteral("ignore/migrated"));
        settings.remove(QStringLiteral("ignore/list"));
        settings.remove(QStringLiteral("ignore/entries"));
        mgr.setSettings(&settings);
        MessageModel model;
        ServerChannelModel tree;
        mgr.setMessageModel(&model);
        mgr.setServerChannelModel(&tree);
        IrcConnection *conn = attach(mgr, tree, QStringLiteral("alpha"));
        const QString dan = QStringLiteral("dan!d@host");

        mgr.addIgnoreTypes(QStringLiteral("dan"), QStringList() << "PRIV" << "NOTI" << "INVI");
        conn->privmsgReceived(dan, QStringLiteral("Alice"), QStringLiteral("secret pm"));
        conn->privmsgReceived(dan, QStringLiteral("#chan"), QStringLiteral("public hi"));
        conn->noticeReceived(dan, QStringLiteral("Alice"), QStringLiteral("a notice"));
        conn->inviteReceived(dan, QStringLiteral("Alice"), QStringLiteral("#join-me"));
        QVERIFY(!historyHas(mgr, QStringLiteral("alpha"), QStringLiteral("dan"), QStringLiteral("secret pm")));
        QVERIFY(historyHas(mgr, QStringLiteral("alpha"), QStringLiteral("#chan"), QStringLiteral("<dan> public hi")));
        QVERIFY(!historyHas(mgr, QStringLiteral("alpha"), QStringLiteral("alpha"), QStringLiteral("a notice")));
        QVERIFY(!historyHas(mgr, QStringLiteral("alpha"), QStringLiteral("alpha"), QStringLiteral("#join-me")));

        // CHAN only: the channel line is hidden, the PM is shown.
        mgr.addIgnoreTypes(QStringLiteral("dan"), QStringList() << "CHAN");
        conn->privmsgReceived(dan, QStringLiteral("#chan"), QStringLiteral("hidden now"));
        conn->privmsgReceived(dan, QStringLiteral("Alice"), QStringLiteral("pm visible"));
        conn->inviteReceived(dan, QStringLiteral("Alice"), QStringLiteral("#join-me"));
        QVERIFY(!historyHas(mgr, QStringLiteral("alpha"), QStringLiteral("#chan"), QStringLiteral("hidden now")));
        QVERIFY(historyHas(mgr, QStringLiteral("alpha"), QStringLiteral("dan"), QStringLiteral("pm visible")));
        QVERIFY(historyHas(mgr, QStringLiteral("alpha"), QStringLiteral("alpha"),
                           QStringLiteral("dan invited you to #join-me")));
    }

    void testIgnoreNeverHidesOurOwnLines()
    {
        IRCConnectionManager mgr;
        Settings settings;
        settings.remove(QStringLiteral("ignore/migrated"));
        settings.remove(QStringLiteral("ignore/list"));
        settings.remove(QStringLiteral("ignore/entries"));
        mgr.setSettings(&settings);
        MessageModel model;
        ServerChannelModel tree;
        mgr.setMessageModel(&model);
        mgr.setServerChannelModel(&tree);
        IrcConnection *conn = attach(mgr, tree, QStringLiteral("alpha"));
        mgr.addIgnore(QStringLiteral("*!*@*"));
        // ZNC echoes a line we typed on another client.
        conn->privmsgReceived(QStringLiteral("alice!me@home"), QStringLiteral("#chan"),
                              QStringLiteral("my own words"));
        QVERIFY(historyHas(mgr, QStringLiteral("alpha"), QStringLiteral("#chan"), QStringLiteral("my own words")));
        conn->privmsgReceived(QStringLiteral("bob!b@h"), QStringLiteral("#chan"),
                              QStringLiteral("not shown"));
        QVERIFY(!historyHas(mgr, QStringLiteral("alpha"), QStringLiteral("#chan"), QStringLiteral("not shown")));
    }

    void testIgnoreSlashCommands()
    {
        IRCConnectionManager mgr;
        Settings settings;
        settings.remove(QStringLiteral("ignore/migrated"));
        settings.remove(QStringLiteral("ignore/list"));
        settings.remove(QStringLiteral("ignore/entries"));
        mgr.setSettings(&settings);
        MessageModel model;
        ServerChannelModel tree;
        mgr.setMessageModel(&model);
        mgr.setServerChannelModel(&tree);
        IrcConnection *conn = attach(mgr, tree, QStringLiteral("alpha"));
        mgr.m_activeServer = QStringLiteral("alpha");
        mgr.m_activeChannel = QStringLiteral("#chan");
        model.setBufferContext(QStringLiteral("alpha"), QStringLiteral("#chan"));
        auto run = [&](const char *cmd, const QString &args) {
            return mgr.handleSlashCommand(conn, QStringLiteral("#chan"),
                                          QString::fromLatin1(cmd), args);
        };

        QVERIFY(run("IGNORE", QStringLiteral("*!*@* CTCP")));
        QCOMPARE(mgr.ignoreEntries().size(), 1);
        QCOMPARE(mgr.ignoreEntries().at(0).toMap().value("mask").toString(), QStringLiteral("*!*@*"));
        QCOMPARE(mgr.ignoreEntries().at(0).toMap().value("types").toString(), QStringLiteral("CTCP"));

        QVERIFY(run("IGNORE", QStringLiteral("troll")));
        QVERIFY(run("IGNORE", QStringLiteral("pest priv,noti")));
        QVERIFY(run("IGNORE", QString()));
        QVERIFY(modelText(model).contains(QStringLiteral("troll!*@*  [ALL]")));
        QVERIFY(modelText(model).contains(QStringLiteral("pest!*@*  [PRIV,NOTI]")));
        QVERIFY(modelText(model).contains(QStringLiteral("*!*@*  [CTCP]")));

        // An unknown type adds nothing and says why.
        QVERIFY(run("IGNORE", QStringLiteral("newguy bogus")));
        QCOMPARE(mgr.ignoreEntries().size(), 3);
        QVERIFY(modelText(model).contains(QStringLiteral("Unknown ignore type: bogus")));

        QVERIFY(run("UNIGNORE", QStringLiteral("pest noti")));
        QVERIFY(mgr.isIgnored(QStringLiteral("pest!u@h"), IRCConnectionManager::IgnorePriv));
        QVERIFY(!mgr.isIgnored(QStringLiteral("pest!u@h"), IRCConnectionManager::IgnoreNotice));
        QVERIFY(run("UNIGNORE", QStringLiteral("pest")));
        QVERIFY(run("UNIGNORE", QStringLiteral("troll")));
        QCOMPARE(mgr.ignoreEntries().size(), 1);
    }

    void testCtcpAutoReplyHonoursIgnoreAndPreference()
    {
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost, 0));

        // The manager is declared last so it is destroyed first: closing the
        // connection reports to the model, tree and settings.
        Settings settings;
        MessageModel model;
        ServerChannelModel tree;
        IRCConnectionManager mgr;
        settings.remove(QStringLiteral("ignore/migrated"));
        settings.remove(QStringLiteral("ignore/list"));
        settings.remove(QStringLiteral("ignore/entries"));
        settings.remove(QStringLiteral("adv/ctcpReplies"));
        mgr.setSettings(&settings);
        mgr.setMessageModel(&model);
        mgr.setServerChannelModel(&tree);

        auto *conn = new IrcConnectionTestable;
        conn->setNickname(QStringLiteral("Alice"));
        mgr.m_connections.append(conn);
        mgr.m_connToName.insert(conn, QStringLiteral("alpha"));
        mgr.wireConnection(conn);
        tree.addServer(QStringLiteral("alpha"));
        conn->connectToServer(QStringLiteral("127.0.0.1"), server.serverPort(), false);
        QTRY_VERIFY_WITH_TIMEOUT(server.hasPendingConnections(), 5000);
        QTcpSocket *peer = server.nextPendingConnection();
        QVERIFY(peer);
        QByteArray received;
        auto pump = [&]() {
            QTest::qWait(50);
            received += peer->readAll();
        };
        // The registration burst fills the flood allowance, so replies can be
        // queued behind it. Let the stream settle.
        QTest::qWait(300);
        pump();

        // 1. Default: replies on.
        conn->feedLine(QStringLiteral(":bob!b@h PRIVMSG Alice :\x01VERSION\x01"));
        // 2. CTCP-ignored sender: no reply, no line.
        mgr.addIgnoreTypes(QStringLiteral("carol"), QStringList() << "CTCP");
        conn->feedLine(QStringLiteral(":carol!c@h PRIVMSG Alice :\x01VERSION\x01"));
        conn->feedLine(QStringLiteral(":carol!c@h PRIVMSG Alice :\x01PING 99\x01"));
        // A sender ignored for other types only still gets its reply.
        mgr.addIgnoreTypes(QStringLiteral("frank"), QStringList() << "PRIV");
        conn->feedLine(QStringLiteral(":frank!f@h PRIVMSG Alice :\x01TIME\x01"));
        // 3. Preference off: nobody gets a reply, but the request is shown.
        settings.setBool(QStringLiteral("adv/ctcpReplies"), false);
        conn->feedLine(QStringLiteral(":dave!d@h PRIVMSG Alice :\x01VERSION\x01"));
        conn->feedLine(QStringLiteral(":dave!d@h PRIVMSG Alice :\x01PING 7\x01"));
        // 4. Back on: erin is answered. It arrives after everything above, so
        // once it is here the earlier (absent) replies would have been too.
        settings.setBool(QStringLiteral("adv/ctcpReplies"), true);
        conn->feedLine(QStringLiteral(":erin!e@h PRIVMSG Alice :\x01PING 42\x01"));

        QTRY_VERIFY_WITH_TIMEOUT((pump(), received.contains("NOTICE erin :\x01PING 42\x01")), 8000);
        QTRY_VERIFY_WITH_TIMEOUT((pump(), received.contains("NOTICE frank :\x01TIME")), 8000);
        QVERIFY(received.contains("NOTICE bob :\x01VERSION NUchat"));
        QVERIFY(!received.contains("NOTICE carol"));
        QVERIFY(!received.contains("NOTICE dave"));

        QVERIFY(!historyHas(mgr, QStringLiteral("alpha"), QStringLiteral("alpha"),
                            QStringLiteral("from carol")));
        QVERIFY(historyHas(mgr, QStringLiteral("alpha"), QStringLiteral("alpha"),
                           QStringLiteral("CTCP VERSION from dave")));
        QVERIFY(historyHas(mgr, QStringLiteral("alpha"), QStringLiteral("alpha"),
                           QStringLiteral("CTCP PING from dave: 7")));
        QVERIFY(historyHas(mgr, QStringLiteral("alpha"), QStringLiteral("alpha"),
                           QStringLiteral("CTCP VERSION from bob")));
    }

    void testSaveBufferWritesPlainTextWithTimestamps()
    {
        IRCConnectionManager mgr;
        mgr.m_activeServer = QStringLiteral("alpha");
        mgr.m_activeChannel = QStringLiteral("#chan");
        mgr.appendToChannel(QStringLiteral("alpha"), QStringLiteral("#chan"),
                            QStringLiteral("chat"),
                            QStringLiteral("<bob> \x02" "bold\x02 and \x03" "04,01red\x03 text"));
        mgr.appendToChannel(QStringLiteral("alpha"), QStringLiteral("#chan"),
                            QStringLiteral("embed"),
                            QStringLiteral("<img src=\"file:///x.png\">"));
        mgr.appendToChannel(QStringLiteral("alpha"), QStringLiteral("#chan"),
                            QStringLiteral("action"), QStringLiteral("* bob waves"));

        const QString text = mgr.bufferPlainText(QStringLiteral("alpha"), QStringLiteral("#chan"));
        const QStringList lines = text.split('\n', Qt::SkipEmptyParts);
        QCOMPARE(lines.size(), 2); // the image embed is left out
        static const QRegularExpression stamp(
            QStringLiteral("^\\[\\d{4}-\\d{2}-\\d{2} \\d{2}:\\d{2}:\\d{2}\\] "));
        QVERIFY2(stamp.match(lines.at(0)).hasMatch(), qPrintable(lines.at(0)));
        QVERIFY2(lines.at(0).endsWith(QStringLiteral("<bob> bold and red text")), qPrintable(lines.at(0)));
        QVERIFY(lines.at(1).endsWith(QStringLiteral("* bob waves")));

        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath(QStringLiteral("saved.txt"));
        QCOMPARE(mgr.saveActiveBuffer(QUrl::fromLocalFile(path)), QString());
        QFile f(path);
        QVERIFY(f.open(QIODevice::ReadOnly));
        // Save uses QIODevice::Text, so the file has CRLF on Windows.
        QCOMPARE(QString::fromUtf8(f.readAll()).replace("\r\n", "\n"), text);
        QCOMPARE(mgr.localPath(QUrl::fromLocalFile(path)), path);
        QCOMPARE(mgr.activeBufferFileName(), QStringLiteral("alpha-#chan.txt"));
        QVERIFY(!mgr.saveActiveBuffer(QUrl::fromLocalFile(dir.filePath("no/such/dir/x.txt"))).isEmpty());
    }

    void testNotifyListPerNetwork()
    {
        Settings settings;
        MessageModel model;
        ServerChannelModel tree;
        IRCConnectionManager mgr;
        settings.remove(QStringLiteral("notify/list"));
        settings.remove(QStringLiteral("notify/networks"));
        mgr.setSettings(&settings);
        mgr.setMessageModel(&model);
        mgr.setServerChannelModel(&tree);
        IrcConnection *conn = attach(mgr, tree, QStringLiteral("alpha"));
        attach(mgr, tree, QStringLiteral("beta"));
        mgr.m_activeServer = QStringLiteral("alpha");
        mgr.m_activeChannel = QStringLiteral("alpha");
        model.setBufferContext(QStringLiteral("alpha"), QStringLiteral("alpha"));
        QSignalSpy changed(&mgr, &IRCConnectionManager::notifyListChanged);

        QVERIFY(mgr.addNotify(QStringLiteral("Bob"), QString()));
        QVERIFY(!mgr.addNotify(QStringLiteral("bob"), QString())); // already there
        QVERIFY(mgr.addNotify(QStringLiteral("carol"), QStringLiteral("beta")));
        QVERIFY(!mgr.addNotify(QStringLiteral("two words"), QString()));
        QCOMPARE(mgr.notifyNicksFor(QStringLiteral("alpha")), QStringList{"Bob"});
        QCOMPARE(mgr.notifyNicksFor(QStringLiteral("BETA")), (QStringList{"Bob", "carol"}));
        QVERIFY(changed.count() >= 2);
        QVERIFY(mgr.notifyNetworkNames().contains(QStringLiteral("beta")));

        // Slash command: current network by default, * for all, -nick removes.
        auto run = [&](const QString &args) {
            return mgr.handleSlashCommand(conn, QStringLiteral("alpha"),
                                          QStringLiteral("NOTIFY"), args);
        };
        QVERIFY(run(QStringLiteral("dave,erin")));
        QCOMPARE(mgr.notifyNicksFor(QStringLiteral("alpha")), (QStringList{"Bob", "dave", "erin"}));
        QVERIFY(!mgr.notifyNicksFor(QStringLiteral("beta")).contains(QStringLiteral("dave")));
        QVERIFY(run(QStringLiteral("frank *")));
        QVERIFY(mgr.notifyNicksFor(QStringLiteral("beta")).contains(QStringLiteral("frank")));
        QVERIFY(run(QStringLiteral("-erin")));
        QVERIFY(!mgr.notifyNicksFor(QStringLiteral("alpha")).contains(QStringLiteral("erin")));
        QVERIFY(run(QStringLiteral("-carol beta")));
        QVERIFY(settings.value(QStringLiteral("notify/networks")).toMap().value("beta").isNull());
        QVERIFY(run(QString()));
        QVERIFY(modelText(model).contains(QStringLiteral("dave  [alpha]  unknown")));
        QVERIFY(modelText(model).contains(QStringLiteral("frank  [all networks]")));

        const QVariantList entries = mgr.notifyEntries();
        QCOMPARE(entries.size(), 3); // Bob, frank (all), dave (alpha)
        settings.remove(QStringLiteral("notify/list"));
        settings.remove(QStringLiteral("notify/networks"));
    }

    void testNotifyStatusFromMonitorAndIson()
    {
        Settings settings;
        MessageModel model;
        ServerChannelModel tree;
        IRCConnectionManager mgr;
        settings.remove(QStringLiteral("notify/networks"));
        settings.setValue(QStringLiteral("notify/list"), QStringList{"bob", "carol"});
        settings.remove(QStringLiteral("notify/notifyList"));
        mgr.setSettings(&settings);
        mgr.setMessageModel(&model);
        mgr.setServerChannelModel(&tree);
        IrcConnection *conn = attach(mgr, tree, QStringLiteral("alpha"));
        QSignalSpy desktop(&mgr, &IRCConnectionManager::notifyUser);

        // 731 for a nick never seen online is not news.
        emitNumeric(conn, 731, QStringList(), QStringLiteral("carol"));
        QVERIFY(!historyHas(mgr, "alpha", "alpha", QStringLiteral("carol is offline")));
        emitNumeric(conn, 730, QStringList(), QStringLiteral("bob!b@host.example"));
        QVERIFY(historyHas(mgr, "alpha", "alpha",
                           QStringLiteral("Notify: bob (b@host.example) is online on alpha")));
        QCOMPARE(desktop.count(), 1);
        QCOMPARE(desktop.at(0).at(1).toString(), QStringLiteral("bob is online on alpha"));
        // Repeated status: nothing new.
        emitNumeric(conn, 730, QStringList(), QStringLiteral("bob!b@host.example"));
        QCOMPARE(desktop.count(), 1);
        QVariantMap bob = mgr.notifyEntries().at(0).toMap();
        QCOMPARE(bob.value("status").toString(), QStringLiteral("online"));
        QCOMPARE(bob.value("onlineOn").toString(), QStringLiteral("alpha"));
        QCOMPARE(mgr.notifyEntries().at(1).toMap().value("status").toString(),
                 QStringLiteral("offline"));
        emitNumeric(conn, 731, QStringList(), QStringLiteral("bob"));
        QVERIFY(historyHas(mgr, "alpha", "alpha", QStringLiteral("Notify: bob is offline on alpha")));
        QCOMPARE(desktop.count(), 1); // only coming online notifies

        // The desktop notification can be turned off.
        settings.setBool(QStringLiteral("notify/notifyList"), false);
        emitNumeric(conn, 730, QStringList(), QStringLiteral("bob"));
        QCOMPARE(desktop.count(), 1);
        settings.remove(QStringLiteral("notify/notifyList"));

        // 732/733: the server's own list.
        emitNumeric(conn, 732, QStringList(), QStringLiteral("bob,carol"));
        emitNumeric(conn, 733, QStringList(), QStringLiteral("End of MONITOR list"));
        QVERIFY(historyHas(mgr, "alpha", "alpha", QStringLiteral("Server MONITOR list: bob, carol")));

        // ISON: our own poll's reply is consumed, a typed /ISON is shown.
        mgr.m_notify[conn].isonPending = 1;
        emitNumeric(conn, 303, QStringList(), QStringLiteral("carol"));
        QVERIFY(historyHas(mgr, "alpha", "alpha", QStringLiteral("Notify: carol is online on alpha")));
        QVERIFY(historyHas(mgr, "alpha", "alpha", QStringLiteral("Notify: bob is offline on alpha")));
        QCOMPARE(mgr.m_notify[conn].isonPending, 0);
        QCOMPARE(desktop.count(), 2);

        // Removing a nick forgets its status.
        QVERIFY(mgr.removeNotify(QStringLiteral("CAROL"), QString()));
        QCOMPARE(mgr.notifyEntries().size(), 1);
        QVERIFY(mgr.m_notify[conn].online.isEmpty());
        settings.remove(QStringLiteral("notify/list"));
    }

    void testNotifyStartsWithMonitorOrIson()
    {
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost, 0));
        Settings settings;
        MessageModel model;
        ServerChannelModel tree;
        IRCConnectionManager mgr;
        settings.remove(QStringLiteral("notify/networks"));
        settings.setValue(QStringLiteral("notify/list"), QStringList{"bob", "carol", "dave"});
        mgr.setSettings(&settings);
        mgr.setMessageModel(&model);
        mgr.setServerChannelModel(&tree);

        auto open = [&](const QString &name) {
            auto *conn = new IrcConnectionTestable;
            conn->setNickname(QStringLiteral("Alice"));
            mgr.m_connections.append(conn);
            mgr.m_connToName.insert(conn, name);
            mgr.wireConnection(conn);
            tree.addServer(name);
            conn->connectToServer(QStringLiteral("127.0.0.1"), server.serverPort(), false);
            return conn;
        };
        IrcConnectionTestable *mon = open(QStringLiteral("alpha"));
        QTRY_VERIFY_WITH_TIMEOUT(server.hasPendingConnections(), 5000);
        QTcpSocket *monPeer = server.nextPendingConnection();
        IrcConnectionTestable *ison = open(QStringLiteral("beta"));
        QTRY_VERIFY_WITH_TIMEOUT(server.hasPendingConnections(), 5000);
        QTcpSocket *isonPeer = server.nextPendingConnection();
        QVERIFY(monPeer && isonPeer);
        QByteArray monRx, isonRx;
        auto pump = [&]() {
            QTest::qWait(50);
            monRx += monPeer->readAll();
            isonRx += isonPeer->readAll();
        };
        QTest::qWait(300);
        pump();

        mon->feedLine(QStringLiteral(":srv 001 Alice :Welcome"));
        ison->feedLine(QStringLiteral(":srv 001 Alice :Welcome"));
        // Nothing is sent before the end of the MOTD.
        mon->feedLine(QStringLiteral(":srv 005 Alice MONITOR=2 :are supported by this server"));
        pump();
        QVERIFY(!monRx.contains("MONITOR"));
        mon->feedLine(QStringLiteral(":srv 376 Alice :End of /MOTD command."));
        ison->feedLine(QStringLiteral(":srv 422 Alice :MOTD File is missing"));
        QTRY_VERIFY_WITH_TIMEOUT((pump(), monRx.contains("MONITOR + bob,carol")), 8000);
        QTRY_VERIFY_WITH_TIMEOUT((pump(), isonRx.contains("ISON bob carol dave")), 8000);
        QVERIFY(monRx.contains("MONITOR C\r\n"));
        QVERIFY(!monRx.contains("dave"));        // over the server's limit of 2
        QVERIFY(!isonRx.contains("MONITOR"));
        QVERIFY(historyHas(mgr, "alpha", "alpha", QStringLiteral("at most 2 nicks; not watching dave")));

        // A new entry goes out right away on the MONITOR server.
        QVERIFY(mgr.addNotify(QStringLiteral("erin"), QStringLiteral("alpha")));
        QTRY_VERIFY_WITH_TIMEOUT((pump(), monRx.contains("MONITOR + erin")), 8000);
        QVERIFY(mgr.removeNotify(QStringLiteral("erin"), QStringLiteral("alpha")));
        QTRY_VERIFY_WITH_TIMEOUT((pump(), monRx.contains("MONITOR - erin")), 8000);
        settings.remove(QStringLiteral("notify/list"));
        settings.remove(QStringLiteral("notify/networks"));
    }

    // echo-message: our lines are shown once, from the server's echo.
    void testEchoMessageShowsServerEchoOnly()
    {
        Settings settings;
        MessageModel model;
        ServerChannelModel tree;
        IRCConnectionManager mgr;
        mgr.setSettings(&settings);
        mgr.setMessageModel(&model);
        mgr.setServerChannelModel(&tree);
        auto *conn = static_cast<IrcConnectionTestable *>(attach(mgr, tree, QStringLiteral("alpha")));
        tree.addChannel(QStringLiteral("alpha"), QStringLiteral("#chan"));
        mgr.m_activeServer = QStringLiteral("alpha");
        mgr.m_activeChannel = QStringLiteral("#chan");
        model.setBufferContext(QStringLiteral("alpha"), QStringLiteral("#chan"));
        auto count = [&](const QString &channel, const QString &needle) {
            int n = 0;
            for (const auto &msg : mgr.m_history.value({QStringLiteral("alpha"), channel}))
                n += msg.text.contains(needle) ? 1 : 0;
            return n;
        };

        // Without the cap the line is echoed locally.
        QVERIFY(mgr.handleSlashCommand(conn, "#chan", "SAY", QStringLiteral("before cap")));
        QCOMPARE(count("#chan", "<Alice> before cap"), 1);

        conn->feedLine(QStringLiteral(":srv CAP Alice ACK :echo-message"));
        QVERIFY(mgr.handleSlashCommand(conn, "#chan", "SAY", QStringLiteral("hello")));
        QVERIFY(mgr.handleSlashCommand(conn, "#chan", "ME", QStringLiteral("waves")));
        mgr.sendMessage(QStringLiteral("#chan"), QStringLiteral("typed line"));
        QCOMPARE(count("#chan", "hello"), 0);
        QCOMPARE(count("#chan", "waves"), 0);
        QCOMPARE(count("#chan", "typed line"), 0);
        conn->feedLine(QStringLiteral("@time=2026-01-01T00:00:00.000Z :Alice!a@h PRIVMSG #chan :hello"));
        conn->feedLine(QStringLiteral(":Alice!a@h PRIVMSG #chan :\x01" "ACTION waves\x01"));
        QCOMPARE(count("#chan", "<Alice> hello"), 1);
        QCOMPARE(count("#chan", "* Alice waves"), 1);

        // A private message's echo goes to the recipient's query, redacted.
        QVERIFY(mgr.handleSlashCommand(conn, "#chan", "MSG", QStringLiteral("NickServ IDENTIFY hunter2")));
        conn->feedLine(QStringLiteral(":Alice!a@h PRIVMSG NickServ :IDENTIFY hunter2"));
        QCOMPARE(count("NickServ", "IDENTIFY"), 1);
        QCOMPARE(count("NickServ", "hunter2"), 0);

        // Our own CTCP requests, DCC offers and CTCP replies are not shown.
        conn->feedLine(QStringLiteral(":Alice!a@h PRIVMSG bob :\x01VERSION\x01"));
        conn->feedLine(QStringLiteral(":Alice!a@h PRIVMSG bob :\x01" "DCC SEND f.txt 2130706433 5000 10\x01"));
        conn->feedLine(QStringLiteral(":Alice!a@h NOTICE bob :\x01VERSION NUchat\x01"));
        QCOMPARE(count("alpha", "from Alice"), 0);
        QCOMPARE(count("alpha", "DCC SEND offer"), 0);
        QCOMPARE(count("alpha", "VERSION NUchat"), 0);
        // A notice we sent is shown as sent to its target.
        conn->feedLine(QStringLiteral(":Alice!a@h NOTICE #chan :heads up"));
        conn->feedLine(QStringLiteral(":Alice!a@h NOTICE carol :psst"));
        QCOMPARE(count("#chan", "-Alice- heads up"), 1);
        QCOMPARE(count("alpha", "->carol- psst"), 1);
    }

    void testJoinShowsAccountAndAwayLookup()
    {
        Settings settings;
        MessageModel model;
        ServerChannelModel tree;
        IRCConnectionManager mgr;
        mgr.setSettings(&settings);
        mgr.setMessageModel(&model);
        mgr.setServerChannelModel(&tree);
        auto *conn = static_cast<IrcConnectionTestable *>(attach(mgr, tree, QStringLiteral("alpha")));
        mgr.m_activeServer = QStringLiteral("alpha");
        mgr.m_activeChannel = QStringLiteral("#chan");
        conn->feedLine(QStringLiteral(":srv CAP Alice ACK :extended-join account-notify away-notify"));
        QSignalSpy info(&mgr, &IRCConnectionManager::userInfoChanged);

        conn->feedLine(QStringLiteral(":bob!b@h JOIN #chan bobacct :Bob"));
        conn->feedLine(QStringLiteral(":carol!c@h JOIN #chan * :Carol"));
        QVERIFY(historyHas(mgr, "alpha", "#chan", QStringLiteral("bob has joined #chan (account: bobacct)")));
        QVERIFY(historyHas(mgr, "alpha", "#chan", QStringLiteral("carol has joined #chan")));
        QVERIFY(!historyHas(mgr, "alpha", "#chan", QStringLiteral("carol has joined #chan (")));
        QCOMPARE(mgr.nickAccount(QStringLiteral("Bob")), QStringLiteral("bobacct"));

        const int before = mgr.userInfoRevision();
        conn->feedLine(QStringLiteral(":carol!c@h AWAY :lunch"));
        QVERIFY(mgr.isNickAway(QStringLiteral("carol")));
        QCOMPARE(mgr.nickAwayMessage(QStringLiteral("carol")), QStringLiteral("lunch"));
        QVERIFY(!mgr.isNickAway(QStringLiteral("bob")));
        QTRY_VERIFY(mgr.userInfoRevision() > before);
        QVERIFY(info.count() >= 1); // a burst of changes is one update
    }

    // WHO after joining: queued one channel at a time, WHOX when offered,
    // and the replies are not shown.
    void testWhoOnJoinIsQueuedAndHidden()
    {
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost, 0));
        Settings settings;
        MessageModel model;
        ServerChannelModel tree;
        IRCConnectionManager mgr;
        settings.remove(QStringLiteral("irc/whoOnJoin"));
        settings.remove(QStringLiteral("notify/list"));
        settings.remove(QStringLiteral("notify/networks"));
        settings.setBool(QStringLiteral("ui/tabsInBackground"), true);
        mgr.setSettings(&settings);
        mgr.setMessageModel(&model);
        mgr.setServerChannelModel(&tree);
        auto *conn = new IrcConnectionTestable;
        conn->setNickname(QStringLiteral("Alice"));
        mgr.m_connections.append(conn);
        mgr.m_connToName.insert(conn, QStringLiteral("alpha"));
        mgr.wireConnection(conn);
        tree.addServer(QStringLiteral("alpha"));
        conn->connectToServer(QStringLiteral("127.0.0.1"), server.serverPort(), false);
        QTRY_VERIFY_WITH_TIMEOUT(server.hasPendingConnections(), 5000);
        QTcpSocket *peer = server.nextPendingConnection();
        QVERIFY(peer);
        QByteArray rx;
        auto pump = [&]() {
            QTest::qWait(50);
            rx += peer->readAll();
        };
        QTest::qWait(300);
        pump();
        conn->feedLine(QStringLiteral(":srv 001 Alice :Welcome"));
        conn->feedLine(QStringLiteral(":srv 005 Alice WHOX :are supported by this server"));
        conn->feedLine(QStringLiteral(":srv CAP Alice ACK :away-notify"));
        for (const char *ch : {"#a", "#b"}) {
            const QString c = QString::fromLatin1(ch);
            conn->feedLine(":Alice!a@h JOIN " + c);
            conn->feedLine(":srv 353 Alice = " + c + " :Alice bob carol");
            conn->feedLine(":srv 366 Alice " + c + " :End of /NAMES list.");
        }
        QTRY_VERIFY_WITH_TIMEOUT((pump(), rx.contains("WHO #a %tcnuhfa,152")), 8000);
        pump();
        QVERIFY(!rx.contains("WHO #b")); // waits for #a to finish
        conn->feedLine(QStringLiteral(":srv 354 Alice 152 #a b b.host bob G bobacct"));
        conn->feedLine(QStringLiteral(":srv 354 Alice 152 #a c c.host carol H 0"));
        conn->feedLine(QStringLiteral(":srv 315 Alice #a :End of /WHO list."));
        QVERIFY(conn->isAway(QStringLiteral("bob")));
        QCOMPARE(conn->accountFor(QStringLiteral("bob")), QStringLiteral("bobacct"));
        QTRY_VERIFY_WITH_TIMEOUT((pump(), rx.contains("WHO #b %tcnuhfa,152")), 8000);
        QVERIFY(!historyHas(mgr, "alpha", "alpha", QStringLiteral("bob")));
        QVERIFY(!historyHas(mgr, "alpha", "alpha", QStringLiteral("End of WHO")));

        // A WHO the user typed is shown as usual.
        conn->feedLine(QStringLiteral(":srv 315 Alice #b :End of /WHO list."));
        conn->feedLine(QStringLiteral(":srv 352 Alice #zzz z z.host srv zed H :0 Zed Z"));
        conn->feedLine(QStringLiteral(":srv 315 Alice #zzz :End of /WHO list."));
        QVERIFY(historyHas(mgr, "alpha", "alpha", QStringLiteral("WHO #zzz: zed (z@z.host) H Zed Z")));
        QVERIFY(historyHas(mgr, "alpha", "alpha", QStringLiteral("End of WHO list for #zzz")));
        QVERIFY(!historyHas(mgr, "alpha", "alpha", QStringLiteral("End of WHO list for #a")));
        settings.remove(QStringLiteral("ui/tabsInBackground"));
    }

    void testIdentAnswerFormat()
    {
        IdentServer ident;
        ident.setLookup([](quint16 l, quint16 r, const QHostAddress &) {
            return (l == 6191 && r == 6697) ? QStringLiteral("al ice:\r\n") : QString();
        });
        const QHostAddress peer(QStringLiteral("127.0.0.1"));
        QCOMPARE(ident.answer(QStringLiteral("6191 , 6697"), peer),
                 QStringLiteral("6191 , 6697 : USERID : UNIX : alice"));
        QCOMPARE(ident.answer(QStringLiteral(" 6191,6697 "), peer),
                 QStringLiteral("6191 , 6697 : USERID : UNIX : alice"));
        QCOMPARE(ident.answer(QStringLiteral("6191 , 23"), peer),
                 QStringLiteral("6191 , 23 : ERROR : NO-USER"));
        QCOMPARE(ident.answer(QStringLiteral("0 , 23"), peer),
                 QStringLiteral("0 , 23 : ERROR : INVALID-PORT"));
        QCOMPARE(ident.answer(QStringLiteral("hello"), peer),
                 QStringLiteral("0 , 0 : ERROR : INVALID-PORT"));
        QCOMPARE(ident.answer(QStringLiteral("99999 , 1"), peer),
                 QStringLiteral("99999 , 1 : ERROR : INVALID-PORT"));
    }

    // The ident server answers for our own connection, and only to the
    // server that connection goes to.
    void testIdentAnswersForOwnConnectionOnly()
    {
        QTcpServer ircd;
        QVERIFY(ircd.listen(QHostAddress::LocalHost, 0));
        Settings settings;
        MessageModel model;
        ServerChannelModel tree;
        IRCConnectionManager mgr;
        settings.remove(QStringLiteral("identd/enabled"));
        mgr.setSettings(&settings);
        mgr.setMessageModel(&model);
        mgr.setServerChannelModel(&tree);
        QVERIFY(!mgr.identdRunning()); // off by default
        auto *conn = new IrcConnectionTestable;
        conn->setNickname(QStringLiteral("Alice"));
        conn->setUser(QStringLiteral("aliceid"), QStringLiteral("Alice"));
        mgr.m_connections.append(conn);
        mgr.m_connToName.insert(conn, QStringLiteral("alpha"));
        mgr.wireConnection(conn);
        tree.addServer(QStringLiteral("alpha"));
        conn->connectToServer(QStringLiteral("127.0.0.1"), ircd.serverPort(), false);
        QTRY_VERIFY_WITH_TIMEOUT(ircd.hasPendingConnections(), 5000);
        QTcpSocket *peer = ircd.nextPendingConnection();
        QVERIFY(peer);
        const quint16 ourPort = conn->socketLocalPort();
        QCOMPARE(peer->peerPort(), ourPort);

        QCOMPARE(mgr.identFor(ourPort, ircd.serverPort(), QHostAddress(QStringLiteral("127.0.0.1"))),
                 QStringLiteral("aliceid"));
        QVERIFY(mgr.identFor(ourPort, ircd.serverPort(), QHostAddress(QStringLiteral("192.0.2.9"))).isEmpty());
        QVERIFY(mgr.identFor(ourPort, 1, QHostAddress(QStringLiteral("127.0.0.1"))).isEmpty());

        // Over TCP, on a free port.
        IdentServer ident;
        ident.setLookup([&mgr](quint16 l, quint16 r, const QHostAddress &a) { return mgr.identFor(l, r, a); });
        QCOMPARE(ident.start(0), QString());
        QVERIFY(ident.isRunning());
        auto ask = [&](const QByteArray &q) {
            QTcpSocket s;
            s.connectToHost(QHostAddress::LocalHost, ident.port());
            if (!s.waitForConnected(3000)) return QByteArray("no connect");
            s.write(q);
            QByteArray got;
            QElapsedTimer t; t.start();
            while (!got.contains('\n') && t.elapsed() < 3000) {
                QTest::qWait(20);
                got += s.readAll();
            }
            return got;
        };
        QCOMPARE(ask(QByteArray::number(ourPort) + " , " + QByteArray::number(ircd.serverPort()) + "\r\n"),
                 QByteArray::number(ourPort) + " , " + QByteArray::number(ircd.serverPort()) +
                     " : USERID : UNIX : aliceid\r\n");
        QVERIFY(ask("1 , 2\r\n").contains("NO-USER"));
        ident.stop();
        QVERIFY(!ident.isRunning());
    }

    void testDccChatOfferNeedsAcceptAndRoutesToTab()
    {
        MessageModel model;
        ServerChannelModel tree;
        DccManager dcc;
        IRCConnectionManager mgr;
        mgr.setMessageModel(&model);
        mgr.setServerChannelModel(&tree);
        mgr.setDccManager(&dcc);
        auto *conn = static_cast<IrcConnectionTestable *>(
            attach(mgr, tree, QStringLiteral("alpha")));
        mgr.m_activeServer = QStringLiteral("alpha");
        mgr.m_activeChannel = QStringLiteral("alpha");
        QSignalSpy offered(&mgr, &IRCConnectionManager::dccChatOffered);

        // 8.8.8.8:5000, public: offered, not connected.
        conn->feedLine(QStringLiteral(":bob!b@h PRIVMSG Alice :\x01" "DCC CHAT chat 134744072 5000\x01"));
        QCOMPARE(offered.count(), 1);
        QVERIFY(historyHas(mgr, "alpha", "alpha", "DCC CHAT offer from bob"));
        const QString id = dcc.chatId("alpha", "bob");
        QVERIFY(!id.isEmpty());
        QCOMPARE(dcc.chat(id)->state, DccChat::Offered);
        QVERIFY(!tree.hasChannel("alpha", "=bob"));

        // Loopback offer: refused and said so.
        conn->feedLine(QStringLiteral(":carol!c@h PRIVMSG Alice :\x01" "DCC CHAT chat 2130706433 5000\x01"));
        QCOMPARE(offered.count(), 1);
        QVERIFY(historyHas(mgr, "alpha", "alpha", "Ignored DCC CHAT offer from carol"));
        QVERIFY(dcc.chatId("alpha", "carol").isEmpty());

        // DCC-ignored sender: nothing at all.
        mgr.addIgnoreTypes(QStringLiteral("dave"), QStringList() << "DCC");
        conn->feedLine(QStringLiteral(":dave!d@h PRIVMSG Alice :\x01" "DCC CHAT chat 134744072 5001\x01"));
        QCOMPARE(offered.count(), 1);
        QVERIFY(dcc.chatId("alpha", "dave").isEmpty());

        // Text typed in an unconnected "=bob" tab never reaches the server.
        mgr.m_activeChannel = QStringLiteral("=bob");
        mgr.sendMessage(QStringLiteral("=bob"), QStringLiteral("secret"));
        QVERIFY(historyHas(mgr, "alpha", "=bob", "is not connected"));

        // /DCC CLOSE declines the offer.
        mgr.handleSlashCommand(conn, QStringLiteral("=bob"), QStringLiteral("DCC"),
                               QStringLiteral("CLOSE bob"));
        QVERIFY(dcc.chatId("alpha", "bob").isEmpty());
        QVERIFY(historyHas(mgr, "alpha", "alpha", "DCC CHAT with bob ended"));
        // Offering needs a registered connection.
        mgr.handleSlashCommand(conn, QStringLiteral("alpha"), QStringLiteral("DCC"),
                               QStringLiteral("CHAT bob"));
        QVERIFY(historyHas(mgr, "alpha", "alpha", "DCC CHAT needs a connection"));
    }

    void testDccChatOfferEndToEnd()
    {
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost, 0));
        QSettings().remove(QStringLiteral("conn"));
        QSettings().setValue(QStringLiteral("dcc/ipMethodIndex"), 0);
        QSettings().setValue(QStringLiteral("dcc/portLow"), 0);
        QSettings().setValue(QStringLiteral("dcc/portHigh"), 0);

        DccManager dcc;
        MessageModel model;
        ServerChannelModel tree;
        IRCConnectionManager mgr;
        mgr.setMessageModel(&model);
        mgr.setServerChannelModel(&tree);
        mgr.setDccManager(&dcc);

        auto *conn = new IrcConnectionTestable;
        conn->setNickname(QStringLiteral("Alice"));
        mgr.m_connections.append(conn);
        mgr.m_connToName.insert(conn, QStringLiteral("alpha"));
        mgr.wireConnection(conn);
        tree.addServer(QStringLiteral("alpha"));
        conn->connectToServer(QStringLiteral("127.0.0.1"), server.serverPort(), false);
        QTRY_VERIFY_WITH_TIMEOUT(server.hasPendingConnections(), 5000);
        QTcpSocket *ircPeer = server.nextPendingConnection();
        QVERIFY(ircPeer);
        conn->feedLine(QStringLiteral(":srv 001 Alice :Welcome"));
        QVERIFY(conn->isConnected());
        mgr.m_activeServer = QStringLiteral("alpha");
        mgr.m_activeChannel = QStringLiteral("alpha");

        QByteArray received;
        mgr.handleSlashCommand(conn, QStringLiteral("alpha"), QStringLiteral("DCC"),
                               QStringLiteral("CHAT bob"));
        QTRY_VERIFY_WITH_TIMEOUT((received += ircPeer->readAll(),
                                  received.contains("PRIVMSG bob :\x01" "DCC CHAT chat 2130706433 ")),
                                 8000);
        QVERIFY(tree.hasChannel(QStringLiteral("alpha"), QStringLiteral("=bob")));
        const int at = received.indexOf("DCC CHAT chat 2130706433 ") + 25;
        const quint16 port = received.mid(at, received.indexOf('\x01', at) - at).toUShort();
        QVERIFY(port != 0);

        QTcpSocket bob;
        bob.connectToHost(QHostAddress::LocalHost, port);
        QVERIFY(bob.waitForConnected(3000));
        QTRY_VERIFY(historyHas(mgr, "alpha", "=bob", "DCC CHAT connected to bob"));
        bob.write("hello there\n\x01" "ACTION waves\x01\n");
        QTRY_VERIFY(historyHas(mgr, "alpha", "=bob", "<bob> hello there"));
        QTRY_VERIFY(historyHas(mgr, "alpha", "=bob", "* bob waves"));

        mgr.m_activeChannel = QStringLiteral("=bob");
        model.setBufferContext(QStringLiteral("alpha"), QStringLiteral("=bob"));
        mgr.sendMessage(QStringLiteral("=bob"), QStringLiteral("hi bob"));
        mgr.sendMessage(QStringLiteral("=bob"), QStringLiteral("/me grins"));
        QByteArray got;
        QTRY_VERIFY((got += bob.readAll(), got.contains("\x01" "ACTION grins\x01\n")));
        QVERIFY(got.startsWith("hi bob\n"));
        QVERIFY(historyHas(mgr, "alpha", "=bob", "<Alice> hi bob"));
        // Nothing went through the IRC server.
        received += ircPeer->readAll();
        QVERIFY(!received.contains("hi bob"));

        // Closing the tab ends the chat.
        mgr.closeChannel(QStringLiteral("alpha"), QStringLiteral("=bob"));
        QTRY_COMPARE(bob.state(), QAbstractSocket::UnconnectedState);
        QVERIFY(dcc.chatId("alpha", "bob").isEmpty());
        received += ircPeer->readAll();
        QVERIFY(!received.contains("PART"));
        QSettings().remove(QStringLiteral("dcc"));
    }

    void testDetachedBufferGetsLinesAndSendsAsItsTab()
    {
        MessageModel model;
        ServerChannelModel tree;
        IRCConnectionManager mgr;
        mgr.setMessageModel(&model);
        mgr.setServerChannelModel(&tree);
        auto *conn = static_cast<IrcConnectionTestable *>(
            attach(mgr, tree, QStringLiteral("alpha")));
        tree.addChannel(QStringLiteral("alpha"), QStringLiteral("#a"));
        tree.addChannel(QStringLiteral("alpha"), QStringLiteral("#b"));
        mgr.appendToChannel("alpha", "#a", "chat", "<bob> before detach");

        // Main window shows #b; #a is detached.
        mgr.m_activeServer = QStringLiteral("alpha");
        mgr.m_activeChannel = QStringLiteral("#b");
        model.setBufferContext(QStringLiteral("alpha"), QStringLiteral("#b"));
        auto *det = qobject_cast<MessageModel *>(mgr.detachBuffer("alpha", "#a"));
        QVERIFY(det);
        QCOMPARE(mgr.detachBuffer("alpha", "#a"), det); // one per buffer
        QVERIFY(mgr.isDetached("alpha", "#A"));
        QVERIFY(modelText(*det).contains("before detach"));

        // Incoming lines reach the window, not the main view.
        conn->feedLine(QStringLiteral(":bob!b@h PRIVMSG #a :live line"));
        QVERIFY(modelText(*det).contains("live line"));
        QVERIFY(!modelText(model).contains("live line"));

        // Typing in the window: our line once, in the window; context restored.
        const int before = det->rowCount();
        mgr.sendMessageTo("alpha", "#a", "hello from window");
        QCOMPARE(det->rowCount(), before + 1);
        QVERIFY(modelText(*det).contains("hello from window"));
        QVERIFY(!modelText(model).contains("hello from window"));
        QVERIFY(historyHas(mgr, "alpha", "#a", "hello from window"));
        QCOMPARE(mgr.m_activeChannel, QStringLiteral("#b"));
        QCOMPARE(mgr.m_msgModel, &model);
        // Command output goes to the window too.
        mgr.sendMessageTo("alpha", "#a", "/echo only here");
        QVERIFY(modelText(*det).contains("only here"));
        QVERIFY(!modelText(model).contains("only here"));
        // The server tab takes commands only.
        QVERIFY(mgr.detachBuffer("alpha", "alpha"));
        mgr.sendMessageTo("alpha", "alpha", "plain text");
        QVERIFY(!historyHas(mgr, "alpha", "alpha", "plain text"));

        // Attach releases it; closing a detached tab tells the UI.
        mgr.attachBuffer("alpha", "#a");
        QVERIFY(!mgr.isDetached("alpha", "#a"));
        QVERIFY(mgr.detachBuffer("alpha", "#a"));
        QSignalSpy gone(&mgr, &IRCConnectionManager::detachedBufferClosed);
        mgr.closeChannel("alpha", "#a");
        QCOMPARE(gone.count(), 1);
        QCOMPARE(gone.at(0).at(1).toString(), QStringLiteral("#a"));
        QVERIFY(!mgr.isDetached("alpha", "#a"));
        mgr.closeServer("alpha");
        QCOMPARE(gone.count(), 2); // the server tab's window
    }

private:
    QScopedPointer<QTemporaryDir> m_tempDir;
};

QTEST_MAIN(ManagerRoutingTest)
#include "test_managerrouting.moc"
