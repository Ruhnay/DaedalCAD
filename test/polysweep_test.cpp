// The sweep triangulator for flat faces: random outlines with holes (also holes in rows at the same
// height give or take rounding noise, as on a circuit board) come out right: every triangle
// anticlockwise, the area exact, n + 2 holes - 2 triangles. And thousands of holes stay fast.

#include "polysweep.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <random>
#include <string>

namespace {

int failures = 0;

void check(bool condition, const std::string& what) {
  if (!condition) {
    ++failures;
    std::printf("FAIL: %s\n", what.c_str());
  }
}

double area(const std::vector<polysweep::Pt>& r) {
  double a = 0;
  for (size_t i = 0, j = r.size() - 1; i < r.size(); j = i++) a += r[j].x * r[i].y - r[i].x * r[j].y;
  return a / 2;
}

// True when the triangles cover the rings exactly.
bool covers(const std::vector<std::vector<polysweep::Pt>>& rings, const std::vector<int>& triangles) {
  std::vector<polysweep::Pt> all;
  double want = 0;
  for (const auto& r : rings) {
    all.insert(all.end(), r.begin(), r.end());
    want += area(r);
  }
  double got = 0;
  for (size_t k = 0; k + 2 < triangles.size(); k += 3) {
    const double a = area({all[triangles[k]], all[triangles[k + 1]], all[triangles[k + 2]]});
    if (a < -1e-12) return false;
    got += a;
  }
  const size_t expected = all.size() + 2 * (rings.size() - 1) - 2;
  return std::abs(got - want) <= 1e-6 * std::abs(want) && triangles.size() / 3 == expected;
}

}  // namespace

int main() {
  std::mt19937 random(7);
  std::uniform_real_distribution<double> unit(0, 1);
  int wrong = 0, refused = 0;
  for (int trial = 0; trial < 3000; ++trial) {
    std::vector<std::vector<polysweep::Pt>> rings;
    std::vector<polysweep::Pt> outer;
    const int kind = trial % 3;
    if (kind == 0) {  // a square with a point every mm: many corners in a line and at one height
      for (int i = 0; i < 40; ++i) outer.push_back({double(i), 0});
      for (int i = 0; i < 40; ++i) outer.push_back({40, double(i)});
      for (int i = 40; i > 0; --i) outer.push_back({double(i), 40});
      for (int i = 40; i > 0; --i) outer.push_back({0, double(i)});
    } else {
      const int corners = 8 + static_cast<int>(random() % 60);
      for (int i = 0; i < corners; ++i) {
        const double a = 2 * 3.141592653589793 * i / corners, r = 14 + 6 * unit(random) * (kind == 2 ? 1 : 0.3);
        outer.push_back({20 + r * std::cos(a), 20 + r * std::sin(a)});
      }
    }
    rings.push_back(outer);
    const int grid = 1 + static_cast<int>(random() % 6);
    const int sides = (trial % 2) ? 4 : 3 + static_cast<int>(random() % 20);
    for (int a = 0; a < grid; ++a)
      for (int b = 0; b < grid; ++b) {
        const double cx = 20 + (a - (grid - 1) / 2.0) * 16.0 / grid;
        const double cy = 20 + (b - (grid - 1) / 2.0) * 16.0 / grid;
        const bool rows = trial % 5 == 3;  // identical holes in rows, heights off by rounding noise
        const double r = rows ? 5.0 / grid * 0.6 : 5.0 / grid * (0.4 + 0.5 * unit(random));
        std::vector<polysweep::Pt> hole;
        for (int i = 0; i < sides; ++i) {
          const double t = -2 * 3.141592653589793 * i / sides + (trial % 4 == 1 ? 0 : 0.785398);
          hole.push_back({cx + r * std::cos(t), cy + r * std::sin(t) + (rows ? (unit(random) - 0.5) * 1e-13 : 0)});
        }
        rings.push_back(hole);
      }
    std::vector<int> triangles;
    if (!polysweep::triangulate(rings, &triangles)) ++refused;
    else if (!covers(rings, triangles)) ++wrong;
  }
  check(wrong == 0, std::to_string(wrong) + " of 3000 random polygons triangulated wrong");
  check(refused == 0, std::to_string(refused) + " of 3000 random polygons refused");

  // A board: 3390 round holes of 79 points.
  std::vector<std::vector<polysweep::Pt>> board{{{0, 0}, {147, 0}, {147, 100}, {0, 100}}};
  for (int a = 0; a < 113; ++a)
    for (int b = 0; b < 30; ++b) {
      std::vector<polysweep::Pt> hole;
      for (int i = 0; i < 79; ++i) {
        const double t = -2 * 3.141592653589793 * i / 79;
        hole.push_back({1 + a * 1.3 + 0.3 * std::cos(t), 2 + b * 3.2 + (a % 2) * 0.7 + 0.3 * std::sin(t)});
      }
      board.push_back(hole);
    }
  std::vector<int> triangles;
  const auto start = std::chrono::steady_clock::now();
  const bool ok = polysweep::triangulate(board, &triangles);
  const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
  check(ok && covers(board, triangles), "board with 3390 holes");
  check(seconds < 5, "board with 3390 holes in under 5 s (took " + std::to_string(seconds) + " s)");

  check(!polysweep::triangulate({{{0, 0}, {1, 0}}}, &triangles), "a ring of two points is refused");
  if (failures == 0) std::printf("polysweep: all checks passed\n");
  return failures == 0 ? 0 : 1;
}
