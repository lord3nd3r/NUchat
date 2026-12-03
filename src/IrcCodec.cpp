#include "IrcCodec.h"

#include <QRegularExpression>
#include <QStringDecoder>
#include <QStringEncoder>

namespace {

// windows-1252 bytes 0x80-0x9F (0 = undefined, read as the C1 control).
// Built in so it works on Qt builds without ICU.
const char16_t kCp1252High[32] = {
    0x20AC, 0,      0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021,
    0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0,      0x017D, 0,
    0,      0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014,
    0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0,      0x017E, 0x0178};

QString decodeCp1252(const QByteArray &raw) {
  QString out;
  out.reserve(raw.size());
  for (char c : raw) {
    const auto b = static_cast<unsigned char>(c);
    if (b >= 0x80 && b <= 0x9F && kCp1252High[b - 0x80])
      out += QChar(kCp1252High[b - 0x80]);
    else
      out += QChar(b);
  }
  return out;
}

QByteArray encodeCp1252(const QString &text) {
  QByteArray out;
  out.reserve(text.size());
  for (QChar ch : text) {
    const char16_t u = ch.unicode();
    if (u < 0x80 || (u >= 0xA0 && u <= 0xFF)) {
      out += static_cast<char>(u);
      continue;
    }
    char b = '?';
    for (int i = 0; i < 32; ++i)
      if (kCp1252High[i] == u && u != 0) {
        b = static_cast<char>(0x80 + i);
        break;
      }
    out += b;
  }
  return out;
}

bool isCp1252(const QString &name) {
  const QString n = name.toLower();
  return n == QLatin1String("windows-1252") || n == QLatin1String("cp1252");
}

bool isLatin1(const QString &name) {
  const QString n = name.toLower();
  return n == QLatin1String("iso-8859-1") || n == QLatin1String("latin1") ||
         n == QLatin1String("iso8859-1") || n == QLatin1String("latin-1");
}

// ISO-8859-15 (Latin-9) differs from Latin-1 in eight slots, including the
// euro sign at 0xA4. Built in so a Qt build without ICU cannot silently
// treat the name as Latin-1 (macOS CI did that).
const char16_t kLatin9Special[8][2] = {
    {0xA4, 0x20AC}, {0xA6, 0x0160}, {0xA8, 0x0161}, {0xB4, 0x017D},
    {0xB8, 0x017E}, {0xBC, 0x0152}, {0xBD, 0x0153}, {0xBE, 0x0178}};

bool isLatin9(const QString &name) {
  const QString n = name.toLower().replace(QLatin1Char('_'), QLatin1Char('-'));
  return n == QLatin1String("iso-8859-15") || n == QLatin1String("iso8859-15") ||
         n == QLatin1String("latin9") || n == QLatin1String("latin-9");
}

QString decodeLatin9(const QByteArray &raw) {
  QString out;
  out.reserve(raw.size());
  for (char c : raw) {
    const auto b = static_cast<unsigned char>(c);
    char16_t u = b;
    for (auto slot : kLatin9Special)
      if (slot[0] == b) {
        u = slot[1];
        break;
      }
    out += QChar(u);
  }
  return out;
}

QByteArray encodeLatin9(const QString &text) {
  QByteArray out;
  out.reserve(text.size());
  for (QChar ch : text) {
    const char16_t u = ch.unicode();
    if (u < 0x100) {
      bool special = false;
      for (auto slot : kLatin9Special)
        if (slot[0] == u) {
          special = true;
          break;
        }
      if (!special) {
        out += static_cast<char>(u);
        continue;
      }
    }
    char b = '?';
    for (auto slot : kLatin9Special)
      if (slot[1] == u) {
        b = static_cast<char>(slot[0]);
        break;
      }
    out += b;
  }
  return out;
}

} // namespace

namespace IrcCodec {

bool isUtf8(const QString &charset) {
  const QString n = charset.trimmed().toLower();
  return n.isEmpty() || n == QLatin1String("utf-8") || n == QLatin1String("utf8");
}

QString canonicalName(const QString &charset) {
  const QString c = charset.trimmed();
  if (isUtf8(c))
    return QString::fromLatin1(kDefault);
  if (isCp1252(c))
    return QStringLiteral("windows-1252");
  if (isLatin1(c))
    return QStringLiteral("ISO-8859-1");
  if (isLatin9(c))
    return QStringLiteral("ISO-8859-15");
  // HexChat spellings: CP1251 -> windows-1251, SJIS -> Shift_JIS
  static const QRegularExpression cp(QStringLiteral("^cp(12[5-9][0-9])$"),
                                     QRegularExpression::CaseInsensitiveOption);
  const auto m = cp.match(c);
  if (m.hasMatch())
    return canonicalName(QStringLiteral("windows-") + m.captured(1));
  if (c.compare(QLatin1String("SJIS"), Qt::CaseInsensitive) == 0)
    return canonicalName(QStringLiteral("Shift_JIS"));
  // Use the spelling from the offered list when it is one of them.
  for (const char *known : {"ISO-8859-15", "ISO-8859-2", "windows-1250", "windows-1251",
                            "KOI8-R", "KOI8-U", "ISO-8859-7", "ISO-8859-9", "windows-1254",
                            "ISO-8859-8", "windows-1256", "Shift_JIS", "EUC-JP",
                            "ISO-2022-JP", "GB18030", "Big5", "EUC-KR"})
    if (c.compare(QLatin1String(known), Qt::CaseInsensitive) == 0) {
      QStringDecoder probe(known);
      return probe.isValid() ? QString::fromLatin1(known) : QString();
    }
  QStringDecoder probe(c.toLatin1().constData());
  return probe.isValid() ? c : QString();
}

QStringList offeredCharsets() {
  static const char *const kCandidates[] = { // keep in step with canonicalName
      "UTF-8",       "windows-1252", "ISO-8859-1", "ISO-8859-15", "ISO-8859-2",
      "windows-1250", "windows-1251", "KOI8-R",    "KOI8-U",      "ISO-8859-7",
      "ISO-8859-9",  "windows-1254", "ISO-8859-8", "windows-1256", "Shift_JIS",
      "EUC-JP",      "ISO-2022-JP",  "GB18030",    "Big5",        "EUC-KR"};
  QStringList out;
  for (const char *c : kCandidates)
    if (!canonicalName(QString::fromLatin1(c)).isEmpty())
      out << QString::fromLatin1(c);
  return out;
}

QString decode(const QByteArray &raw, const QString &charset) {
  QStringDecoder utf8(QStringConverter::Utf8, QStringConverter::Flag::Stateless);
  QString text = utf8(raw);
  if (!utf8.hasError())
    return text;
  const QString legacy = isUtf8(charset) ? QString::fromLatin1(kUtf8Fallback) : charset;
  if (isLatin1(legacy))
    return QString::fromLatin1(raw);
  if (isLatin9(legacy))
    return decodeLatin9(raw);
  QStringDecoder dec(legacy.toLatin1().constData(), QStringConverter::Flag::Stateless);
  if (dec.isValid())
    return dec(raw);
  return isCp1252(legacy) ? decodeCp1252(raw) : QString::fromLatin1(raw);
}

QByteArray encode(const QString &text, const QString &charset) {
  if (isUtf8(charset))
    return text.toUtf8();
  if (isLatin1(charset))
    return text.toLatin1();
  if (isLatin9(charset))
    return encodeLatin9(text);
  QStringEncoder enc(charset.toLatin1().constData(), QStringConverter::Flag::Stateless);
  if (enc.isValid())
    return enc(text);
  return isCp1252(charset) ? encodeCp1252(text) : text.toLatin1();
}

} // namespace IrcCodec
