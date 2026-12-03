#pragma once

#include <QByteArray>
#include <QString>

// SASL SCRAM-SHA-256 client (RFC 5802, RFC 7677).
//
//   ScramSha256 scram(user, password);
//   send(scram.clientFirst());
//   QByteArray final;
//   if (!scram.handleServerFirst(serverFirst, &final)) abort(scram.error());
//   send(final);
//   if (!scram.verifyServerFinal(serverFinal)) abort(scram.error());
//
// Messages are the raw SCRAM strings; the caller base64-encodes them for
// AUTHENTICATE. Channel binding is not used ("n,,").
class ScramSha256 {
public:
  // clientNonce is for tests; empty means 24 random bytes, base64.
  ScramSha256(const QString &user, const QString &password,
              const QByteArray &clientNonce = QByteArray());
  ~ScramSha256();

  QByteArray clientFirst() const;
  // Parses server-first, checks the nonce, salt and iteration count, and
  // computes client-final (with the proof). False on a malformed or
  // unsafe server message.
  bool handleServerFirst(const QByteArray &serverFirst, QByteArray *clientFinal);
  // Checks the server's signature ("v=..."): proof that the server knows
  // the password. False on a mismatch or a server error ("e=...").
  bool verifyServerFinal(const QByteArray &serverFinal);

  bool serverVerified() const { return m_verified; }
  QString error() const { return m_error; }

  // Exposed for tests.
  static QByteArray escapeUsername(const QString &user);
  static constexpr int kMinIterations = 4096;   // RFC 7677 minimum
  static constexpr int kMaxIterations = 1000000; // refuse absurd work

private:
  QByteArray m_user;      // escaped, UTF-8
  QByteArray m_password;  // UTF-8, normalized
  QByteArray m_clientNonce;
  QByteArray m_clientFirstBare;
  QByteArray m_serverSignature;
  bool m_verified = false;
  QString m_error;
};
