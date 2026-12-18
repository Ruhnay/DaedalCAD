#include "imagetrace.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace shape2d {
namespace {

// Box blur along rows and columns, run twice: close to a Gaussian, and fast at any radius.
void blur(std::vector<float>& field, int w, int h, int radius) {
  if (radius <= 0) return;
  std::vector<float> line(static_cast<size_t>(std::max(w, h)));
  for (int pass = 0; pass < 2; ++pass) {
    for (int y = 0; y < h; ++y) {
      float* row = &field[static_cast<size_t>(y) * w];
      double sum = 0;
      for (int i = -radius; i <= radius; ++i) sum += row[std::clamp(i, 0, w - 1)];
      for (int x = 0; x < w; ++x) {
        line[static_cast<size_t>(x)] = static_cast<float>(sum / (2 * radius + 1));
        sum += row[std::min(x + radius + 1, w - 1)] - row[std::max(x - radius, 0)];
      }
      std::copy(line.begin(), line.begin() + w, row);
    }
    for (int x = 0; x < w; ++x) {
      double sum = 0;
      for (int i = -radius; i <= radius; ++i) sum += field[static_cast<size_t>(std::clamp(i, 0, h - 1)) * w + x];
      for (int y = 0; y < h; ++y) {
        line[static_cast<size_t>(y)] = static_cast<float>(sum / (2 * radius + 1));
        sum += field[static_cast<size_t>(std::min(y + radius + 1, h - 1)) * w + x] - field[static_cast<size_t>(std::max(y - radius, 0)) * w + x];
      }
      for (int y = 0; y < h; ++y) field[static_cast<size_t>(y) * w + x] = line[static_cast<size_t>(y)];
    }
  }
}

double distanceToSegment(const QPointF& p, const QPointF& a, const QPointF& b) {
  const QPointF d = b - a;
  const double len2 = d.x() * d.x() + d.y() * d.y();
  if (len2 < 1e-12) return std::hypot(p.x() - a.x(), p.y() - a.y());
  const double t = std::clamp(((p.x() - a.x()) * d.x() + (p.y() - a.y()) * d.y()) / len2, 0.0, 1.0);
  return std::hypot(p.x() - (a.x() + t * d.x()), p.y() - (a.y() + t * d.y()));
}

void simplifyRange(const std::vector<QPointF>& pts, size_t first, size_t last, double tolerance, std::vector<char>& keep) {
  // Iterative, so a long outline cannot run out of stack.
  std::vector<std::pair<size_t, size_t>> todo{{first, last}};
  while (!todo.empty()) {
    const auto [a, b] = todo.back();
    todo.pop_back();
    if (b <= a + 1) continue;
    double worst = -1;
    size_t at = a;
    for (size_t i = a + 1; i < b; ++i) {
      const double d = distanceToSegment(pts[i], pts[a], pts[b]);
      if (d > worst) {
        worst = d;
        at = i;
      }
    }
    if (worst > tolerance) {
      keep[at] = 1;
      todo.push_back({a, at});
      todo.push_back({at, b});
    }
  }
}

// A closed loop with fewer points, none further than `tolerance` from the original: the indices kept.
std::vector<size_t> simplifyLoop(const std::vector<QPointF>& loop, double tolerance) {
  const size_t n = loop.size();
  if (n < 4) {
    std::vector<size_t> all(n);
    for (size_t i = 0; i < n; ++i) all[i] = i;
    return all;
  }
  size_t far = 0;
  double best = -1;
  for (size_t i = 1; i < n; ++i) {
    const double d = std::hypot(loop[i].x() - loop[0].x(), loop[i].y() - loop[0].y());
    if (d > best) {
      best = d;
      far = i;
    }
  }
  std::vector<QPointF> ring(loop);
  ring.push_back(loop[0]);
  std::vector<char> keep(ring.size(), 0);
  keep[0] = keep[far] = keep[n] = 1;
  simplifyRange(ring, 0, far, tolerance, keep);
  simplifyRange(ring, far, n, tolerance, keep);
  std::vector<size_t> out;
  for (size_t i = 0; i < n; ++i)
    if (keep[i]) out.push_back(i);
  return out;
}

double turnAngle(const QPointF& a, const QPointF& b) {
  const double la = std::hypot(a.x(), a.y());
  const double lb = std::hypot(b.x(), b.y());
  if (la < 1e-9 || lb < 1e-9) return 0;
  return std::acos(std::clamp((a.x() * b.x() + a.y() * b.y()) / (la * lb), -1.0, 1.0));
}

// Whether the traced edge really turns sharply at raw[i], or only the simplified outline does
// (a curve cut into straight pieces). Looks a couple of pixels either way along the edge.
bool sharpAt(const std::vector<QPointF>& raw, size_t i, double outlineTurn) {
  const size_t n = raw.size();
  auto walk = [&](int dir) {
    double length = 0;
    size_t at = i;
    for (size_t step = 0; step < n / 2 && length < 2.5; ++step) {
      const size_t to = (at + n + static_cast<size_t>(dir)) % n;
      length += std::hypot(raw[to].x() - raw[at].x(), raw[to].y() - raw[at].y());
      at = to;
    }
    return raw[at];
  };
  const double local = turnAngle(raw[i] - walk(-1), walk(1) - raw[i]);
  return local > outlineTurn * 0.5 + 0.05;
}

double signedArea(const std::vector<QPointF>& loop) {
  double area = 0;
  for (size_t i = 0, j = loop.size() - 1; i < loop.size(); j = i++) area += loop[j].x() * loop[i].y() - loop[i].x() * loop[j].y();
  return area * 0.5;
}

bool inside(const std::vector<QPointF>& loop, const QPointF& p) {
  bool in = false;
  for (size_t i = 0, j = loop.size() - 1; i < loop.size(); j = i++) {
    const QPointF& a = loop[i];
    const QPointF& b = loop[j];
    if ((a.y() > p.y()) != (b.y() > p.y()) && p.x() < (b.x() - a.x()) * (p.y() - a.y()) / (b.y() - a.y()) + a.x()) in = !in;
  }
  return in;
}

}  // namespace

QVector<Shape2DContour> traceImage(const QImage& source, const QRectF& placed, const TraceOptions& options) {
  if (source.isNull() || placed.width() <= 0 || placed.height() <= 0) return {};
  QImage image = source.convertToFormat(QImage::Format_ARGB32);
  const int longest = std::max(image.width(), image.height());
  if (longest > options.maxSide)
    image = image.scaled(image.size() * (static_cast<double>(options.maxSide) / longest), Qt::KeepAspectRatio, Qt::SmoothTransformation);
  const int iw = image.width();
  const int ih = image.height();
  if (iw < 2 || ih < 2) return {};

  // The field: positive on ink, negative on paper, with a border of paper so every outline closes.
  const int w = iw + 2;
  const int h = ih + 2;
  std::vector<float> field(static_cast<size_t>(w) * h, 255.0f);
  for (int y = 0; y < ih; ++y) {
    const QRgb* row = reinterpret_cast<const QRgb*>(image.constScanLine(y));
    for (int x = 0; x < iw; ++x) {
      const QRgb c = row[x];
      const double a = qAlpha(c) / 255.0;
      const double lum = 0.299 * qRed(c) + 0.587 * qGreen(c) + 0.114 * qBlue(c);
      field[static_cast<size_t>(y + 1) * w + (x + 1)] = static_cast<float>(lum * a + 255.0 * (1.0 - a));
    }
  }
  blur(field, w, h, static_cast<int>(std::lround(std::max(0.0, options.smooth))));
  const float level = static_cast<float>(std::clamp(options.threshold, 1, 254)) + 0.5f;
  for (int i = 0; i < w * h; ++i) {
    const bool border = (i % w) == 0 || (i % w) == w - 1 || i / w == 0 || i / w == h - 1;
    field[static_cast<size_t>(i)] = border ? -1.0f : options.light ? field[static_cast<size_t>(i)] - level : level - field[static_cast<size_t>(i)];
  }
  auto value = [&](int x, int y) { return field[static_cast<size_t>(y) * w + x]; };

  // Marching squares. Edge ids: horizontal edge from (x,y) to (x+1,y) is y*w+x; vertical edge from
  // (x,y) to (x,y+1) is w*h + y*w+x. Each cell links the edge where the outline comes in to the
  // edge where it goes out; walking those links gives closed loops.
  const int64_t vertical = static_cast<int64_t>(w) * h;
  std::vector<int32_t> next(static_cast<size_t>(2 * vertical), -1);
  auto edgePoint = [&](int64_t id) {
    const bool v = id >= vertical;
    const int64_t local = v ? id - vertical : id;
    const int x = static_cast<int>(local % w);
    const int y = static_cast<int>(local / w);
    const int x2 = v ? x : x + 1;
    const int y2 = v ? y + 1 : y;
    const float a = value(x, y);
    const float b = value(x2, y2);
    const double t = std::clamp(static_cast<double>(a) / (static_cast<double>(a) - b), 0.0, 1.0);
    return QPointF(x + t * (x2 - x), y + t * (y2 - y));
  };
  for (int cy = 0; cy + 1 < h; ++cy)
    for (int cx = 0; cx + 1 < w; ++cx) {
      // Corners clockwise on screen: top left, top right, bottom right, bottom left.
      const float c[4] = {value(cx, cy), value(cx + 1, cy), value(cx + 1, cy + 1), value(cx, cy + 1)};
      const bool in[4] = {c[0] > 0, c[1] > 0, c[2] > 0, c[3] > 0};
      if (in[0] == in[1] && in[1] == in[2] && in[2] == in[3]) continue;
      const int32_t edges[4] = {static_cast<int32_t>(cy * w + cx), static_cast<int32_t>(vertical + cy * w + cx + 1),
                                static_cast<int32_t>((cy + 1) * w + cx), static_cast<int32_t>(vertical + cy * w + cx)};
      int enters[2], exits[2], ne = 0, nx = 0;
      int order[4];  // crossings in clockwise order: +1 enter, -1 exit, 0 none
      for (int i = 0; i < 4; ++i) {
        const bool a = in[i];
        const bool b = in[(i + 1) % 4];
        order[i] = a == b ? 0 : b ? 1 : -1;
        if (order[i] > 0) enters[ne++] = i;
        if (order[i] < 0) exits[nx++] = i;
      }
      if (ne == 1) {
        next[static_cast<size_t>(edges[enters[0]])] = edges[exits[0]];
        continue;
      }
      // A saddle: the middle of the cell decides whether the two ink corners join.
      const bool middleIn = (c[0] + c[1] + c[2] + c[3]) > 0;
      for (int k = 0; k < 2; ++k) {
        const int e = enters[k];
        int x = e;
        for (int step = 1; step < 4; ++step) {
          const int i = middleIn ? (e - step + 4) % 4 : (e + step) % 4;
          if (order[i] < 0) {
            x = i;
            break;
          }
        }
        next[static_cast<size_t>(edges[e])] = edges[x];
      }
    }

  // Pixels to mm, Y up: the picture's top row is the rectangle's highest Y.
  const double sx = placed.width() / iw;
  const double sy = placed.height() / ih;
  const double pxPerMm = 1.0 / std::max(sx, sy);
  const double minAcross = std::max(0.0, options.speckle) * pxPerMm;
  struct Loop {
    std::vector<QPointF> points;  // in pixels
    std::vector<char> sharp;      // per point: a real corner
    double area = 0;
    QRectF box;
  };
  std::vector<Loop> loops;
  std::vector<char> seen(next.size(), 0);
  for (size_t start = 0; start < next.size(); ++start) {
    if (next[start] < 0 || seen[start]) continue;
    std::vector<QPointF> raw;
    int64_t at = static_cast<int64_t>(start);
    while (at >= 0 && !seen[static_cast<size_t>(at)]) {
      seen[static_cast<size_t>(at)] = 1;
      raw.push_back(edgePoint(at));
      at = next[static_cast<size_t>(at)];
    }
    if (raw.size() < 3) continue;
    Loop loop;
    loop.area = signedArea(raw);
    // A spot (or hole) of about this size across: area of a disc that wide.
    if (std::abs(loop.area) < minAcross * minAcross * 0.785) continue;
    const std::vector<size_t> kept = simplifyLoop(raw, std::max(0.05, options.detail));
    if (kept.size() < 3) continue;
    const size_t m = kept.size();
    for (size_t k = 0; k < m; ++k) {
      const QPointF here = raw[kept[k]];
      const double turn = turnAngle(here - raw[kept[(k + m - 1) % m]], raw[kept[(k + 1) % m]] - here);
      loop.points.push_back(here);
      loop.sharp.push_back(turn > 1.75 || sharpAt(raw, kept[k], turn) ? 1 : 0);  // over 100 degrees is always a corner
    }
    double x0 = 1e300, y0 = 1e300, x1 = -1e300, y1 = -1e300;
    for (const QPointF& p : loop.points) {
      x0 = std::min(x0, p.x());
      y0 = std::min(y0, p.y());
      x1 = std::max(x1, p.x());
      y1 = std::max(y1, p.y());
    }
    loop.box = QRectF(QPointF(x0, y0), QPointF(x1, y1));
    loops.push_back(std::move(loop));
  }

  // What is inside what: an even depth is a shape, an odd one a hole. Each shape and the holes
  // straight inside it share a cut number, so a hole never cuts an island standing in it.
  const int n = static_cast<int>(loops.size());
  std::vector<int> depth(static_cast<size_t>(n), 0), parent(static_cast<size_t>(n), -1);
  std::vector<int> byArea(static_cast<size_t>(n));
  for (int i = 0; i < n; ++i) byArea[static_cast<size_t>(i)] = i;
  std::sort(byArea.begin(), byArea.end(), [&](int a, int b) { return std::abs(loops[a].area) > std::abs(loops[b].area); });
  for (int k = 0; k < n; ++k) {
    const int i = byArea[static_cast<size_t>(k)];
    const QPointF probe = loops[static_cast<size_t>(i)].points.front();
    for (int m = k - 1; m >= 0; --m) {  // the smallest bigger loop around it is its parent
      const int j = byArea[static_cast<size_t>(m)];
      if (!loops[static_cast<size_t>(j)].box.contains(probe) || !inside(loops[static_cast<size_t>(j)].points, probe)) continue;
      parent[static_cast<size_t>(i)] = j;
      depth[static_cast<size_t>(i)] = depth[static_cast<size_t>(j)] + 1;
      break;
    }
  }
  std::vector<int> group(static_cast<size_t>(n), 0);
  int groups = 0;
  for (int k = 0; k < n; ++k) {
    const int i = byArea[static_cast<size_t>(k)];
    group[static_cast<size_t>(i)] = depth[static_cast<size_t>(i)] % 2 == 0 ? ++groups : group[static_cast<size_t>(parent[static_cast<size_t>(i)])];
  }

  QVector<Shape2DContour> out;
  out.reserve(n);
  for (int k = 0; k < n; ++k) {
    const int i = byArea[static_cast<size_t>(k)];
    const std::vector<QPointF>& px = loops[static_cast<size_t>(i)].points;
    std::vector<QPointF> mm(px.size());
    for (size_t p = 0; p < px.size(); ++p)
      mm[p] = QPointF(placed.left() + (px[p].x() - 0.5) * sx, placed.bottom() - (px[p].y() - 0.5) * sy);
    std::vector<char> sharp = loops[static_cast<size_t>(i)].sharp;
    if (signedArea(mm) < 0) {  // every outline counter-clockwise
      std::reverse(mm.begin(), mm.end());
      std::reverse(sharp.begin(), sharp.end());
    }
    Shape2DContour contour;
    contour.closed = true;
    contour.hole = depth[static_cast<size_t>(i)] % 2 == 1;
    contour.cut = group[static_cast<size_t>(i)];
    const size_t m = mm.size();
    for (size_t p = 0; p < m; ++p) {
      Shape2DNode node;
      node.pos = mm[p];
      if (options.curves) {
        const QPointF prev = mm[(p + m - 1) % m];
        const QPointF nxt = mm[(p + 1) % m];
        const QPointF dIn = node.pos - prev;
        const QPointF dOut = nxt - node.pos;
        const double lIn = std::hypot(dIn.x(), dIn.y());
        const double lOut = std::hypot(dOut.x(), dOut.y());
        if (lIn > 1e-9 && lOut > 1e-9 && !sharp[p]) {
          {
            QPointF dir = nxt - prev;
            const double l = std::hypot(dir.x(), dir.y());
            if (l > 1e-9) {
              dir /= l;
              node.inHandle = -dir * (lIn / 3.0);
              node.outHandle = dir * (lOut / 3.0);
            }
          }
        }
      }
      contour.nodes.push_back(node);
    }
    out.push_back(contour);
  }
  return out;
}

}  // namespace shape2d
