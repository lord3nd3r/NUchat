#pragma once

#include <QByteArray>
#include <QString>
#include <QStringList>

// Text encoding of IRC lines, per network.
//
// Incoming lines that are valid UTF-8 are read as UTF-8 whatever the
// network's charset, because most clients send UTF-8 today. Anything else
// is read in the network's charset; a UTF-8 network falls back to
// windows-1252 (a superset of ISO-8859-1), so legacy text is still legible.
// Outgoing lines are written in the network's charset.
namespace IrcCodec {

inline const char *kDefault = "UTF-8";
inline const char *kUtf8Fallback = "windows-1252";

// Charsets offered in the UI, UTF-8 first. Only ones this build can
// convert (windows-1252 and ISO-8859-1 always work).
QStringList offeredCharsets();
// Canonical name for a user-typed one ("latin1" -> "ISO-8859-1"), or an
// empty string when this build cannot convert it.
QString canonicalName(const QString &charset);
bool isUtf8(const QString &charset);

QString decode(const QByteArray &raw, const QString &charset);
QByteArray encode(const QString &text, const QString &charset);

} // namespace IrcCodec
