#include "PdfOutline.h"

#include "Common.h"

#include <QHash>
#include <QSet>
#include <algorithm>
#include <utility>
#include <vector>

namespace Wysette {

namespace {

struct PdfValue {
  enum class Type { Null, Bool, Number, Name, String, Array, Dict, Ref };
  Type type = Type::Null;
  double number = 0;
  QByteArray bytes; // a name's or a string's
  int ref = 0; // an indirect reference's object number
  std::vector<PdfValue> items;
  std::vector<std::pair<QByteArray, PdfValue>> entries;

  const PdfValue* get(const QByteArray& key) const {
    for (const auto& [k, v] : entries) {
      if (k == key) {
        return &v;
      }
    }
    return nullptr;
  }
};

bool isSpace(char c) {
  return c == ' ' || c == '\n' || c == '\r' || c == '\t' || c == '\f' || c == '\0';
}

bool isDelimiter(char c) {
  static const QByteArray delimiters("()<>[]{}/%");
  return isSpace(c) || delimiters.contains(c);
}

int hexDigit(char c) {
  if (c >= '0' && c <= '9') {
    return c - '0';
  }
  if (c >= 'a' && c <= 'f') {
    return c - 'a' + 10;
  }
  if (c >= 'A' && c <= 'F') {
    return c - 'A' + 10;
  }
  return -1;
}

// Text strings: UTF-16 with its byte order mark, else (near enough) PDFDocEncoding.
QString decodeText(const QByteArray& b) {
  if (b.startsWith("\xFE\xFF")) {
    QString out;
    for (QtSize i = 2; i + 1 < b.size(); i += 2) {
      out.append(QChar(char16_t((quint8(b[i]) << 8) | quint8(b[i + 1]))));
    }
    return out;
  }
  return QString::fromLatin1(b);
}

// Reads objects where the cross-reference table says they are: what follows an
// object (a stream's compressed bytes) is never parsed.
class PdfReader {
public:
  explicit PdfReader(const QByteArray& data) : m_data(data) {}

  bool readXref() {
    const QtSize start = m_data.lastIndexOf("startxref");
    if (start < 0) {
      return false;
    }
    QtSize at = start + 9;
    bool ok = false;
    QtSize xref = token(at).toLongLong(&ok);
    if (!ok || xref < 0 || xref >= m_data.size()) {
      return false;
    }
    at = xref;
    // A cross-reference stream (PDF 1.5) isn't what Chromium writes.
    if (token(at) != "xref") {
      return false;
    }
    for (;;) {
      const QtSize mark = at;
      const QByteArray first = token(at);
      if (first == "trailer") {
        skipSpace(at);
        m_trailer = parseValue(at, 0);
        return m_trailer.type == PdfValue::Type::Dict;
      }
      at = mark;
      const int from = token(at).toInt(&ok);
      const int count = ok ? token(at).toInt(&ok) : 0;
      if (!ok) {
        return false;
      }
      for (int i = 0; i < count; i++) {
        const QtSize offset = token(at).toLongLong();
        token(at); // generation
        if (token(at) == "n") {
          m_offsets.insert(from + i, offset);
        }
      }
    }
  }

  const PdfValue& trailer() const { return m_trailer; }

  PdfValue object(int num) {
    if (const auto cached = m_cache.constFind(num); cached != m_cache.cend()) {
      return *cached;
    }
    PdfValue value;
    if (const auto offset = m_offsets.constFind(num); offset != m_offsets.cend()) {
      QtSize at = *offset;
      token(at);
      token(at);
      if (token(at) == "obj") {
        skipSpace(at);
        value = parseValue(at, 0);
      }
    }
    m_cache.insert(num, value);
    return value;
  }

  PdfValue resolve(const PdfValue* v) {
    if (v == nullptr) {
      return {};
    }
    return v->type == PdfValue::Type::Ref ? object(v->ref) : *v;
  }

private:
  void skipSpace(QtSize& at) const {
    while (at < m_data.size()) {
      if (isSpace(m_data[at])) {
        at++;
      } else if (m_data[at] == '%') {
        while (at < m_data.size() && m_data[at] != '\n' && m_data[at] != '\r') {
          at++;
        }
      } else {
        return;
      }
    }
  }

  // A plain token: a number or a keyword.
  QByteArray token(QtSize& at) const {
    skipSpace(at);
    const QtSize start = at;
    while (at < m_data.size() && !isDelimiter(m_data[at])) {
      at++;
    }
    return m_data.mid(start, at - start);
  }

  PdfValue parseValue(QtSize& at, int depth) {
    PdfValue v;
    if (depth > 64 || at >= m_data.size()) {
      return v;
    }
    const char c = m_data[at];
    if (c == '<' && at + 1 < m_data.size() && m_data[at + 1] == '<') {
      v.type = PdfValue::Type::Dict;
      at += 2;
      for (;;) {
        skipSpace(at);
        if (at + 1 >= m_data.size() || (m_data[at] == '>' && m_data[at + 1] == '>')) {
          at += 2;
          return v;
        }
        if (m_data[at] != '/') {
          return v;
        }
        const PdfValue key = parseValue(at, depth + 1);
        skipSpace(at);
        v.entries.emplace_back(key.bytes, parseValue(at, depth + 1));
      }
    }
    if (c == '[') {
      v.type = PdfValue::Type::Array;
      at++;
      for (;;) {
        skipSpace(at);
        if (at >= m_data.size() || m_data[at] == ']') {
          at++;
          return v;
        }
        const QtSize before = at;
        v.items.push_back(parseValue(at, depth + 1));
        if (at == before) {
          return v;
        }
      }
    }
    if (c == '<') {
      v.type = PdfValue::Type::String;
      int high = -1;
      for (at++; at < m_data.size() && m_data[at] != '>'; at++) {
        const int d = hexDigit(m_data[at]);
        if (d < 0) {
          continue;
        }
        if (high < 0) {
          high = d;
        } else {
          v.bytes.append(char(high * 16 + d));
          high = -1;
        }
      }
      if (high >= 0) {
        v.bytes.append(char(high * 16));
      }
      at++;
      return v;
    }
    if (c == '(') {
      v.type = PdfValue::Type::String;
      v.bytes = literalString(at);
      return v;
    }
    if (c == '/') {
      v.type = PdfValue::Type::Name;
      for (at++; at < m_data.size() && !isDelimiter(m_data[at]); at++) {
        if (m_data[at] == '#' && at + 2 < m_data.size() && hexDigit(m_data[at + 1]) >= 0 && hexDigit(m_data[at + 2]) >= 0) {
          v.bytes.append(char(hexDigit(m_data[at + 1]) * 16 + hexDigit(m_data[at + 2])));
          at += 2;
        } else {
          v.bytes.append(m_data[at]);
        }
      }
      return v;
    }
    const QByteArray word = token(at);
    if (word == "true" || word == "false") {
      v.type = PdfValue::Type::Bool;
      v.number = word == "true" ? 1 : 0;
      return v;
    }
    bool ok = false;
    const double n = word.toDouble(&ok);
    if (!ok) {
      if (word.isEmpty()) {
        at++; // a stray delimiter: step over it
      }
      return v;
    }
    v.type = PdfValue::Type::Number;
    v.number = n;
    // "12 0 R": a reference.
    QtSize ahead = at;
    bool isInt = false;
    const int num = word.toInt(&isInt);
    if (isInt) {
      bool genOk = false;
      token(ahead).toInt(&genOk);
      if (genOk && token(ahead) == "R") {
        v.type = PdfValue::Type::Ref;
        v.ref = num;
        at = ahead;
      }
    }
    return v;
  }

  QByteArray literalString(QtSize& at) const {
    QByteArray out;
    int nesting = 0;
    for (at++; at < m_data.size(); at++) {
      const char c = m_data[at];
      if (c == '(') {
        nesting++;
      } else if (c == ')') {
        if (nesting-- == 0) {
          at++;
          return out;
        }
      } else if (c == '\\' && at + 1 < m_data.size()) {
        const char e = m_data[++at];
        switch (e) {
        case 'n': out.append('\n'); continue;
        case 'r': out.append('\r'); continue;
        case 't': out.append('\t'); continue;
        case 'b': out.append('\b'); continue;
        case 'f': out.append('\f'); continue;
        case '\r':
          if (at + 1 < m_data.size() && m_data[at + 1] == '\n') {
            at++;
          }
          continue;
        case '\n': continue;
        default: break;
        }
        if (e >= '0' && e <= '7') {
          int code = 0;
          for (int i = 0; i < 3 && at < m_data.size() && m_data[at] >= '0' && m_data[at] <= '7'; i++, at++) {
            code = code * 8 + (m_data[at] - '0');
          }
          at--;
          out.append(char(code));
        } else {
          out.append(e);
        }
        continue;
      }
      out.append(c);
    }
    return out;
  }

  const QByteArray& m_data;
  QHash<int, QtSize> m_offsets;
  QHash<int, PdfValue> m_cache;
  PdfValue m_trailer;
};

// The page tree's leaves in order, as object numbers.
void collectPages(PdfReader& reader, const PdfValue& node, QList<int>& pages, QSet<int>& seen) {
  const PdfValue kids = reader.resolve(node.get("Kids"));
  for (const PdfValue& kid : kids.items) {
    if (kid.type != PdfValue::Type::Ref || seen.contains(kid.ref)) {
      continue;
    }
    seen.insert(kid.ref);
    const PdfValue obj = reader.object(kid.ref);
    if (obj.get("Kids") != nullptr) {
      collectPages(reader, obj, pages, seen);
    } else {
      pages.append(kid.ref);
    }
  }
}

// Compared without spaces or case: where a heading wraps onto a second line,
// Chromium's title leaves the space out ("farlonger").
QString bare(const QString& s) {
  QString out;
  for (const QChar c : s) {
    if (!c.isSpace()) {
      out.append(c);
    }
  }
  return out.toLower();
}

struct DiffPart {
  int count = 0;
  bool added = false;
  bool removed = false;
};

// The differences between `a` and `b` as jsdiff's diffArrays gives them (Myers'
// algorithm): runs of the same, and of removed and added between them. Empty when
// there are too many to work out.
std::vector<DiffPart> diffParts(const QStringList& a, const QStringList& b, bool (*same)(const QString&, const QString&)) {
  constexpr int MAX_EDITS = 2000;
  const int n = int(a.size());
  const int m = int(b.size());
  const int max = std::min(n + m, MAX_EDITS);
  std::vector<int> v(2 * max + 3, 0);
  const int off = max + 1;
  std::vector<std::vector<int>> trace; // v[-d..d] as it was before step d
  int edits = -1;
  for (int d = 0; d <= max && edits < 0; d++) {
    trace.emplace_back(v.begin() + off - d, v.begin() + off + d + 1);
    for (int k = -d; k <= d; k += 2) {
      int x = (k == -d || (k != d && v[off + k - 1] < v[off + k + 1])) ? v[off + k + 1] : v[off + k - 1] + 1;
      int y = x - k;
      while (x < n && y < m && same(a[x], b[y])) {
        x++;
        y++;
      }
      v[off + k] = x;
      if (x >= n && y >= m) {
        edits = d;
        break;
      }
    }
  }
  if (edits < 0) {
    return {};
  }
  enum class Op { Same, Removed, Added };
  std::vector<Op> ops;
  int x = n;
  int y = m;
  for (int d = edits; d >= 0; d--) {
    const std::vector<int>& prev = trace[d];
    const auto at = [&](int k) { return prev[k + d]; };
    const int k = x - y;
    const int prevK = (k == -d || (k != d && at(k - 1) < at(k + 1))) ? k + 1 : k - 1;
    const int prevX = d == 0 ? 0 : at(prevK);
    const int prevY = d == 0 ? 0 : prevX - prevK;
    while (x > prevX && y > prevY) {
      ops.push_back(Op::Same);
      x--;
      y--;
    }
    if (d > 0) {
      ops.push_back(x == prevX ? Op::Added : Op::Removed);
    }
    x = prevX;
    y = prevY;
  }
  std::reverse(ops.begin(), ops.end());

  // Between runs of the same, all removed then all added.
  std::vector<DiffPart> parts;
  for (size_t i = 0; i < ops.size();) {
    if (ops[i] == Op::Same) {
      DiffPart part;
      for (; i < ops.size() && ops[i] == Op::Same; i++) {
        part.count++;
      }
      parts.push_back(part);
      continue;
    }
    DiffPart removed{0, false, true};
    DiffPart added{0, true, false};
    for (; i < ops.size() && ops[i] != Op::Same; i++) {
      (ops[i] == Op::Removed ? removed : added).count++;
    }
    for (const DiffPart& part : {removed, added}) {
      if (part.count > 0) {
        parts.push_back(part);
      }
    }
  }
  return parts;
}

} // namespace

Outline outlineOf(const QByteArray& pdf) {
  Outline out;
  PdfReader reader(pdf);
  if (!reader.readXref()) {
    return out;
  }
  const PdfValue catalog = reader.resolve(reader.trailer().get("Root"));
  QList<int> pages;
  QSet<int> seen;
  collectPages(reader, reader.resolve(catalog.get("Pages")), pages, seen);
  out.pageCount = int(pages.size());

  const PdfValue named = reader.resolve(catalog.get("Dests"));
  const auto pageOf = [&](PdfValue dest) {
    if (dest.type == PdfValue::Type::Name || dest.type == PdfValue::Type::String) {
      const QByteArray key = dest.type == PdfValue::Type::Name ? dest.bytes : decodeText(dest.bytes).toUtf8();
      dest = reader.resolve(named.get(key));
      if (dest.type == PdfValue::Type::Dict) {
        dest = reader.resolve(dest.get("D"));
      }
    }
    if (dest.type != PdfValue::Type::Array || dest.items.empty() || dest.items[0].type != PdfValue::Type::Ref) {
      return 0;
    }
    return int(pages.indexOf(dest.items[0].ref)) + 1;
  };

  QSet<int> visited;
  const auto refOf = [](const PdfValue* v) { return v != nullptr && v->type == PdfValue::Type::Ref ? v->ref : 0; };
  const auto visit = [&](const auto& self, int ref, int depth) -> void {
    while (ref > 0 && depth < 64 && !visited.contains(ref)) {
      visited.insert(ref);
      const PdfValue item = reader.object(ref);
      const PdfValue title = reader.resolve(item.get("Title"));
      PdfValue dest = reader.resolve(item.get("Dest"));
      if (dest.type == PdfValue::Type::Null) {
        dest = reader.resolve(reader.resolve(item.get("A")).get("D"));
      }
      out.entries.append({decodeText(title.bytes).simplified(), pageOf(dest)});
      self(self, refOf(item.get("First")), depth + 1);
      ref = refOf(item.get("Next"));
    }
  };
  const PdfValue outlines = reader.resolve(catalog.get("Outlines"));
  visit(visit, refOf(outlines.get("First")), 0);
  return out;
}

QList<int> headingPages(const QStringList& headings, const QList<OutlineEntry>& entries) {
  QList<int> out;
  for (int k = 0; k < headings.size(); k++) {
    out.append(0);
  }
  QStringList a;
  QStringList b;
  for (const QString& h : headings) {
    a.append(bare(h));
  }
  for (const OutlineEntry& e : entries) {
    b.append(bare(e.title));
  }
  // The title may have the heading in it (Chromium on Windows: "TitleTitle" when the
  // page's header shows the chapter's title too).
  const auto same = [](const QString& heading, const QString& title) { return heading == title || (!heading.isEmpty() && title.contains(heading)); };
  const std::vector<DiffPart> parts = diffParts(a, b, same);
  int i = 0; // in headings
  int j = 0; // in entries
  for (size_t p = 0; p < parts.size(); p++) {
    const DiffPart& part = parts[p];
    const int n = part.count;
    if (!part.added && !part.removed) {
      for (int k = 0; k < n; k++) {
        out[i + k] = entries[j + k].page;
      }
      i += n;
      j += n;
      continue;
    }
    // Headings without a title of their own, and titles without a heading, together.
    const DiffPart* other = nullptr;
    if (p + 1 < parts.size() && (part.removed ? parts[p + 1].added : parts[p + 1].removed)) {
      other = &parts[p + 1];
    }
    const int otherCount = other != nullptr ? other->count : 0;
    const int removed = part.removed ? n : otherCount;
    const int added = part.added ? n : otherCount;
    if (removed == added) {
      for (int k = 0; k < removed; k++) {
        out[i + k] = entries[j + k].page;
      }
    }
    i += removed;
    j += added;
    if (other != nullptr) {
      p++;
    }
  }
  return out;
}

} // namespace Wysette
