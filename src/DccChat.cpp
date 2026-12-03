#include "DccChat.h"

#include "DccManager.h"
#include "IrcCodec.h"
#include "NetSafety.h"

#include <QNetworkProxy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QUuid>

DccChat::DccChat(QObject *parent) : QObject(parent) {
  id = QUuid::createUuid().toString(QUuid::Id128).left(8);
  m_timer.setSingleShot(true);
  connect(&m_timer, &QTimer::timeout, this, [this]() {
    fail(state == Listening ? QStringLiteral("Timed out waiting for the peer to connect")
                            : QStringLiteral("Connection timed out"));
  });
}

DccChat::~DccChat() {
  m_timer.stop();
  delete m_socket;
  delete m_server;
}

QString DccChat::peerString() const {
  if (m_socket && m_socket->state() == QAbstractSocket::ConnectedState)
    return m_socket->peerAddress().toString() + ":" + QString::number(m_socket->peerPort());
  if (peerAddress)
    return QHostAddress(peerAddress).toString() + ":" + QString::number(peerPort);
  return QString();
}

bool DccChat::startListen(const QHostAddress &bindAddr, int portLow, int portHigh) {
  outgoing = true;
  // Listening for a direct connection and advertising our address would
  // bypass a configured proxy, so refuse (same rule as DCC SEND).
  const NetSafety::ProxyResolution proxy = NetSafety::proxyFromSettings();
  if (proxy.result != NetSafety::ProxyResolution::Result::Direct) {
    fail(proxy.result == NetSafety::ProxyResolution::Result::Rejected
             ? proxy.error
             : QStringLiteral("DCC CHAT opens a direct listening socket and would reveal "
                              "your IP while a proxy is configured"));
    return false;
  }
  if (!NetSafety::isUsableDccBindAddress(bindAddr)) {
    fail(QStringLiteral("Refusing to listen on all interfaces; no IPv4 address is available to advertise"));
    return false;
  }
  m_server = new QTcpServer(this);
  connect(m_server, &QTcpServer::newConnection, this, [this]() {
    QTcpSocket *sock = m_server->nextPendingConnection();
    m_server->close(); // one peer only
    while (QTcpSocket *extra = m_server->nextPendingConnection()) {
      extra->abort();
      extra->deleteLater();
    }
    if (!sock || state != Listening) {
      if (sock) sock->deleteLater();
      return;
    }
    attachSocket(sock);
    state = Connected;
    m_timer.stop();
    emit stateChanged();
  });
  QString lastError;
  for (quint16 port : dccPortCandidates(portLow, portHigh)) {
    if (m_server->listen(bindAddr, port)) {
      peerPort = m_server->serverPort();
      state = Listening;
      m_timer.start(kAcceptTimeoutMs);
      emit stateChanged();
      return true;
    }
    lastError = m_server->errorString();
    m_server->close();
  }
  fail("Cannot listen on " + bindAddr.toString() + ": " + lastError);
  return false;
}

void DccChat::accept() {
  if (state != Offered || outgoing)
    return;
  const QString blocked = NetSafety::dccReceiveBlockReason(peerAddress, peerPort, true);
  if (!blocked.isEmpty()) {
    fail(blocked);
    return;
  }
  startConnect(QHostAddress(peerAddress), peerPort);
}

void DccChat::startConnect(const QHostAddress &addr, quint16 port) {
  const NetSafety::ProxyResolution proxy = NetSafety::proxyFromSettings();
  if (proxy.result == NetSafety::ProxyResolution::Result::Rejected) {
    fail(proxy.error);
    return;
  }
  auto *sock = new QTcpSocket(this);
  if (proxy.result == NetSafety::ProxyResolution::Result::UseProxy)
    sock->setProxy(proxy.proxy);
  else
    sock->setProxy(QNetworkProxy(QNetworkProxy::NoProxy));
  attachSocket(sock);
  connect(sock, &QTcpSocket::connected, this, [this]() {
    m_timer.stop();
    state = Connected;
    emit stateChanged();
  });
  state = Connecting;
  emit stateChanged();
  m_timer.start(kConnectTimeoutMs);
  sock->connectToHost(addr, port);
}

void DccChat::attachSocket(QTcpSocket *sock) {
  m_socket = sock;
  sock->setParent(this);
  connect(sock, &QTcpSocket::readyRead, this, &DccChat::onReadyRead);
  connect(sock, &QTcpSocket::disconnected, this, [this]() {
    if (state == Connected) {
      state = Closed;
      errorString = QStringLiteral("Closed by the other side");
      emit stateChanged();
    }
  });
  connect(sock, &QTcpSocket::errorOccurred, this, [this](QAbstractSocket::SocketError err) {
    if (err == QAbstractSocket::RemoteHostClosedError && state == Connected)
      return; // disconnected() reports it
    if (state == Connecting || state == Connected)
      fail(m_socket ? m_socket->errorString() : QStringLiteral("Socket error"));
  });
}

void DccChat::onReadyRead() {
  m_buffer += m_socket->readAll();
  int nl;
  while ((nl = m_buffer.indexOf('\n')) >= 0) {
    QByteArray raw = m_buffer.left(nl);
    m_buffer.remove(0, nl + 1);
    if (raw.endsWith('\r'))
      raw.chop(1);
    if (raw.size() > kMaxLine)
      raw.truncate(kMaxLine);
    QString text = IrcCodec::decode(raw, QString::fromLatin1(IrcCodec::kDefault));
    bool action = false;
    if (text.startsWith(QLatin1String("\x01" "ACTION ")) ) {
      action = true;
      text = text.mid(8);
      if (text.endsWith(QChar(0x01)))
        text.chop(1);
    }
    // Control characters other than IRC formatting codes are dropped.
    QString clean;
    clean.reserve(text.size());
    for (QChar c : text)
      if (c.unicode() >= 0x20 || c == u'\x02' || c == u'\x03' || c == u'\x0f' ||
          c == u'\x16' || c == u'\x1d' || c == u'\x1e' || c == u'\x1f' || c == u'\t')
        clean += c;
    emit lineReceived(clean, action);
    if (state != Connected) // closed from a slot
      return;
  }
  if (m_buffer.size() > kMaxBuffer)
    fail(QStringLiteral("Peer sent a line that is too long"));
}

void DccChat::sendLine(const QString &text, bool action) {
  if (state != Connected || !m_socket)
    return;
  QString line = text;
  line.remove(QLatin1Char('\r'));
  line.remove(QLatin1Char('\n'));
  if (action)
    line = QStringLiteral("\x01" "ACTION ") + line + QChar(0x01);
  m_socket->write(IrcCodec::encode(line, QString::fromLatin1(IrcCodec::kDefault)) + "\n");
}

void DccChat::close(const QString &reason) {
  if (state == Closed || state == Failed)
    return;
  m_timer.stop();
  state = Closed;
  errorString = reason.isEmpty() ? QStringLiteral("Closed") : reason;
  if (m_socket) {
    m_socket->disconnectFromHost();
  }
  if (m_server)
    m_server->close();
  emit stateChanged();
}

void DccChat::fail(const QString &reason) {
  if (state == Closed || state == Failed)
    return;
  m_timer.stop();
  state = Failed;
  errorString = reason;
  if (m_socket)
    m_socket->abort();
  if (m_server)
    m_server->close();
  emit stateChanged();
}
