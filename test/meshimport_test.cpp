// Import: raw deflate unpacks what zlib packs, 3MF objects come out separate and placed (units,
// transforms, components, parts in other files, slicer settings), and OBJ splits by object.

#include "meshimport.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QRandomGenerator>
#include <QTemporaryDir>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

namespace {

int failures = 0;

void check(bool condition, const std::string& what) {
  if (!condition) {
    ++failures;
    std::printf("FAIL: %s\n", what.c_str());
  }
}

QByteArray deflateRaw(const QByteArray& data, int level) {
  const QByteArray wrapped = qCompress(data, level);
  return wrapped.mid(6, wrapped.size() - 10);  // drop Qt's size, the zlib header and the checksum
}

void put16(QByteArray& out, quint32 v) {
  out.append(static_cast<char>(v & 0xff));
  out.append(static_cast<char>((v >> 8) & 0xff));
}
void put32(QByteArray& out, quint32 v) {
  put16(out, v & 0xffff);
  put16(out, v >> 16);
}

// A ZIP with deflated entries (the 3MF part names as given). zip64 = sizes in a ZIP64 extra field,
// as some programs always write them.
QByteArray zip(const QList<QPair<QString, QByteArray>>& files, bool zip64 = false) {
  QByteArray archive;
  QByteArray central;
  for (const auto& [name, raw] : files) {
    const QByteArray packed = deflateRaw(raw, 6);
    const QByteArray nameBytes = name.toUtf8();
    const quint32 offset = static_cast<quint32>(archive.size());
    put32(archive, 0x04034b50u);
    put16(archive, 20);
    put16(archive, 0);
    put16(archive, 8);
    put32(archive, 0);
    put32(archive, 0);  // crc: not checked
    put32(archive, static_cast<quint32>(packed.size()));
    put32(archive, static_cast<quint32>(raw.size()));
    put16(archive, static_cast<quint32>(nameBytes.size()));
    put16(archive, 0);
    archive += nameBytes;
    archive += packed;
    QByteArray extra;
    if (zip64) {
      put16(extra, 1);
      put16(extra, 24);
      for (const quint64 v : {static_cast<quint64>(raw.size()), static_cast<quint64>(packed.size()), static_cast<quint64>(offset)}) {
        put32(extra, static_cast<quint32>(v));
        put32(extra, static_cast<quint32>(v >> 32));
      }
    }
    put32(central, 0x02014b50u);
    put16(central, 45);
    put16(central, 20);
    put16(central, 0);
    put16(central, 8);
    put32(central, 0);
    put32(central, 0);
    put32(central, zip64 ? 0xffffffffu : static_cast<quint32>(packed.size()));
    put32(central, zip64 ? 0xffffffffu : static_cast<quint32>(raw.size()));
    put16(central, static_cast<quint32>(nameBytes.size()));
    put16(central, static_cast<quint32>(extra.size()));
    put16(central, 0);
    put16(central, 0);
    put16(central, 0);
    put32(central, 0);
    put32(central, zip64 ? 0xffffffffu : offset);
    central += nameBytes;
    central += extra;
  }
  const quint32 start = static_cast<quint32>(archive.size());
  archive += central;
  put32(archive, 0x06054b50u);
  put16(archive, 0);
  put16(archive, 0);
  put16(archive, static_cast<quint32>(files.size()));
  put16(archive, static_cast<quint32>(files.size()));
  put32(archive, static_cast<quint32>(central.size()));
  put32(archive, start);
  put16(archive, 0);
  return archive;
}

void writeFile(const QString& path, const QByteArray& bytes) {
  QFile file(path);
  file.open(QIODevice::WriteOnly);
  file.write(bytes);
}

struct Box {
  double lo[3] = {1e300, 1e300, 1e300};
  double hi[3] = {-1e300, -1e300, -1e300};
};
Box boxOf(const meshimport::Piece& piece) {
  Box b;
  for (size_t i = 0; i + 2 < piece.triangles.size(); i += 3)
    for (int a = 0; a < 3; ++a) {
      b.lo[a] = std::min(b.lo[a], static_cast<double>(piece.triangles[i + a]));
      b.hi[a] = std::max(b.hi[a], static_cast<double>(piece.triangles[i + a]));
    }
  return b;
}
bool near(double a, double b) { return std::abs(a - b) < 1e-3; }

const char* kRels =
    "<?xml version=\"1.0\"?><Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
    "<Relationship Target=\"/3D/3dmodel.model\" Id=\"rel0\" Type=\"http://schemas.microsoft.com/3dmanufacturing/2013/01/3dmodel\"/>"
    "</Relationships>";

// A unit cube and a tetrahedron, as 3MF mesh XML.
const char* kCube =
    "<mesh><vertices><vertex x=\"0\" y=\"0\" z=\"0\"/><vertex x=\"1\" y=\"0\" z=\"0\"/><vertex x=\"1\" y=\"1\" z=\"0\"/>"
    "<vertex x=\"0\" y=\"1\" z=\"0\"/><vertex x=\"0\" y=\"0\" z=\"1\"/><vertex x=\"1\" y=\"0\" z=\"1\"/><vertex x=\"1\" y=\"1\" z=\"1\"/>"
    "<vertex x=\"0\" y=\"1\" z=\"1\"/></vertices><triangles>"
    "<triangle v1=\"0\" v2=\"2\" v3=\"1\"/><triangle v1=\"0\" v2=\"3\" v3=\"2\"/><triangle v1=\"4\" v2=\"5\" v3=\"6\"/>"
    "<triangle v1=\"4\" v2=\"6\" v3=\"7\"/><triangle v1=\"0\" v2=\"1\" v3=\"5\"/><triangle v1=\"0\" v2=\"5\" v3=\"4\"/>"
    "<triangle v1=\"1\" v2=\"2\" v3=\"6\"/><triangle v1=\"1\" v2=\"6\" v3=\"5\"/><triangle v1=\"2\" v2=\"3\" v3=\"7\"/>"
    "<triangle v1=\"2\" v2=\"7\" v3=\"6\"/><triangle v1=\"3\" v2=\"0\" v3=\"4\"/><triangle v1=\"3\" v2=\"4\" v3=\"7\"/>"
    "</triangles></mesh>";
const char* kTetra =
    "<mesh><vertices><vertex x=\"0\" y=\"0\" z=\"0\"/><vertex x=\"2\" y=\"0\" z=\"0\"/><vertex x=\"0\" y=\"2\" z=\"0\"/>"
    "<vertex x=\"0\" y=\"0\" z=\"2\"/></vertices><triangles><triangle v1=\"0\" v2=\"2\" v3=\"1\"/>"
    "<triangle v1=\"0\" v2=\"1\" v3=\"3\"/><triangle v1=\"1\" v2=\"2\" v3=\"3\"/><triangle v1=\"0\" v2=\"3\" v3=\"2\"/>"
    "</triangles></mesh>";

void testInflate() {
  QByteArray text;
  for (int i = 0; i < 40000; ++i) text += "<vertex x=\"" + QByteArray::number(i * 0.37) + "\" y=\"1.5\" z=\"" + QByteArray::number(i % 97) + "\"/>\n";
  QByteArray noise(300000, 0);
  for (char& c : noise) c = static_cast<char>(QRandomGenerator::global()->bounded(256));
  for (const QByteArray& data : {text, noise, QByteArray("a"), text + noise + text})
    for (const int level : {0, 1, 6, 9}) {
      QByteArray out;
      const bool ok = meshimport::inflateRaw(deflateRaw(data, level), &out, data.size());
      check(ok && out == data, "inflate round trip, " + std::to_string(data.size()) + " bytes, level " + std::to_string(level));
    }
  QByteArray broken = deflateRaw(text, 6);
  broken.truncate(broken.size() / 2);
  QByteArray out;
  check(!meshimport::inflateRaw(broken, &out, text.size()), "a cut-off stream is refused");
}

void testPlain3mf(const QString& dir) {
  const QByteArray model = QByteArray(
                               "<?xml version=\"1.0\"?><model unit=\"centimeter\" xmlns=\"http://schemas.microsoft.com/3dmanufacturing/core/2015/02\">"
                               "<resources><basematerials id=\"9\"><base name=\"Red\" displaycolor=\"#FF0000FF\"/>"
                               "<base name=\"Blue\" displaycolor=\"#0000FF\"/></basematerials>"
                               "<object id=\"1\" type=\"model\" name=\"Cube\">") +
                           kCube +
                           "</object><object id=\"2\" type=\"model\" name=\"Tip\" pid=\"9\" pindex=\"1\">" + kTetra +
                           "</object><object id=\"3\" type=\"model\" name=\"Pair\"><components>"
                           "<component objectid=\"1\" transform=\"1 0 0 0 1 0 0 0 1 5 0 0\"/><component objectid=\"2\"/></components></object>"
                           "<object id=\"4\" type=\"support\" name=\"Helper\">" + kCube + "</object>"
                           "</resources><build><item objectid=\"1\" transform=\"1 0 0 0 1 0 0 0 1 10 0 0\"/>"
                           "<item objectid=\"3\" transform=\"0 1 0 -1 0 0 0 0 1 0 0 2\"/><item objectid=\"4\"/></build></model>";
  for (const bool zip64 : {false, true}) {
    const QString path = QDir(dir).filePath(zip64 ? "plain64.3mf" : "plain.3mf");
    writeFile(path, zip({{"[Content_Types].xml", "<Types/>"}, {"_rels/.rels", kRels}, {"3D/3dmodel.model", model}}, zip64));
    std::vector<meshimport::Object> objects;
    QString error;
    const bool ok = meshimport::read3mf(path, &objects, &error);
    const std::string tag = zip64 ? " (zip64)" : "";
    check(ok, "plain 3MF reads" + tag + ": " + error.toStdString());
    check(objects.size() == 2, "two build items, the support left out" + tag);
    if (objects.size() != 2) continue;
    check(objects[0].name == "Cube" && objects[0].pieces.size() == 1, "first object is the cube" + tag);
    const Box cube = boxOf(objects[0].pieces[0]);
    check(near(cube.lo[0], 100) && near(cube.hi[0], 110) && near(cube.hi[2], 10), "centimetres become mm, item moved" + tag);
    check(objects[0].pieces[0].triangles.size() == 12 * 9, "cube has 12 triangles" + tag);
    check(objects[1].name == "Pair" && objects[1].pieces.size() == 2, "components stay separate pieces" + tag);
    if (objects[1].pieces.size() != 2) continue;
    // Turned 90 degrees about Z (x -> y), lifted 2 cm. The cube was 5 cm along x first.
    const Box moved = boxOf(objects[1].pieces[0]);
    check(near(moved.lo[1], 50) && near(moved.hi[1], 60) && near(moved.lo[0], -10) && near(moved.lo[2], 20),
          "component and item transforms combine" + tag);
    check(objects[1].pieces[1].hasColor && objects[1].pieces[1].color == QColor("#0000ff"), "base material colour" + tag);
    check(!objects[1].pieces[0].hasColor, "no colour when the file gives none" + tag);
  }
}

void testProject3mf(const QString& dir) {
  // Parts kept in their own model file, with names, part kinds and filament colours in settings files.
  const QByteArray root =
      "<?xml version=\"1.0\"?><model unit=\"millimeter\" xmlns=\"http://schemas.microsoft.com/3dmanufacturing/core/2015/02\" "
      "xmlns:p=\"http://schemas.microsoft.com/3dmanufacturing/production/2015/06\"><resources>"
      "<object id=\"2\" type=\"model\"><components>"
      "<component p:path=\"/3D/Objects/object_1.model\" objectid=\"1\"/>"
      "<component p:path=\"/3D/Objects/object_1.model\" objectid=\"3\" transform=\"1 0 0 0 1 0 0 0 1 0.2 0.2 0.2\"/>"
      "<component p:path=\"/3D/Objects/object_1.model\" objectid=\"4\"/>"
      "</components></object></resources><build><item objectid=\"2\" transform=\"1 0 0 0 1 0 0 0 1 100 100 0\"/></build></model>";
  const QByteArray parts = QByteArray(
                               "<?xml version=\"1.0\"?><model unit=\"millimeter\" xmlns=\"http://schemas.microsoft.com/3dmanufacturing/core/2015/02\">"
                               "<resources><object id=\"1\" type=\"model\">") +
                           kCube + "</object><object id=\"3\" type=\"model\">" + kTetra + "</object><object id=\"4\" type=\"model\">" + kCube +
                           "</object></resources><build/></model>";
  const QByteArray settings =
      "<?xml version=\"1.0\"?><config><object id=\"2\"><metadata key=\"name\" value=\"Bracket\"/><metadata key=\"extruder\" value=\"1\"/>"
      "<part id=\"1\" subtype=\"normal_part\"><metadata key=\"name\" value=\"Body\"/></part>"
      "<part id=\"3\" subtype=\"negative_part\"><metadata key=\"name\" value=\"Notch\"/></part>"
      "<part id=\"4\" subtype=\"modifier_part\"><metadata key=\"name\" value=\"Infill change\"/><metadata key=\"extruder\" value=\"2\"/></part>"
      "</object></config>";
  const QByteArray project = "{\"filament_colour\": [\"#00AE42\", \"#FFFFFF\"]}";
  const QString path = QDir(dir).filePath("project.3mf");
  writeFile(path, zip({{"_rels/.rels", kRels},
                       {"3D/3dmodel.model", root},
                       {"3D/Objects/object_1.model", parts},
                       {"Metadata/model_settings.config", settings},
                       {"Metadata/project_settings.config", project}},
                      true));
  std::vector<meshimport::Object> objects;
  QString error;
  check(meshimport::read3mf(path, &objects, &error), "project 3MF reads: " + error.toStdString());
  check(objects.size() == 1, "project 3MF: one object");
  if (objects.size() != 1) return;
  check(objects[0].name == "Bracket", "object name from the settings");
  check(objects[0].pieces.size() == 2, "the modifier is left out");
  if (objects[0].pieces.size() != 2) return;
  check(objects[0].pieces[0].name == "Body" && !objects[0].pieces[0].hole, "normal part");
  check(objects[0].pieces[1].name == "Notch" && objects[0].pieces[1].hole, "negative part becomes a hole");
  check(objects[0].pieces[0].color == QColor("#00ae42"), "filament colour");
  const Box body = boxOf(objects[0].pieces[0]);
  check(near(body.lo[0], 100) && near(body.hi[1], 101), "parts file placed by the item");
}

void testObj(const QString& dir) {
  writeFile(QDir(dir).filePath("colours.mtl"), "newmtl red\nKd 1 0 0\nnewmtl green\nKd 0 1 0\n");
  const QByteArray obj =
      "# two objects\nmtllib colours.mtl\n"
      "o Plate\nusemtl red\nv 0 0 0\nv 10 0 0\nv 10 10 0\nv 0 10 0\nf 1/1/1 2/2/1 3/3/1 4/4/1\n"
      "o Peg\nusemtl green\nv 0 0 5\nv 1 0 5\nv 0 1 5\nv 0 0 6\nf -4 -2 -3\nf -4 -3 -1\nf -3 -2 -1\nf -4 -1 -2\n";
  const QString path = QDir(dir).filePath("two.obj");
  writeFile(path, obj);
  std::vector<meshimport::Object> objects;
  QString error;
  check(meshimport::readObj(path, &objects, &error), "OBJ reads: " + error.toStdString());
  check(objects.size() == 2, "OBJ: one object per o");
  if (objects.size() == 2) {
    check(objects[0].name == "Plate" && objects[0].pieces[0].triangles.size() == 2 * 9, "a quad becomes two triangles");
    check(objects[1].name == "Peg" && objects[1].pieces[0].triangles.size() == 4 * 9, "negative indices");
    check(objects[0].pieces[0].color == QColor(255, 0, 0) && objects[1].pieces[0].color == QColor(0, 255, 0), "material colours");
    check(near(boxOf(objects[1].pieces[0]).lo[2], 5), "OBJ coordinates kept");
  }
  // Only groups: split by group. Neither: one object named after the file.
  const QString groups = QDir(dir).filePath("groups.obj");
  writeFile(groups, "v 0 0 0\nv 1 0 0\nv 0 1 0\ng A\nf 1 2 3\ng B\nf 1 3 2\n");
  objects.clear();
  check(meshimport::readObj(groups, &objects, &error) && objects.size() == 2 && objects[1].name == "B", "OBJ: split by g");
  const QString plain = QDir(dir).filePath("plain.obj");
  writeFile(plain, "v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n");
  objects.clear();
  check(meshimport::readObj(plain, &objects, &error) && objects.size() == 1 && objects[0].name == "plain", "OBJ: one object, file name");
  objects.clear();
  writeFile(plain, "v 0 0 0\n");
  check(!meshimport::readObj(plain, &objects, &error) && !error.isEmpty(), "OBJ without faces says so");
  check(!meshimport::read3mf(plain, &objects, &error) && !error.isEmpty(), "a non-ZIP 3MF says so");
}

}  // namespace

int main(int argc, char** argv) {
  QCoreApplication app(argc, argv);
  QTemporaryDir dir;
  testInflate();
  testPlain3mf(dir.path());
  testProject3mf(dir.path());
  testObj(dir.path());
  if (failures == 0) std::printf("meshimport: all checks passed\n");
  return failures == 0 ? 0 : 1;
}
