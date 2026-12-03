#pragma once

#include <QByteArray>
#include <QHostAddress>
#include <QObject>
#include <QString>
#include <QTimer>

class QTcpServer;
class QTcpSocket;

// One DCC CHAT session: a direct TCP connection carrying newline-separated
// text lines ("\x01ACTION ...\x01" for /me). Either we offer (listen and
// wait for the peer) or the peer offers (we connect after the user
// accepts). The security checks mirror DCC SEND: see DccManager.
class DccChat : public QObject {
  Q_OBJECT
public:
  enum State { Offered, Listening, Connecting, Connected, Closed, Failed };
  Q_ENUM(State)

  explicit DccChat(QObject *parent = nullptr);
  ~DccChat() override;

  QString id;
  QString nick;
  QString network;           // server tab it belongs to
  bool outgoing = false;     // we made the offer
  quint32 peerAddress = 0;   // incoming offer: the peer's IPv4
  quint16 peerPort = 0;      // incoming offer port, or our listen port
  State state = Offered;
  QString errorString;

  // Outgoing: listen on bindAddr (a concrete IPv4) in [portLow, portHigh]
  // (0, 0 = any port). Refuses while a proxy is configured.
  bool startListen(const QHostAddress &bindAddr, int portLow, int portHigh);
  // Incoming, after the user accepted: connect to the offered address.
  // Loopback and non-unicast addresses are refused; private-LAN addresses
  // are allowed because the user accepted by hand. Uses the proxy, or
  // fails closed when the proxy cannot be applied.
  void accept();
  void sendLine(const QString &text, bool action = false);
  void close(const QString &reason = QString());
  QString peerString() const;

  static constexpr int kMaxLine = 8192;           // longer lines are cut
  static constexpr int kMaxBuffer = 65536;        // no newline: drop the peer
  static constexpr int kConnectTimeoutMs = 30000;
  static constexpr int kAcceptTimeoutMs = 120000;

signals:
  void stateChanged();
  void lineReceived(const QString &text, bool action);

private:
  friend class TestNetSecurity;
  void startConnect(const QHostAddress &addr, quint16 port); // no checks
  void attachSocket(QTcpSocket *sock);
  void onReadyRead();
  void fail(const QString &reason);

  QTcpServer *m_server = nullptr;
  QTcpSocket *m_socket = nullptr;
  QByteArray m_buffer;
  QTimer m_timer;
};
