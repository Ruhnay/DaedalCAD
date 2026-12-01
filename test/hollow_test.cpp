// Hollow with open sides: the opening takes away only the wall between the inside and that side.
// A dome open at the bottom used to lose a ring of its side wall (the opening was cut as wide as
// the inside's widest outline, up to the inside's middle), so its top came loose.
#include <QGuiApplication>
#include <QElapsedTimer>
#include <QHash>
#include <QStringList>
#include <cmath>
#include <cstdio>
#include <numeric>
#include <vector>
#include "document.h"
#include "evaluator.h"

static int failures = 0;

static void expect(bool ok, const char* what) {
  std::printf("%s %s\n", ok ? "  ok  " : "  FAIL", what);
  if (!ok) ++failures;
}

static double volumeOf(const CpuMesh& mesh) {
  double volume = 0;
  for (size_t t = 0; t + 2 < mesh.indices.size(); t += 3) {
    auto p = [&](int k) {
      const uint32_t i = mesh.indices[t + k];
      return std::array<double, 3>{mesh.vertices[i * 3], mesh.vertices[i * 3 + 1], mesh.vertices[i * 3 + 2]};
    };
    const auto a = p(0), b = p(1), c = p(2);
    volume += (a[0] * (b[1] * c[2] - b[2] * c[1]) - a[1] * (b[0] * c[2] - b[2] * c[0]) + a[2] * (b[0] * c[1] - b[1] * c[0])) / 6.0;
  }
  return volume;
}

// Separate pieces: triangles joined through shared corners (welded by position).
static int piecesOf(const CpuMesh& mesh) {
  QHash<QString, int> weld;
  std::vector<int> id(mesh.vertices.size() / 3);
  for (size_t i = 0; i < id.size(); ++i) {
    const QString key = QStringLiteral("%1 %2 %3").arg(std::lround(mesh.vertices[i * 3] * 1e4)).arg(std::lround(mesh.vertices[i * 3 + 1] * 1e4)).arg(std::lround(mesh.vertices[i * 3 + 2] * 1e4));
    id[i] = weld.value(key, -1);
    if (id[i] < 0) {
      id[i] = weld.size();
      weld.insert(key, id[i]);
    }
  }
  std::vector<int> parent(weld.size());
  std::iota(parent.begin(), parent.end(), 0);
  std::function<int(int)> root = [&](int v) { return parent[v] == v ? v : parent[v] = root(parent[v]); };
  for (size_t t = 0; t + 2 < mesh.indices.size(); t += 3)
    for (int k = 1; k < 3; ++k) parent[root(id[mesh.indices[t + k]])] = root(id[mesh.indices[t]]);
  int count = 0;
  for (size_t v = 0; v < parent.size(); ++v) count += root(static_cast<int>(v)) == static_cast<int>(v) ? 1 : 0;
  return count;
}

// The widest the solid is at height z (from its triangles crossing that height).
static double widestAt(const CpuMesh& mesh, double z) {
  double widest = 0;
  for (size_t t = 0; t + 2 < mesh.indices.size(); t += 3)
    for (int k = 0; k < 3; ++k) {
      const uint32_t a = mesh.indices[t + k], b = mesh.indices[t + (k + 1) % 3];
      const double za = mesh.vertices[a * 3 + 2], zb = mesh.vertices[b * 3 + 2];
      if ((za - z) * (zb - z) > 0 || za == zb) continue;
      const double f = (z - za) / (zb - za);
      const double x = mesh.vertices[a * 3] + f * (mesh.vertices[b * 3] - mesh.vertices[a * 3]);
      const double y = mesh.vertices[a * 3 + 1] + f * (mesh.vertices[b * 3 + 1] - mesh.vertices[a * 3 + 1]);
      widest = std::max(widest, std::hypot(x, y));
    }
  return widest;
}

static double lowest(const CpuMesh& mesh) {
  double z = 1e9;
  for (size_t i = 2; i < mesh.vertices.size(); i += 3) z = std::min<double>(z, mesh.vertices[i]);
  return z;
}

static CpuMesh hollow(const QString& shape, double sx, double sy, double sz, double wall, int open, QString* error) {
  Document doc;
  const QString id = doc.addShape(shape, 0, 0);
  Node* node = doc.find(id);
  node->size[0] = sx;
  node->size[1] = sy;
  node->size[2] = sz;
  node->radius = sx / 2;  // round shapes take their size from the radius
  node->shellWall = wall;
  node->shellOpen = open;
  return evaluateSolid(doc, QStringList{id}, error);
}

int main(int argc, char** argv) {
  QGuiApplication app(argc, argv);
  QString error;
  const double pi = 3.14159265358979;

  // A dome (radius 40, height 40), 2 mm walls, open at the bottom. The inside is a cap of the
  // 38 mm ball, from 2 mm up; the opening takes the 2 mm floor under it.
  const CpuMesh dome = hollow(QStringLiteral("hemisphere"), 80, 80, 40, 2, 16, &error);
  const double R = 40, w = 2, H = (R - w) - w;
  const double expected = 2.0 / 3.0 * pi * R * R * R - pi * H * H * (3 * (R - w) - H) / 3.0 - pi * ((R - w) * (R - w) - w * w) * w;
  const double base = lowest(dome);
  std::printf("dome open below: %d piece(s), volume %.0f mm3 (about %.0f)\n", piecesOf(dome), volumeOf(dome), expected);
  expect(piecesOf(dome) == 1, "a dome open below stays one piece");
  expect(std::abs(volumeOf(dome) - expected) < 0.02 * expected, "its wall is all there (volume)");
  bool sideWall = true;
  for (double h : {5.0, 15.0, 20.0, 25.0, 35.0}) {
    const double outer = std::sqrt(R * R - h * h);
    if (std::abs(widestAt(dome, base + h) - outer) > 0.3) sideWall = false;
  }
  expect(sideWall, "its outside is whole at every height");

  // A sphere open at the bottom: the opening is what the inside casts downward, never more.
  const CpuMesh ball = hollow(QStringLiteral("sphere"), 60, 60, 60, 2, 16, &error);
  // Its top is whole, so its middle is 30 mm below it (the bottom is open now).
  double ballTop = -1e9;
  for (size_t i = 2; i < ball.vertices.size(); i += 3) ballTop = std::max<double>(ballTop, ball.vertices[i]);
  const double ballBase = ballTop - 60;
  std::printf("sphere open below: %d piece(s), volume %.0f mm3\n", piecesOf(ball), volumeOf(ball));
  expect(piecesOf(ball) == 1, "a sphere open below stays one piece");
  expect(std::abs(widestAt(ball, ballBase + 30) - 30) < 0.3 && std::abs(widestAt(ball, ballBase + 50) - std::sqrt(900.0 - 400.0)) < 0.3,
         "its upper half is whole");

  // A box open at the top: a tray, exactly.
  const CpuMesh tray = hollow(QStringLiteral("box"), 40, 30, 20, 2, 32, &error);
  const double trayVolume = 40 * 30 * 20 - 36 * 26 * 18;
  std::printf("box open on top: %d piece(s), volume %.1f mm3 (exactly %.1f)\n", piecesOf(tray), volumeOf(tray), trayVolume);
  expect(piecesOf(tray) == 1 && std::abs(volumeOf(tray) - trayVolume) < 1.0, "a box open on top is a tray");

  // A box open at both ends: a tube.
  const CpuMesh tube = hollow(QStringLiteral("box"), 40, 30, 20, 2, 16 | 32, &error);
  const double tubeVolume = (40 * 30 - 36 * 26) * 20.0;
  std::printf("box open both ends: %d piece(s), volume %.1f mm3 (exactly %.1f)\n", piecesOf(tube), volumeOf(tube), tubeVolume);
  expect(piecesOf(tube) == 1 && std::abs(volumeOf(tube) - tubeVolume) < 1.0, "a box open at both ends is a tube");

  // A cylinder open on one side (along X).
  const CpuMesh pipe = hollow(QStringLiteral("cylinder"), 30, 30, 40, 2, 2, &error);
  std::printf("cylinder open at +X: %d piece(s), volume %.0f mm3\n", piecesOf(pipe), volumeOf(pipe));
  expect(piecesOf(pipe) == 1, "a cylinder open at one side stays one piece");

  // A star (not convex inside, so the slices are used), open on top: a star-shaped tray. Its
  // inside is a prism, so the opening is the inside's top face area times the wall.
  {
    auto star = [&](double wall, int open) {
      Document doc;
      const QString id = doc.addShape(QStringLiteral("starflat"), 0, 0);
      Node* node = doc.find(id);
      node->size[2] = 12;
      node->shellWall = wall;
      node->shellOpen = open;
      return evaluateSolid(doc, QStringList{id}, &error);
    };
    QElapsedTimer clock;
    clock.start();
    const CpuMesh full = star(0, 0);
    const CpuMesh closed = star(1.5, 0);
    const CpuMesh tray = star(1.5, 32);
    const double inside = volumeOf(full) - volumeOf(closed);
    const double expectedTray = volumeOf(closed) - inside * 1.5 / (12 - 3.0);
    std::printf("star open on top: %d piece(s), volume %.1f mm3 (about %.1f), %lld ms\n", piecesOf(tray), volumeOf(tray), expectedTray,
                static_cast<long long>(clock.elapsed()));
    expect(piecesOf(tray) == 1, "a star open on top stays one piece");
    expect(std::abs(volumeOf(tray) - expectedTray) < 0.02 * expectedTray, "it loses just its top over the inside");
    expect(std::abs(widestAt(tray, lowest(tray) + 6) - widestAt(full, lowest(full) + 6)) < 0.05, "its outside wall is whole");
  }

  std::printf("%d failure%s\n", failures, failures == 1 ? "" : "s");
  return failures ? 1 : 0;
}
