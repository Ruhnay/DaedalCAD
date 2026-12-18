#pragma once

// Tracing a picture into 2D-editor outlines: the dark parts (or the light ones) of the image become
// closed shapes, with holes, placed on the rectangle the picture covers in the editor.

#include "shape2d.h"

#include <QImage>
#include <QRectF>
#include <QVector>

namespace shape2d {

struct TraceOptions {
  int threshold = 128;   // brightness 0-255 where ink ends and paper starts
  bool light = false;    // trace the light parts instead of the dark ones
  double smooth = 1.0;   // blur before tracing, in pixels of the traced picture: rounds off jaggies and noise
  double detail = 1.0;   // how far (pixels) the outline may stray from the picture's edge: higher is fewer nodes
  double speckle = 0.5;  // spots and holes smaller across than this (mm) are left out
  bool curves = true;    // smooth bends get curve handles; sharp corners stay corners
  int maxSide = 1200;    // the picture is traced at most this many pixels on its longest side
};

// placed: where the picture sits, in mm with Y up (left/right are X, top() is the lowest Y and
// bottom() the highest, as QRectF keeps them). Transparent pixels count as white paper.
QVector<Shape2DContour> traceImage(const QImage& image, const QRectF& placed, const TraceOptions& options);

}  // namespace shape2d
