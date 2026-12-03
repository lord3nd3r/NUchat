#include "SaslScram.h"

#include <QCryptographicHash>
#include <QList>
#include <QMessageAuthenticationCode>
#include <QPasswordDigestor>
#include <QRandomGenerator>

namespace {

QByteArray hmac(const QByteArray &key, const QByteArray &data) {
  return QMessageAuthenticationCode::hash(data, key, QCryptographicHash::Sha256);
}

QByteArray sha256(const QByteArray &data) {
  return QCryptographicHash::hash(data, QCryptographicHash::Sha256);
}

// "a=1,b=2" -> value of one attribute; empty when absent.
QByteArray attribute(const QList<QByteArray> &parts, char name) {
  for (const QByteArray &p : parts)
    if (p.size() >= 2 && p.at(0) == name && p.at(1) == '=')
      return p.mid(2);
  return QByteArray();
}

bool constantTimeEquals(const QByteArray &a, const QByteArray &b) {
  if (a.size() != b.size())
    return false;
  unsigned char diff = 0;
  for (int i = 0; i < a.size(); ++i)
    diff |= static_cast<unsigned char>(a.at(i) ^ b.at(i));
  return diff == 0;
}

void wipe(QByteArray &b) {
  b.fill('\0');
  b.clear();
}

} // namespace

QByteArray ScramSha256::escapeUsername(const QString &user) {
  // RFC 5802 section 5.1: "=" -> "=3D", "," -> "=2C"
  QByteArray out;
  for (char c : user.normalized(QString::NormalizationForm_KC).toUtf8()) {
    if (c == '=')
      out += "=3D";
    else if (c == ',')
      out += "=2C";
    else
      out += c;
  }
  return out;
}

ScramSha256::ScramSha256(const QString &user, const QString &password,
                         const QByteArray &clientNonce)
    : m_user(escapeUsername(user)),
      // SASLprep (RFC 4013) is approximated by NFKC normalization.
      m_password(password.normalized(QString::NormalizationForm_KC).toUtf8()) {
  if (!clientNonce.isEmpty()) {
    m_clientNonce = clientNonce;
  } else {
    QByteArray raw(24, '\0');
    for (int i = 0; i < raw.size(); ++i)
      raw[i] = static_cast<char>(QRandomGenerator::system()->bounded(256));
    m_clientNonce = raw.toBase64(); // no ',' in base64
  }
  m_clientFirstBare = "n=" + m_user + ",r=" + m_clientNonce;
}

ScramSha256::~ScramSha256() {
  wipe(m_password);
  wipe(m_serverSignature);
}

QByteArray ScramSha256::clientFirst() const { return "n,," + m_clientFirstBare; }

bool ScramSha256::handleServerFirst(const QByteArray &serverFirst,
                                    QByteArray *clientFinal) {
  const QList<QByteArray> parts = serverFirst.split(',');
  if (serverFirst.startsWith("m=")) {
    m_error = QStringLiteral("server requires an unsupported SCRAM extension");
    return false;
  }
  if (serverFirst.startsWith("e=")) {
    m_error = QStringLiteral("server error: ") + QString::fromUtf8(serverFirst.mid(2));
    return false;
  }
  const QByteArray nonce = attribute(parts, 'r');
  const QByteArray saltB64 = attribute(parts, 's');
  bool ok = false;
  const int iterations = attribute(parts, 'i').toInt(&ok);
  if (nonce.isEmpty() || saltB64.isEmpty() || !ok) {
    m_error = QStringLiteral("malformed server-first message");
    return false;
  }
  // The server's nonce must extend ours, or this is a replay or a mix-up.
  if (!nonce.startsWith(m_clientNonce) || nonce.size() <= m_clientNonce.size()) {
    m_error = QStringLiteral("server nonce does not match");
    return false;
  }
  if (iterations < kMinIterations || iterations > kMaxIterations) {
    m_error = QStringLiteral("refusing iteration count %1").arg(iterations);
    return false;
  }
  const auto decoded = QByteArray::fromBase64Encoding(saltB64, QByteArray::AbortOnBase64DecodingErrors);
  if (!decoded || decoded.decoded.isEmpty()) {
    m_error = QStringLiteral("malformed salt");
    return false;
  }

  QByteArray salted = QPasswordDigestor::deriveKeyPbkdf2(
      QCryptographicHash::Sha256, m_password, decoded.decoded, iterations, 32);
  wipe(m_password);
  QByteArray clientKey = hmac(salted, "Client Key");
  const QByteArray storedKey = sha256(clientKey);
  const QByteArray serverKey = hmac(salted, "Server Key");
  wipe(salted);

  const QByteArray withoutProof = "c=biws,r=" + nonce; // biws = base64("n,,")
  const QByteArray authMessage = m_clientFirstBare + ',' + serverFirst + ',' + withoutProof;
  const QByteArray clientSignature = hmac(storedKey, authMessage);
  QByteArray proof(clientKey.size(), '\0');
  for (int i = 0; i < proof.size(); ++i)
    proof[i] = static_cast<char>(clientKey.at(i) ^ clientSignature.at(i));
  wipe(clientKey);
  m_serverSignature = hmac(serverKey, authMessage);

  *clientFinal = withoutProof + ",p=" + proof.toBase64();
  return true;
}

bool ScramSha256::verifyServerFinal(const QByteArray &serverFinal) {
  const QList<QByteArray> parts = serverFinal.split(',');
  const QByteArray err = attribute(parts, 'e');
  if (!err.isEmpty()) {
    m_error = QStringLiteral("server error: ") + QString::fromUtf8(err);
    return false;
  }
  if (m_serverSignature.isEmpty()) {
    m_error = QStringLiteral("server-final before server-first");
    return false;
  }
  const QByteArray v = QByteArray::fromBase64(attribute(parts, 'v'));
  if (!constantTimeEquals(v, m_serverSignature)) {
    m_error = QStringLiteral("server signature does not match: the server does not know your password");
    return false;
  }
  m_verified = true;
  return true;
}
