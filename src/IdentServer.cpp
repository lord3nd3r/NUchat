#include "IdentServer.h"

#include <QRegularExpression>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>

IdentServer::IdentServer(QObject *parent) : QObject(parent) {}

IdentServer::~IdentServer() { stop(); }

QString IdentServer::start(quint16 port) {
  stop();
  m_server = new QTcpServer(this);
  // Bind IPv4 first. QHostAddress::Any is the IPv6 dual-stack address, and
  // on Windows that socket is often IPv6-only, so an IPv4 ident query from
  // the IRC server would never be answered.
  if (!m_server->listen(QHostAddress::AnyIPv4, port)) {
    const QString err = m_server->errorString();
    delete m_server;
    m_server = nullptr;
    return err;
  }
  connect(m_server, &QTcpServer::newConnection, this, &IdentServer::onNewConnection);
  m_v6 = new QTcpServer(this);
  if (m_v6->listen(QHostAddress::AnyIPv6, m_server->serverPort())) {
    connect(m_v6, &QTcpServer::newConnection, this, &IdentServer::onNewConnection);
  } else {
    delete m_v6;
    m_v6 = nullptr;
  }
  return QString();
}

void IdentServer::stop() {
  if (m_v6) {
    m_v6->close();
    delete m_v6;
    m_v6 = nullptr;
  }
  if (m_server) {
    m_server->close();
    delete m_server;
    m_server = nullptr;
  }
}

bool IdentServer::isRunning() const { return m_server && m_server->isListening(); }

quint16 IdentServer::port() const { return m_server ? m_server->serverPort() : 0; }

QString IdentServer::answer(const QString &query, const QHostAddress &peer) const {
  static const QRegularExpression re(QStringLiteral("^\\s*(\\d{1,5})\\s*,\\s*(\\d{1,5})\\s*$"));
  const auto m = re.match(query);
  if (!m.hasMatch())
    return QStringLiteral("0 , 0 : ERROR : INVALID-PORT");
  const int local = m.captured(1).toInt();
  const int remote = m.captured(2).toInt();
  const QString ports = QStringLiteral("%1 , %2").arg(local).arg(remote);
  if (local < 1 || local > 65535 || remote < 1 || remote > 65535)
    return ports + QStringLiteral(" : ERROR : INVALID-PORT");
  QString user = m_lookup ? m_lookup(quint16(local), quint16(remote), peer) : QString();
  // An ident is a single token; never let a configured name break the line.
  user.remove(QRegularExpression(QStringLiteral("[\\s:\\x00-\\x1f]")));
  if (user.isEmpty())
    return ports + QStringLiteral(" : ERROR : NO-USER");
  return ports + QStringLiteral(" : USERID : UNIX : ") + user.left(32);
}

void IdentServer::onNewConnection() {
  acceptFrom(qobject_cast<QTcpServer *>(sender()));
}

void IdentServer::acceptFrom(QTcpServer *server) {
  while (server && server->hasPendingConnections()) {
    QTcpSocket *sock = server->nextPendingConnection();
    if (m_clients >= kMaxClients) {
      sock->abort();
      sock->deleteLater();
      continue;
    }
    ++m_clients;
    sock->setParent(this); // outlives stop(); deleted when it disconnects
    auto *timer = new QTimer(sock);
    timer->setSingleShot(true);
    connect(timer, &QTimer::timeout, sock, [sock]() { sock->abort(); });
    timer->start(kTimeoutMs);
    connect(sock, &QTcpSocket::disconnected, this, [this, sock]() {
      --m_clients;
      sock->deleteLater();
    });
    connect(sock, &QTcpSocket::readyRead, this, [this, sock]() {
      if (sock->property("answered").toBool()) {
        sock->readAll();
        return;
      }
      if (!sock->canReadLine()) {
        if (sock->bytesAvailable() > kMaxLine)
          sock->abort();
        return;
      }
      const QString query = QString::fromLatin1(sock->readLine(kMaxLine + 1)).trimmed();
      const QString reply = answer(query, sock->peerAddress());
      sock->setProperty("answered", true);
      emit queried(query, reply, sock->peerAddress().toString());
      sock->write((reply + QStringLiteral("\r\n")).toLatin1());
      sock->disconnectFromHost();
    });
  }
}
