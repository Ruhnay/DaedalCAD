#pragma once

#include <QByteArray>
#include <QColor>
#include <QString>

#include <vector>

// Reading 3MF and OBJ files into separate objects, for File > Import. STL keeps its own reader
// in the evaluator; these turn every object of a file into plain triangles in millimetres, placed
// as the file places them, so each can be written out as an STL part.
namespace meshimport {

struct Piece {
  QString name;
  // Triangles as x y z for each corner, nine floats per triangle, in mm, in the file's placement.
  std::vector<float> triangles;
  QColor color;
  bool hasColor = false;
  // A negative part (a slicer's cut-out volume): imported as a hole.
  bool hole = false;
};

// One object of the file. Most have one piece; an object made of several parts keeps them apart,
// so they become a group.
struct Object {
  QString name;
  std::vector<Piece> pieces;
};

// 3MF: every build item is an object; its parts (components) stay separate pieces. Units are
// turned into mm. Support blockers, modifiers and other helper volumes are left out.
bool read3mf(const QString& path, std::vector<Object>* objects, QString* error);

// OBJ: one object per `o` (or per `g`, when the file has no `o`). Faces with more than three
// corners are split into triangles. Colours come from the material library when it is there.
bool readObj(const QString& path, std::vector<Object>* objects, QString* error);

// A raw deflate stream (as in ZIP method 8). `expected` is the unpacked size when known, or -1.
bool inflateRaw(const QByteArray& packed, QByteArray* out, qint64 expected = -1);

}  // namespace meshimport
