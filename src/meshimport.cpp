#include "meshimport.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMap>
#include <QXmlStreamReader>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <map>

namespace meshimport {

// ---------------------------------------------------------------------------------------------
// Inflate (RFC 1951). Qt only unpacks zlib streams with a checksum, and ZIP entries are raw
// deflate, so this small decoder reads them. Canonical Huffman codes are decoded a bit at a time.
namespace {

struct Bits {
  const uint8_t* data = nullptr;
  size_t size = 0;
  size_t pos = 0;
  uint32_t buffer = 0;
  int count = 0;
  bool bad = false;

  int bit() {
    if (count == 0) {
      if (pos >= size) {
        bad = true;
        return 0;
      }
      buffer = data[pos++];
      count = 8;
    }
    const int b = static_cast<int>(buffer & 1u);
    buffer >>= 1;
    --count;
    return b;
  }
  uint32_t bits(int n) {
    uint32_t value = 0;
    for (int i = 0; i < n; ++i) value |= static_cast<uint32_t>(bit()) << i;
    return value;
  }
};

struct Huffman {
  std::array<uint16_t, 16> counts{};
  std::array<uint16_t, 320> symbols{};
};

bool buildHuffman(Huffman& h, const uint8_t* lengths, int n) {
  h.counts.fill(0);
  for (int i = 0; i < n; ++i) ++h.counts[lengths[i]];
  if (h.counts[0] == n) return true;  // no codes: allowed for a distance table that is never used
  int left = 1;
  for (int len = 1; len < 16; ++len) {
    left <<= 1;
    left -= h.counts[len];
    if (left < 0) return false;  // over-subscribed
  }
  std::array<uint16_t, 16> offsets{};
  for (int len = 1; len < 15; ++len) offsets[len + 1] = offsets[len] + h.counts[len];
  for (int i = 0; i < n; ++i)
    if (lengths[i] != 0) h.symbols[offsets[lengths[i]]++] = static_cast<uint16_t>(i);
  return true;
}

int decode(Bits& in, const Huffman& h) {
  int code = 0;
  int first = 0;
  int index = 0;
  for (int len = 1; len < 16; ++len) {
    code |= in.bit();
    const int count = h.counts[len];
    if (code - count < first) return h.symbols[index + (code - first)];
    index += count;
    first += count;
    first <<= 1;
    code <<= 1;
    if (in.bad) return -1;
  }
  return -1;
}

constexpr uint16_t kLengthBase[29] = {3,  4,  5,  6,  7,  8,  9,  10, 11,  13,  15,  17,  19,  23, 27,
                                      31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
constexpr uint8_t kLengthExtra[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
constexpr uint16_t kDistBase[30] = {1,   2,   3,   4,   5,   7,    9,    13,   17,   25,   33,   49,   65,    97,    129,
                                    193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
constexpr uint8_t kDistExtra[30] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};

bool inflateBlock(Bits& in, std::vector<uint8_t>& out, const Huffman& lit, const Huffman& dist) {
  while (true) {
    const int symbol = decode(in, lit);
    if (symbol < 0 || in.bad) return false;
    if (symbol < 256) {
      out.push_back(static_cast<uint8_t>(symbol));
      continue;
    }
    if (symbol == 256) return true;
    const int l = symbol - 257;
    if (l >= 29) return false;
    const size_t length = kLengthBase[l] + in.bits(kLengthExtra[l]);
    const int d = decode(in, dist);
    if (d < 0 || d >= 30) return false;
    const size_t distance = kDistBase[d] + in.bits(kDistExtra[d]);
    if (in.bad || distance > out.size()) return false;
    const size_t from = out.size() - distance;
    for (size_t i = 0; i < length; ++i) out.push_back(out[from + i]);
  }
}

}  // namespace

bool inflateRaw(const QByteArray& packed, QByteArray* result, qint64 expected) {
  Bits in;
  in.data = reinterpret_cast<const uint8_t*>(packed.constData());
  in.size = static_cast<size_t>(packed.size());
  std::vector<uint8_t> out;
  if (expected > 0) out.reserve(static_cast<size_t>(expected));
  Huffman fixedLit;
  Huffman fixedDist;
  {
    uint8_t lengths[288];
    for (int i = 0; i < 144; ++i) lengths[i] = 8;
    for (int i = 144; i < 256; ++i) lengths[i] = 9;
    for (int i = 256; i < 280; ++i) lengths[i] = 7;
    for (int i = 280; i < 288; ++i) lengths[i] = 8;
    buildHuffman(fixedLit, lengths, 288);
    for (int i = 0; i < 30; ++i) lengths[i] = 5;
    buildHuffman(fixedDist, lengths, 30);
  }
  bool last = false;
  while (!last) {
    last = in.bit() != 0;
    const uint32_t type = in.bits(2);
    if (in.bad) return false;
    if (type == 0) {
      in.buffer = 0;
      in.count = 0;  // stored blocks start on a byte
      if (in.pos + 4 > in.size) return false;
      const uint32_t len = in.data[in.pos] | (in.data[in.pos + 1] << 8);
      const uint32_t nlen = in.data[in.pos + 2] | (in.data[in.pos + 3] << 8);
      in.pos += 4;
      if ((len ^ 0xffffu) != nlen || in.pos + len > in.size) return false;
      out.insert(out.end(), in.data + in.pos, in.data + in.pos + len);
      in.pos += len;
    } else if (type == 1) {
      if (!inflateBlock(in, out, fixedLit, fixedDist)) return false;
    } else if (type == 2) {
      const int nlen = static_cast<int>(in.bits(5)) + 257;
      const int ndist = static_cast<int>(in.bits(5)) + 1;
      const int ncode = static_cast<int>(in.bits(4)) + 4;
      if (nlen > 286 || ndist > 30) return false;
      static constexpr uint8_t order[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
      uint8_t lengths[320] = {};
      for (int i = 0; i < ncode; ++i) lengths[order[i]] = static_cast<uint8_t>(in.bits(3));
      Huffman codes;
      if (!buildHuffman(codes, lengths, 19)) return false;
      std::memset(lengths, 0, sizeof(lengths));
      int i = 0;
      while (i < nlen + ndist) {
        const int symbol = decode(in, codes);
        if (symbol < 0 || in.bad) return false;
        if (symbol < 16) {
          lengths[i++] = static_cast<uint8_t>(symbol);
          continue;
        }
        uint8_t value = 0;
        int repeat = 0;
        if (symbol == 16) {
          if (i == 0) return false;
          value = lengths[i - 1];
          repeat = 3 + static_cast<int>(in.bits(2));
        } else if (symbol == 17) {
          repeat = 3 + static_cast<int>(in.bits(3));
        } else {
          repeat = 11 + static_cast<int>(in.bits(7));
        }
        if (i + repeat > nlen + ndist) return false;
        while (repeat-- > 0) lengths[i++] = value;
      }
      if (lengths[256] == 0) return false;  // a block needs its end code
      Huffman lit;
      Huffman dist;
      if (!buildHuffman(lit, lengths, nlen) || !buildHuffman(dist, lengths + nlen, ndist)) return false;
      if (!inflateBlock(in, out, lit, dist)) return false;
    } else {
      return false;
    }
  }
  *result = QByteArray(reinterpret_cast<const char*>(out.data()), static_cast<qsizetype>(out.size()));
  return expected < 0 || static_cast<qint64>(out.size()) == expected;
}

// ---------------------------------------------------------------------------------------------
// ZIP: the central directory, with ZIP64 sizes (some programs always write those).
namespace {

uint16_t u16(const QByteArray& b, qint64 at) {
  return static_cast<uint16_t>(static_cast<uint8_t>(b[at]) | (static_cast<uint8_t>(b[at + 1]) << 8));
}
uint32_t u32(const QByteArray& b, qint64 at) { return u16(b, at) | (static_cast<uint32_t>(u16(b, at + 2)) << 16); }
uint64_t u64(const QByteArray& b, qint64 at) { return u32(b, at) | (static_cast<uint64_t>(u32(b, at + 4)) << 32); }

struct ZipEntry {
  uint16_t method = 0;
  uint64_t packed = 0;
  uint64_t size = 0;
  uint64_t offset = 0;
};

class Zip {
 public:
  bool open(const QString& path, QString* error) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
      if (error) *error = file.errorString();
      return false;
    }
    bytes_ = file.readAll();
    const qint64 n = bytes_.size();
    qint64 end = -1;
    for (qint64 at = n - 22; at >= 0 && at >= n - 22 - 65535; --at)
      if (u32(bytes_, at) == 0x06054b50u) {
        end = at;
        break;
      }
    if (end < 0) {
      if (error) *error = QStringLiteral("That file is not a 3MF (it is not a ZIP archive).");
      return false;
    }
    uint64_t entries = u16(bytes_, end + 10);
    uint64_t directory = u32(bytes_, end + 16);
    if (end >= 20 && u32(bytes_, end - 20) == 0x07064b50u) {
      const uint64_t at = u64(bytes_, end - 20 + 8);
      if (at + 56 <= static_cast<uint64_t>(n) && u32(bytes_, static_cast<qint64>(at)) == 0x06064b50u) {
        entries = u64(bytes_, static_cast<qint64>(at) + 32);
        directory = u64(bytes_, static_cast<qint64>(at) + 48);
      }
    }
    qint64 at = static_cast<qint64>(directory);
    for (uint64_t e = 0; e < entries; ++e) {
      if (at + 46 > n || u32(bytes_, at) != 0x02014b50u) break;
      ZipEntry entry;
      entry.method = u16(bytes_, at + 10);
      entry.packed = u32(bytes_, at + 20);
      entry.size = u32(bytes_, at + 24);
      const uint16_t nameLength = u16(bytes_, at + 28);
      const uint16_t extraLength = u16(bytes_, at + 30);
      const uint16_t commentLength = u16(bytes_, at + 32);
      entry.offset = u32(bytes_, at + 42);
      if (at + 46 + nameLength + extraLength > n) break;
      const QString name = QString::fromUtf8(bytes_.constData() + at + 46, nameLength);
      qint64 extra = at + 46 + nameLength;
      const qint64 extraEnd = extra + extraLength;
      while (extra + 4 <= extraEnd) {
        const uint16_t id = u16(bytes_, extra);
        const uint16_t len = u16(bytes_, extra + 2);
        if (id == 0x0001) {
          qint64 field = extra + 4;
          if (entry.size == 0xffffffffu && field + 8 <= extraEnd) entry.size = u64(bytes_, field), field += 8;
          if (entry.packed == 0xffffffffu && field + 8 <= extraEnd) entry.packed = u64(bytes_, field), field += 8;
          if (entry.offset == 0xffffffffu && field + 8 <= extraEnd) entry.offset = u64(bytes_, field);
        }
        extra += 4 + len;
      }
      entries_.insert(name.toLower(), entry);
      at = extraEnd + commentLength;
    }
    if (entries_.isEmpty()) {
      if (error) *error = QStringLiteral("That 3MF has nothing in it.");
      return false;
    }
    return true;
  }

  bool has(const QString& name) const { return entries_.contains(clean(name)); }

  QByteArray read(const QString& name) const {
    const auto it = entries_.constFind(clean(name));
    if (it == entries_.constEnd()) return {};
    const ZipEntry& entry = *it;
    const qint64 at = static_cast<qint64>(entry.offset);
    if (at + 30 > bytes_.size() || u32(bytes_, at) != 0x04034b50u) return {};
    const qint64 data = at + 30 + u16(bytes_, at + 26) + u16(bytes_, at + 28);
    if (data + static_cast<qint64>(entry.packed) > bytes_.size()) return {};
    const QByteArray packed = QByteArray::fromRawData(bytes_.constData() + data, static_cast<qsizetype>(entry.packed));
    if (entry.method == 0) return QByteArray(packed.constData(), packed.size());
    if (entry.method != 8) return {};
    QByteArray out;
    if (!inflateRaw(packed, &out, static_cast<qint64>(entry.size))) return {};
    return out;
  }

 private:
  static QString clean(QString name) {
    while (name.startsWith(QLatin1Char('/'))) name.remove(0, 1);
    return name.toLower();
  }
  QByteArray bytes_;
  QHash<QString, ZipEntry> entries_;
};

// ---------------------------------------------------------------------------------------------
// 3MF

// A 3MF transform: 12 numbers, row vectors, so a point p becomes p * M with the last row the move.
using Matrix = std::array<double, 12>;
constexpr Matrix kIdentity = {1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0};

Matrix parseMatrix(const QString& text) {
  const QStringList parts = text.simplified().split(QLatin1Char(' '), Qt::SkipEmptyParts);
  if (parts.size() != 12) return kIdentity;
  Matrix m{};
  for (int i = 0; i < 12; ++i) {
    bool ok = false;
    m[static_cast<size_t>(i)] = parts[i].toDouble(&ok);
    if (!ok) return kIdentity;
  }
  return m;
}

// First a, then b.
Matrix combine(const Matrix& a, const Matrix& b) {
  Matrix r{};
  for (int row = 0; row < 4; ++row)
    for (int col = 0; col < 3; ++col) {
      double v = row == 3 ? b[9 + static_cast<size_t>(col)] : 0.0;
      for (int k = 0; k < 3; ++k) v += a[static_cast<size_t>(row * 3 + k)] * b[static_cast<size_t>(k * 3 + col)];
      r[static_cast<size_t>(row * 3 + col)] = v;
    }
  return r;
}

struct Component {
  QString path;  // empty: the same file
  int objectId = 0;
  Matrix transform = kIdentity;
};

struct ModelObject {
  QString name;
  QString type;
  std::vector<double> vertices;
  std::vector<uint32_t> triangles;
  std::vector<Component> components;
  int pid = -1;
  int pindex = 0;
};

struct ModelFile {
  double unit = 1.0;
  std::map<int, ModelObject> objects;
  std::map<int, std::vector<QColor>> colours;  // base materials and colour groups, by id
  std::vector<Component> build;
};

double unitScale(const QString& unit) {
  const QString u = unit.toLower();
  if (u == QLatin1String("micron")) return 0.001;
  if (u == QLatin1String("centimeter")) return 10.0;
  if (u == QLatin1String("inch")) return 25.4;
  if (u == QLatin1String("foot")) return 304.8;
  if (u == QLatin1String("meter")) return 1000.0;
  return 1.0;
}

QString attribute(const QXmlStreamAttributes& attributes, QLatin1String localName) {
  for (const QXmlStreamAttribute& a : attributes)
    if (a.name() == localName) return a.value().toString();
  return {};
}

QColor parseColour(QString text) {
  text = text.trimmed();
  // #RRGGBBAA in 3MF, where Qt would read #AARRGGBB: the alpha is dropped.
  if (text.startsWith(QLatin1Char('#')) && text.size() == 9) return QColor(text.left(7));
  return QColor(text);
}

bool parseModel(const QByteArray& xml, ModelFile* model, QString* error) {
  QXmlStreamReader reader(xml);
  ModelObject* object = nullptr;
  int objectId = 0;
  std::vector<QColor>* colours = nullptr;
  bool inBuild = false;
  while (!reader.atEnd()) {
    reader.readNext();
    if (reader.isEndElement()) {
      const QStringView name = reader.name();
      if (name == QLatin1String("object")) object = nullptr;
      else if (name == QLatin1String("basematerials") || name == QLatin1String("colorgroup")) colours = nullptr;
      else if (name == QLatin1String("build")) inBuild = false;
      continue;
    }
    if (!reader.isStartElement()) continue;
    const QStringView name = reader.name();
    const QXmlStreamAttributes attributes = reader.attributes();
    if (name == QLatin1String("model")) {
      model->unit = unitScale(attribute(attributes, QLatin1String("unit")));
    } else if (name == QLatin1String("object")) {
      objectId = attribute(attributes, QLatin1String("id")).toInt();
      object = &model->objects[objectId];
      object->name = attribute(attributes, QLatin1String("name"));
      object->type = attribute(attributes, QLatin1String("type"));
      bool ok = false;
      const int pid = attribute(attributes, QLatin1String("pid")).toInt(&ok);
      if (ok) {
        object->pid = pid;
        object->pindex = attribute(attributes, QLatin1String("pindex")).toInt();
      }
    } else if (name == QLatin1String("vertex") && object) {
      object->vertices.push_back(attribute(attributes, QLatin1String("x")).toDouble());
      object->vertices.push_back(attribute(attributes, QLatin1String("y")).toDouble());
      object->vertices.push_back(attribute(attributes, QLatin1String("z")).toDouble());
    } else if (name == QLatin1String("triangle") && object) {
      object->triangles.push_back(attribute(attributes, QLatin1String("v1")).toUInt());
      object->triangles.push_back(attribute(attributes, QLatin1String("v2")).toUInt());
      object->triangles.push_back(attribute(attributes, QLatin1String("v3")).toUInt());
    } else if (name == QLatin1String("component") && object) {
      Component c;
      c.path = attribute(attributes, QLatin1String("path"));
      c.objectId = attribute(attributes, QLatin1String("objectid")).toInt();
      c.transform = parseMatrix(attribute(attributes, QLatin1String("transform")));
      object->components.push_back(c);
    } else if (name == QLatin1String("basematerials") || name == QLatin1String("colorgroup")) {
      colours = &model->colours[attribute(attributes, QLatin1String("id")).toInt()];
    } else if ((name == QLatin1String("base") || name == QLatin1String("color")) && colours) {
      const QString value = attribute(attributes, name == QLatin1String("base") ? QLatin1String("displaycolor") : QLatin1String("color"));
      colours->push_back(parseColour(value));
    } else if (name == QLatin1String("build")) {
      inBuild = true;
    } else if (name == QLatin1String("item") && inBuild) {
      Component c;
      c.path = attribute(attributes, QLatin1String("path"));
      c.objectId = attribute(attributes, QLatin1String("objectid")).toInt();
      c.transform = parseMatrix(attribute(attributes, QLatin1String("transform")));
      model->build.push_back(c);
    }
  }
  if (reader.hasError()) {
    if (error) *error = QStringLiteral("The 3MF model could not be read: %1").arg(reader.errorString());
    return false;
  }
  return true;
}

// Slicer project files keep names, part kinds and filament colours in their own settings files.
struct PartSetting {
  QString name;
  QString subtype;
  int extruder = 0;
};
struct ObjectSetting {
  QString name;
  int extruder = 0;
  std::map<int, PartSetting> parts;
};

std::map<int, ObjectSetting> readObjectSettings(const QByteArray& xml) {
  std::map<int, ObjectSetting> settings;
  QXmlStreamReader reader(xml);
  ObjectSetting* object = nullptr;
  PartSetting* part = nullptr;
  while (!reader.atEnd()) {
    reader.readNext();
    if (reader.isEndElement()) {
      if (reader.name() == QLatin1String("part")) part = nullptr;
      else if (reader.name() == QLatin1String("object")) object = nullptr, part = nullptr;
      continue;
    }
    if (!reader.isStartElement()) continue;
    const QXmlStreamAttributes a = reader.attributes();
    if (reader.name() == QLatin1String("object")) {
      object = &settings[attribute(a, QLatin1String("id")).toInt()];
    } else if (reader.name() == QLatin1String("part") && object) {
      part = &object->parts[attribute(a, QLatin1String("id")).toInt()];
      part->subtype = attribute(a, QLatin1String("subtype"));
    } else if (reader.name() == QLatin1String("metadata") && object) {
      const QString key = attribute(a, QLatin1String("key"));
      const QString value = attribute(a, QLatin1String("value"));
      if (key == QLatin1String("name")) (part ? part->name : object->name) = value;
      else if (key == QLatin1String("extruder")) (part ? part->extruder : object->extruder) = value.toInt();
    }
  }
  return settings;
}

std::vector<QColor> readFilamentColours(const QByteArray& json) {
  std::vector<QColor> colours;
  const QJsonDocument parsed = QJsonDocument::fromJson(json);
  for (const QJsonValue& v : parsed.object().value(QStringLiteral("filament_colour")).toArray()) colours.push_back(parseColour(v.toString()));
  return colours;
}

QString relsTarget(const QByteArray& xml) {
  QXmlStreamReader reader(xml);
  QString first;
  while (!reader.atEnd()) {
    reader.readNext();
    if (!reader.isStartElement() || reader.name() != QLatin1String("Relationship")) continue;
    const QString target = attribute(reader.attributes(), QLatin1String("Target"));
    if (attribute(reader.attributes(), QLatin1String("Type")).endsWith(QLatin1String("/3dmodel"))) return target;
    if (first.isEmpty()) first = target;
  }
  return first;
}

}  // namespace

bool read3mf(const QString& path, std::vector<Object>* objects, QString* error) {
  Zip zip;
  if (!zip.open(path, error)) return false;
  QString root = relsTarget(zip.read(QStringLiteral("_rels/.rels")));
  if (root.isEmpty() || !zip.has(root)) root = QStringLiteral("3D/3dmodel.model");
  if (!zip.has(root)) {
    if (error) *error = QStringLiteral("That 3MF has no 3D model in it.");
    return false;
  }
  std::map<QString, ModelFile> files;
  std::function<ModelFile*(const QString&)> load = [&](const QString& name) -> ModelFile* {
    const QString key = name.toLower();
    auto it = files.find(key);
    if (it != files.end()) return &it->second;
    ModelFile model;
    const QByteArray xml = zip.read(name);
    if (xml.isEmpty() || !parseModel(xml, &model, error)) return nullptr;
    return &files.emplace(key, std::move(model)).first->second;
  };
  ModelFile* rootModel = load(root);
  if (!rootModel) {
    if (error && error->isEmpty()) *error = QStringLiteral("The 3MF model could not be read.");
    return false;
  }
  const double unit = rootModel->unit;
  const std::map<int, ObjectSetting> settings = readObjectSettings(zip.read(QStringLiteral("Metadata/model_settings.config")));
  const std::vector<QColor> filaments = readFilamentColours(zip.read(QStringLiteral("Metadata/project_settings.config")));
  const QString stem = QFileInfo(path).completeBaseName();

  int itemNumber = 0;
  for (const Component& item : rootModel->build) {
    ++itemNumber;
    const ModelFile* itemFile = item.path.isEmpty() ? rootModel : load(item.path);
    if (!itemFile) continue;
    const auto top = itemFile->objects.find(item.objectId);
    if (top == itemFile->objects.end()) continue;
    if (!top->second.type.isEmpty() && top->second.type != QLatin1String("model")) continue;
    const ObjectSetting* objectSetting = nullptr;
    if (itemFile == rootModel) {
      const auto s = settings.find(item.objectId);
      if (s != settings.end()) objectSetting = &s->second;
    }
    Object out;
    out.name = objectSetting && !objectSetting->name.isEmpty() ? objectSetting->name
               : !top->second.name.isEmpty()                    ? top->second.name
                                                                : QStringLiteral("%1 %2").arg(stem).arg(itemNumber);
    // Walk the components down to meshes; each mesh is one piece.
    std::function<void(const ModelFile*, int, const Matrix&, int, const PartSetting*)> walk =
        [&](const ModelFile* file, int id, const Matrix& placed, int depth, const PartSetting* partSetting) {
          if (depth > 16) return;  // a loop in a broken file
          const auto found = file->objects.find(id);
          if (found == file->objects.end()) return;
          const ModelObject& object = found->second;
          if (!object.type.isEmpty() && object.type != QLatin1String("model")) return;
          for (const Component& c : object.components) {
            const ModelFile* inner = c.path.isEmpty() ? file : load(c.path);
            if (!inner) continue;
            const PartSetting* setting = partSetting;
            if (depth == 0 && objectSetting) {
              const auto p = objectSetting->parts.find(c.objectId);
              if (p != objectSetting->parts.end()) setting = &p->second;
            }
            walk(inner, c.objectId, combine(c.transform, placed), depth + 1, setting);
          }
          if (object.triangles.empty()) return;
          const QString subtype = partSetting ? partSetting->subtype : QString();
          if (!subtype.isEmpty() && subtype != QLatin1String("normal_part") && subtype != QLatin1String("negative_part")) return;
          Piece piece;
          piece.hole = subtype == QLatin1String("negative_part");
          piece.name = partSetting && !partSetting->name.isEmpty() ? partSetting->name : object.name;
          const auto colours = file->colours.find(object.pid);
          if (colours != file->colours.end() && object.pindex >= 0 && object.pindex < static_cast<int>(colours->second.size())) {
            piece.color = colours->second[static_cast<size_t>(object.pindex)];
            piece.hasColor = piece.color.isValid();
          }
          const int extruder = partSetting && partSetting->extruder > 0 ? partSetting->extruder
                               : objectSetting                           ? objectSetting->extruder
                                                                         : 0;
          if (extruder > 0 && extruder <= static_cast<int>(filaments.size()) && filaments[static_cast<size_t>(extruder - 1)].isValid()) {
            piece.color = filaments[static_cast<size_t>(extruder - 1)];
            piece.hasColor = true;
          }
          const size_t vertexCount = object.vertices.size() / 3;
          piece.triangles.reserve(object.triangles.size() * 3);
          for (size_t t = 0; t + 2 < object.triangles.size(); t += 3) {
            if (object.triangles[t] >= vertexCount || object.triangles[t + 1] >= vertexCount || object.triangles[t + 2] >= vertexCount) continue;
            for (int corner = 0; corner < 3; ++corner) {
              const double* v = &object.vertices[object.triangles[t + static_cast<size_t>(corner)] * 3];
              for (int axis = 0; axis < 3; ++axis) {
                const double world = v[0] * placed[static_cast<size_t>(axis)] + v[1] * placed[static_cast<size_t>(3 + axis)] +
                                     v[2] * placed[static_cast<size_t>(6 + axis)] + placed[static_cast<size_t>(9 + axis)];
                piece.triangles.push_back(static_cast<float>(world * unit));
              }
            }
          }
          if (!piece.triangles.empty()) out.pieces.push_back(std::move(piece));
        };
    walk(itemFile, item.objectId, item.transform, 0, nullptr);
    if (out.pieces.empty()) continue;
    if (out.pieces.size() == 1 && out.pieces.front().name.isEmpty()) out.pieces.front().name = out.name;
    for (size_t i = 0; i < out.pieces.size(); ++i)
      if (out.pieces[i].name.isEmpty()) out.pieces[i].name = QStringLiteral("%1 part %2").arg(out.name).arg(i + 1);
    objects->push_back(std::move(out));
  }
  if (objects->empty()) {
    if (error) *error = QStringLiteral("That 3MF has no objects to import.");
    return false;
  }
  return true;
}

// ---------------------------------------------------------------------------------------------
// OBJ

namespace {

std::map<QString, QColor> readMaterials(const QString& path) {
  std::map<QString, QColor> materials;
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly)) return materials;
  QString current;
  while (!file.atEnd()) {
    const QByteArray line = file.readLine().trimmed();
    if (line.startsWith("newmtl ")) {
      current = QString::fromUtf8(line.mid(7)).trimmed();
    } else if (line.startsWith("Kd ") && !current.isEmpty()) {
      const QList<QByteArray> v = line.mid(3).simplified().split(' ');
      if (v.size() >= 3)
        materials[current] = QColor::fromRgbF(std::clamp(v[0].toFloat(), 0.f, 1.f), std::clamp(v[1].toFloat(), 0.f, 1.f),
                                              std::clamp(v[2].toFloat(), 0.f, 1.f));
    }
  }
  return materials;
}

}  // namespace

bool readObj(const QString& path, std::vector<Object>* objects, QString* error) {
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly)) {
    if (error) *error = file.errorString();
    return false;
  }
  const QString stem = QFileInfo(path).completeBaseName();
  std::vector<float> vertices;
  std::map<QString, QColor> materials;
  struct Gathered {
    QString name;
    std::vector<float> triangles;
    QColor color;
  };
  // Faces sorted by `o` and by `g`; which of the two splits the file is decided at the end.
  std::vector<Gathered> byObject;
  std::vector<Gathered> byGroup;
  bool sawObject = false;
  QString objectName;
  QString groupName;
  QColor material;
  auto bucket = [&](std::vector<Gathered>& list, const QString& name) -> Gathered& {
    if (list.empty() || list.back().name != name) {
      auto it = std::find_if(list.begin(), list.end(), [&](const Gathered& g) { return g.name == name; });
      if (it != list.end()) return *it;
      list.push_back(Gathered{name, {}, QColor()});
    }
    return list.back();
  };
  std::vector<long> corners;
  while (!file.atEnd()) {
    QByteArray line = file.readLine();
    while (line.endsWith("\\\n") || line.endsWith("\\\r\n")) {  // a line that goes on
      line.chop(line.endsWith("\r\n") ? 3 : 2);
      line += file.readLine();
    }
    line = line.trimmed();
    if (line.size() < 2) continue;
    const char* text = line.constData();
    if (text[0] == 'v' && (text[1] == ' ' || text[1] == '\t')) {
      char* end = nullptr;
      const char* at = text + 2;
      for (int i = 0; i < 3; ++i) {
        const float value = std::strtof(at, &end);
        if (end == at) break;
        vertices.push_back(value);
        at = end;
      }
      while (vertices.size() % 3 != 0) vertices.push_back(0.f);
    } else if (text[0] == 'f' && (text[1] == ' ' || text[1] == '\t')) {
      corners.clear();
      const long count = static_cast<long>(vertices.size() / 3);
      for (const QByteArray& word : line.mid(2).simplified().split(' ')) {
        const int slash = word.indexOf('/');
        const long index = (slash < 0 ? word : word.left(slash)).toLong();
        if (index == 0) continue;
        const long resolved = index > 0 ? index - 1 : count + index;
        if (resolved < 0 || resolved >= count) continue;
        corners.push_back(resolved);
      }
      if (corners.size() < 3) continue;
      Gathered& a = bucket(byObject, objectName);
      Gathered& b = bucket(byGroup, groupName);
      for (Gathered* g : {&a, &b}) {
        if (!g->color.isValid() && material.isValid()) g->color = material;
        for (size_t i = 1; i + 1 < corners.size(); ++i)
          for (const long c : {corners[0], corners[i], corners[i + 1]})
            for (int axis = 0; axis < 3; ++axis) g->triangles.push_back(vertices[static_cast<size_t>(c) * 3 + static_cast<size_t>(axis)]);
      }
    } else if (line.startsWith("o ") || line == "o") {
      sawObject = true;
      objectName = QString::fromUtf8(line.mid(2)).trimmed();
    } else if (line.startsWith("g ") || line == "g") {
      groupName = QString::fromUtf8(line.mid(2)).trimmed();
    } else if (line.startsWith("usemtl ")) {
      const auto it = materials.find(QString::fromUtf8(line.mid(7)).trimmed());
      material = it != materials.end() ? it->second : QColor();
    } else if (line.startsWith("mtllib ")) {
      const QString library = QFileInfo(path).absoluteDir().filePath(QString::fromUtf8(line.mid(7)).trimmed());
      for (const auto& [name, colour] : readMaterials(library)) materials[name] = colour;
    }
  }
  std::vector<Gathered>& chosen = sawObject || byGroup.size() <= 1 ? byObject : byGroup;
  int unnamed = 0;
  for (Gathered& g : chosen) {
    if (g.triangles.empty()) continue;
    Object object;
    object.name = !g.name.isEmpty() ? g.name : chosen.size() == 1 ? stem : QStringLiteral("%1 %2").arg(stem).arg(++unnamed);
    Piece piece;
    piece.name = object.name;
    piece.triangles = std::move(g.triangles);
    piece.color = g.color;
    piece.hasColor = g.color.isValid();
    object.pieces.push_back(std::move(piece));
    objects->push_back(std::move(object));
  }
  if (objects->empty()) {
    if (error) *error = QStringLiteral("That OBJ has no faces to import.");
    return false;
  }
  return true;
}

}  // namespace meshimport
