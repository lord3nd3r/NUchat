#include <QApplication>
#include <QDir>
#include <QFileInfo>
#include <QIcon>
#include <QSize>
#include <QStandardPaths>
#include <QWindow>
#ifdef QT_QUICK_LIB
#include <QQmlApplicationEngine>
#include <QQmlContext>
#endif
#ifdef Q_OS_WIN
#include <windows.h>
#endif

#include "DccManager.h"
#include "IRCConnectionManager.h"
#include "ImageDownloader.h"
#include "IrcConnection.h"
#include "Logger.h"
#include "MessageModel.h"
#include "NotificationManager.h"
#include "PluginManager.h"
#include "ScriptDispatch.h"
#include "ScriptEat.h"
#include "ScriptManager.h"
#include "ServerChannelModel.h"
#include "Settings.h"
#include "ThemeManager.h"
#include "UserPaths.h"
#include "Version.h"
#ifdef HAVE_PYTHON
#include "PythonScriptEngine.h"
#endif
#ifdef HAVE_LUA
#include "LuaScriptEngine.h"
#endif
#ifdef HAVE_HUNSPELL
#include "SpellChecker.h"
#include "SpellHighlighter.h"
#endif

int main(int argc, char *argv[]) {
  QApplication app(argc, argv);
  app.setOrganizationName("NUchat");
  app.setApplicationName("NUchat");
  app.setApplicationVersion(NUCHAT_VERSION);
  app.setDesktopFileName("nuchat");
  
  // Set application icon with multiple sizes for better cross-platform support
  QIcon appIcon;
  appIcon.addFile(":/icons/nuchat-16.png", QSize(16, 16));
  appIcon.addFile(":/icons/nuchat-32.png", QSize(32, 32));
  appIcon.addFile(":/icons/nuchat-48.png", QSize(48, 48));
  appIcon.addFile(":/icons/nuchat-64.png", QSize(64, 64));
  appIcon.addFile(":/icons/nuchat-128.png", QSize(128, 128));
  appIcon.addFile(":/icons/nuchat-256.png", QSize(256, 256));
  appIcon.addFile(":/icons/nuchat.svg"); // Fallback to SVG for scalability
  app.setWindowIcon(appIcon);

  // register types
#ifdef QT_QUICK_LIB
  qmlRegisterSingletonType<Settings>(
      "NUchat", 1, 0, "Settings",
      [](QQmlEngine *, QJSEngine *) -> QObject * { return new Settings(); });
  qmlRegisterType<ThemeManager>("NUchat", 1, 0, "ThemeManager");
  qmlRegisterType<ServerChannelModel>("NUchat", 1, 0, "ServerChannelModel");
  qmlRegisterType<MessageModel>("NUchat", 1, 0, "MessageModel");
#ifdef HAVE_HUNSPELL
  qmlRegisterType<SpellHighlighter>("NUchat", 1, 0, "SpellHighlighter");
  qmlRegisterType<SpellChecker>("NUchat", 1, 0, "SpellChecker");
#endif
#endif

  IRCConnectionManager manager;
  Logger logger;
  ThemeManager themeManager;
  ServerChannelModel treeModel;
  MessageModel msgModel;
  Settings appSettings;
  // Scripting engines must be destroyed before the manager, but after the
  // event loop ends.  Using QObject parent=&manager would crash because
  // QObject children are destroyed in reverse order and the engines
  // reference manager internals.  Instead, destroy them explicitly on
  // aboutToQuit (which fires before stack-allocated objects unwind).
  ScriptManager *scriptMgr = new ScriptManager(&manager);
  PluginManager pluginMgr;
#ifdef HAVE_PYTHON
  PythonScriptEngine *pyEngine = new PythonScriptEngine(&manager, nullptr);
#endif
#ifdef HAVE_LUA
  LuaScriptEngine *luaEngine = new LuaScriptEngine(&manager, nullptr);
#endif

  QObject::connect(&app, &QCoreApplication::aboutToQuit, [&]() {
#ifdef HAVE_LUA
    delete luaEngine;
    luaEngine = nullptr;
#endif
#ifdef HAVE_PYTHON
    delete pyEngine;
    pyEngine = nullptr;
#endif
    delete scriptMgr;
    scriptMgr = nullptr;
  });

  // Wire the manager to our models
  manager.setMessageModel(&msgModel);
  manager.setServerChannelModel(&treeModel);
  logger.setSettings(&appSettings);
  manager.setLogger(&logger);
  manager.setSettings(&appSettings);

  // ── System tray and notifications ──
  NotificationManager notifyMgr;
  notifyMgr.setSettings(&appSettings);

  // Wire notifications: highlights and PMs trigger desktop notifications + sounds
  QObject::connect(
      &manager, &IRCConnectionManager::notifyUser,
      [&notifyMgr](const QString &title, const QString &message,
                   bool isHighlight, bool isPrivate) {
        notifyMgr.notify(title, message, isHighlight, isPrivate);
        notifyMgr.playSound(isHighlight, isPrivate);
      });

  // Update tray icon unread state when unread changes — reflect the real
  // aggregate state so the dot clears when the last unread channel is read
  QObject::connect(&manager, &IRCConnectionManager::unreadStateChanged,
                   [&manager, &notifyMgr, &appSettings]() {
    if (!appSettings.getBool(QStringLiteral("notify/trayUnread"), true)) {
      notifyMgr.clearUnreadState();
      return;
    }
    notifyMgr.setUnreadState(manager.anyUnread(), manager.anyHighlight());
  });

  // Quit from tray context menu
  QObject::connect(&notifyMgr, &NotificationManager::quitRequested,
                   &app, &QApplication::quit);

#ifdef QT_QUICK_LIB
  QQmlApplicationEngine engine;
  // ensure resources compiled into static library are registered
  Q_INIT_RESOURCE(resources);
#endif

  // User script and plugin folders. Preferences > Scripts / Plugins set
  // them (script/directory, plugin/directory); "~" is the home folder. The
  // defaults are ~/.config/NUchat/scripts and ~/.config/NUchat/plugins.
  auto expandHome = [](QString path) {
    path = path.trimmed();
    if (path == QLatin1String("~"))
      return QDir::homePath();
    if (path.startsWith(QLatin1String("~/")) || path.startsWith(QLatin1String("~\\")))
      return QDir::homePath() + path.mid(1);
    return path;
  };
  const QString configDir =
      QStandardPaths::writableLocation(QStandardPaths::ConfigLocation) + "/NUchat";
  // Older builds saved these literal defaults from a read-only field. They
  // mean "the default", which is not ~/.config on macOS or Windows.
  auto configured = [&](const char *key, const char *oldDefault) {
    const QString v = appSettings.value(QLatin1String(key)).toString().trimmed();
    return v == QLatin1String(oldDefault) ? QString() : expandHome(v);
  };
  QString userScriptsDir = configured("script/directory", "~/.config/NUchat/scripts");
  if (userScriptsDir.isEmpty())
    userScriptsDir = configDir + "/scripts";
  QString userPluginsDir = configured("plugin/directory", "~/.config/NUchat/plugins");
  if (userPluginsDir.isEmpty())
    userPluginsDir = configDir + "/plugins";
  QDir().mkpath(userScriptsDir);

  // JS scripts: source tree when developing, install share/ when packaged,
  // and the user scripts folder.
  {
    QStringList jsDirs = ScriptManager::candidateDirectories();
    const QString userAbs = QFileInfo(userScriptsDir).absoluteFilePath();
    if (!jsDirs.contains(userAbs))
      jsDirs << userAbs;
    scriptMgr->loadScripts(jsDirs);
  }

#ifdef HAVE_PYTHON
  // Load Python scripts from the user scripts folder
  pyEngine->loadScripts(userScriptsDir);
#endif

#ifdef HAVE_LUA
  // Load Lua scripts from the user scripts folder
  luaEngine->loadScripts(userScriptsDir);
#endif

#ifdef QT_QUICK_LIB
  engine.rootContext()->setContextProperty("ircManager", &manager);
  engine.rootContext()->setContextProperty("themeManager", &themeManager);
  engine.rootContext()->setContextProperty("treeModel", &treeModel);
  engine.rootContext()->setContextProperty("msgModel", &msgModel);
  engine.rootContext()->setContextProperty("scriptMgr", scriptMgr);
  engine.rootContext()->setContextProperty("pluginMgr", &pluginMgr);
#ifdef HAVE_PYTHON
  engine.rootContext()->setContextProperty("pyEngine", pyEngine);
#endif
#ifdef HAVE_LUA
  engine.rootContext()->setContextProperty("luaEngine", luaEngine);
#endif
  engine.rootContext()->setContextProperty("appSettings", &appSettings);
  // Folders in use this session (the settings apply at the next start).
  engine.rootContext()->setContextProperty("userScriptsDir", userScriptsDir);
  engine.rootContext()->setContextProperty("userPluginsDir", userPluginsDir);
  engine.rootContext()->setContextProperty("homeDir", QDir::homePath());
  engine.rootContext()->setContextProperty(
      "pythonAvailable",
#ifdef HAVE_PYTHON
      true
#else
      false
#endif
  );
  engine.rootContext()->setContextProperty(
      "luaAvailable",
#ifdef HAVE_LUA
      true
#else
      false
#endif
  );
  engine.rootContext()->setContextProperty("notifyMgr", &notifyMgr);
  engine.rootContext()->setContextProperty("imgDownloader",
                                           ImageDownloader::instance());
  // DCC file transfer manager
  DccManager dccManager;
  dccManager.setDownloadDir(dccDownloadDirectory(&appSettings));
  dccManager.setAutoAccept(appSettings.getBool(QStringLiteral("dcc/autoAccept"), false));
  dccManager.setMaxFileSize(dccMaxFileBytes(&appSettings));
  manager.setDccManager(&dccManager);
  engine.rootContext()->setContextProperty("dccManager", &dccManager);
  engine.rootContext()->setContextProperty("appVersion",
                                           QString(NUCHAT_VERSION));
#endif

  // Build tree, install libdir, user config, and the plugin/directory setting.
  pluginMgr.loadPlugins(PluginManager::candidateDirectories(userPluginsDir));

  // when a new connection is added, hook it to plugin and script managers
  QObject::connect(
      &manager, &IRCConnectionManager::clientAdded, [&](IrcConnection *conn) {
        // conn must be captured by value: a [&] capture would reference the
        // outer lambda's parameter, which is gone by the time a line arrives
        QObject::connect(conn, &IrcConnection::rawLineReceived,
                         [&, conn](const QString &msg) {
                           pluginMgr.onMessage(conn, msg);
                           scriptMgr->handleRawServerLine(conn, msg);
                           if (eatSuppressesCore(dispatchScriptServerLine(conn, msg)))
                             conn->eatCurrentLine();
                         });
      });

#ifdef QT_QUICK_LIB
  const QUrl url(QStringLiteral("qrc:/qml/main.qml"));
  QObject::connect(
      &engine, &QQmlApplicationEngine::objectCreated, &app,
      [url](QObject *obj, const QUrl &objUrl) {
        if (!obj && url == objUrl) {
#ifdef Q_OS_WIN
          // WIN32 subsystem has no console — surface the error as a native dialog
          // so the user isn't left with a silently-disappearing process.
          MessageBoxW(
              nullptr,
              L"NUchat could not start because the user interface failed to load.\n\n"
              L"Qt Quick libraries may be missing from the installation directory.\n\n"
              L"Please reinstall NUchat or report this issue.",
              L"NUchat \u2014 Fatal Error",
              MB_ICONERROR | MB_OK);
#endif
          QCoreApplication::exit(-1);
        }
      },
      Qt::QueuedConnection);
  engine.load(url);

  // Pass the top-level window to the notification manager for show/hide
  if (!engine.rootObjects().isEmpty()) {
    QWindow *win = qobject_cast<QWindow *>(engine.rootObjects().first());
    if (win)
      notifyMgr.setWindow(win);
  }
#endif

  // load default theme
  themeManager.loadTheme(":/themes/default.json");

  // Welcome message — no sample data; real data comes from IRC
  msgModel.addMessage("system",
                      "Welcome to NUchat — an open-source IRC client.");
  msgModel.addMessage(
      "system", "Use NUchat → Quick Connect or /join #channel to get started.");

  qDebug() << "starting event loop";
  int res = app.exec();
  qDebug() << "event loop exited" << res;
  return res;
}
