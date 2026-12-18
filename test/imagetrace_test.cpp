// Tracing a picture: shapes, holes and islands come out nested right and in place, curves get
// handles and corners stay sharp, specks are left out, light parts and transparency work.

#include "imagetrace.h"

#include <QGuiApplication>
#include <QPainter>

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

bool near(double a, double b, double tolerance = 0.3) { return std::abs(a - b) < tolerance; }

int smoothNodes(const Shape2DContour& contour) {
  int n = 0;
  for (const Shape2DNode& node : contour.nodes) n += node.outHandle != QPointF() ? 1 : 0;
  return n;
}

}  // namespace

int main(int argc, char** argv) {
  QGuiApplication app(argc, argv);
  // 800 x 400 px on 160 x 80 mm: 0.2 mm a pixel. A ring with a dot in it, a square, a speck.
  QImage image(800, 400, QImage::Format_ARGB32);
  image.fill(Qt::white);
  {
    QPainter p(&image);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    p.setBrush(Qt::black);
    p.drawEllipse(QPointF(150, 200), 120, 120);
    p.setBrush(Qt::white);
    p.drawEllipse(QPointF(150, 200), 70, 70);
    p.setBrush(Qt::black);
    p.drawEllipse(QPointF(150, 200), 30, 30);
    p.drawRect(350, 80, 200, 240);
    p.drawEllipse(QPointF(700, 200), 2, 2);  // 0.8 mm across
  }
  const QRectF placed(0, 0, 160, 80);
  shape2d::TraceOptions options;
  options.speckle = 1.0;
  QVector<Shape2DContour> found = shape2d::traceImage(image, placed, options);
  check(found.size() == 4, "ring, its hole, the dot and the square; the speck left out (got " + std::to_string(found.size()) + ")");
  const Shape2DContour* ring = nullptr;
  const Shape2DContour* hole = nullptr;
  const Shape2DContour* dot = nullptr;
  const Shape2DContour* square = nullptr;
  for (const Shape2DContour& c : found) {
    const QRectF box = shape2d::bounds({c});
    if (c.hole) hole = &c;
    else if (box.width() > 40) ring = &c;
    else if (box.width() > 30) square = &c;
    else dot = &c;
  }
  check(ring && hole && dot && square, "all four found");
  if (ring && hole && dot && square) {
    const QRectF r = shape2d::bounds({*ring});
    check(near(r.left(), 6) && near(r.right(), 54) && near(r.top(), 16) && near(r.bottom(), 64), "ring in place, in mm");
    const QRectF s = shape2d::bounds({*square});
    // Pixel rows count down from the top: the square's top row (80) is 80 - 80*0.2 = 64 mm up.
    check(near(s.left(), 70) && near(s.right(), 110) && near(s.bottom(), 64) && near(s.top(), 16), "square in place, Y up");
    check(hole->cut == ring->cut && dot->cut != ring->cut, "the hole cuts the ring, not the dot standing in it");
    check(square->nodes.size() == 4 && smoothNodes(*square) == 0, "square: four sharp corners");
    check(smoothNodes(*ring) == ring->nodes.size() && ring->nodes.size() >= 8, "circle: smooth nodes with handles");
  }
  options.curves = false;
  options.speckle = 1.0;
  found = shape2d::traceImage(image, placed, options);
  int handles = 0;
  for (const Shape2DContour& c : found) handles += smoothNodes(c);
  check(handles == 0, "no curves when asked for straight lines");

  options = {};
  options.speckle = 0;
  check(shape2d::traceImage(image, placed, options).size() == 5, "speck kept when nothing is left out");

  options = {};
  options.light = true;
  found = shape2d::traceImage(image, placed, options);
  // Light parts: the paper (one big shape) with the ring, the square as holes, and the ring's inside as an island.
  int holes = 0;
  for (const Shape2DContour& c : found) holes += c.hole ? 1 : 0;
  check(!found.isEmpty() && holes >= 2, "light parts: the paper with the dark parts as holes");

  QImage clear(200, 200, QImage::Format_ARGB32);
  clear.fill(Qt::transparent);
  {
    QPainter p(&clear);
    p.fillRect(50, 50, 100, 100, Qt::black);
  }
  found = shape2d::traceImage(clear, QRectF(0, 0, 20, 20), {});
  check(found.size() == 1 && !found.front().hole, "transparent counts as paper");
  check(shape2d::traceImage(QImage(), placed, {}).isEmpty(), "no picture, no outlines");

  if (failures == 0) std::printf("imagetrace: all checks passed\n");
  return failures == 0 ? 0 : 1;
}
