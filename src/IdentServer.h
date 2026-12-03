#pragma once

#include <QHostAddress>
#include <QObject>
#include <QString>
#include <functional>

class QTcpServer;
class QTcpSocket;

// Minimal identd (RFC 1413). Answers only for NUchat's own IRC connections:
// the lookup is asked for (local port, remote port, querying address) and
// returns the ident username, or an empty string for "NO-USER". Off unless
// started. Port 113 needs privileges; see docs/MENUS.md.
class IdentServer : public QObject {
  Q_OBJECT
public:
  using Lookup = std::function<QString(quint16 localPort, quint16 remotePort,
                                       const QHostAddress &peer)>;

  explicit IdentServer(QObject *parent = nullptr);
  ~IdentServer() override;

  void setLookup(Lookup lookup) { m_lookup = std::move(lookup); }
  // Empty string on success, else why it could not listen.
  QString start(quint16 port);
  void stop();
  bool isRunning() const;
  quint16 port() const;

  // One query line -> the reply line (without CRLF). Exposed for tests.
  QString answer(const QString &query, const QHostAddress &peer) const;

  static constexpr int kMaxClients = 8;
  static constexpr int kTimeoutMs = 10000;
  static constexpr int kMaxLine = 128;

signals:
  void queried(const QString &query, const QString &reply, const QString &peer);

private:
  void onNewConnection();
  QTcpServer *m_server = nullptr; // IPv4 (AnyIPv4)
  QTcpServer *m_v6 = nullptr;
  void acceptFrom(QTcpServer *server);
  Lookup m_lookup;
  int m_clients = 0;
};
