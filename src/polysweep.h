// Triangulating a flat polygon with holes by a sweep from top to bottom: first diagonals that cut it
// into pieces that are monotone in Y, then each piece with a stack. The time grows with n log n, also
// with thousands of holes (a circuit board's face), where hole-by-hole methods take minutes.
// Rings: the outline anticlockwise, holes clockwise (the inside on the left of every edge).
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace polysweep {

struct Pt {
  double x, y;
};

// out: triangles as index triples into the rings one after the other (ring 0 first), anticlockwise.
// False when the input is not a clean polygon; callers check the result too and fall back to a
// slower, more forgiving triangulation.
inline bool triangulate(const std::vector<std::vector<Pt>>& rings, std::vector<int>* out) {
  std::vector<Pt> p;
  std::vector<int> next, prev;
  for (const auto& ring : rings) {
    const int base = static_cast<int>(p.size());
    const int n = static_cast<int>(ring.size());
    if (n < 3) return false;
    for (int i = 0; i < n; ++i) {
      p.push_back(ring[static_cast<size_t>(i)]);
      next.push_back(base + (i + 1) % n);
      prev.push_back(base + (i + n - 1) % n);
    }
  }
  const int n = static_cast<int>(p.size());
  // Snapped to a very fine grid: outlines from CAD files put many corners at the same height give
  // or take rounding noise, and the sweep needs those to be exactly the same or clearly not.
  {
    double x0 = 1e300, y0 = 1e300, x1 = -1e300, y1 = -1e300;
    for (const Pt& q : p) {
      x0 = std::min(x0, q.x);
      y0 = std::min(y0, q.y);
      x1 = std::max(x1, q.x);
      y1 = std::max(y1, q.y);
    }
    const double step = std::max(x1 - x0, y1 - y0) * 1e-11;
    if (!(step > 0)) return false;
    for (Pt& q : p) {
      q.x = x0 + std::round((q.x - x0) / step) * step;
      q.y = y0 + std::round((q.y - y0) / step) * step;
    }
  }
  // "a above b": higher Y, or the same Y and smaller X. A strict order on distinct points.
  auto above = [&](int a, int b) { return p[a].y > p[b].y || (p[a].y == p[b].y && p[a].x < p[b].x); };
  auto cross = [&](int o, int a, int b) { return (p[a].x - p[o].x) * (p[b].y - p[o].y) - (p[a].y - p[o].y) * (p[b].x - p[o].x); };
  std::vector<int> order(static_cast<size_t>(n));
  for (int i = 0; i < n; ++i) order[static_cast<size_t>(i)] = i;
  std::sort(order.begin(), order.end(), [&](int a, int b) { return above(a, b); });
  for (int k = 1; k < n; ++k)
    if (p[order[k]].x == p[order[k - 1]].x && p[order[k]].y == p[order[k - 1]].y) return false;  // a repeated point

  enum Kind { Start, End, Split, Merge, Regular };
  std::vector<Kind> kind(static_cast<size_t>(n));
  for (int v = 0; v < n; ++v) {
    const int a = prev[v], b = next[v];
    const bool convex = cross(a, v, b) > 0;
    if (above(v, a) && above(v, b)) kind[v] = convex ? Start : Split;
    else if (above(a, v) && above(b, v)) kind[v] = convex ? End : Merge;
    else kind[v] = Regular;
  }

  // The edges the sweep line crosses with the inside on their right (edge i runs from i to next[i]).
  std::vector<int> active;
  std::vector<int> helper(static_cast<size_t>(n), -1);
  std::vector<std::pair<int, int>> diagonals;
  auto xAt = [&](int e, double y) {
    const Pt& a = p[e];
    const Pt& b = p[next[e]];
    if (a.y == b.y) return std::max(a.x, b.x);
    return a.x + (y - a.y) * (b.x - a.x) / (b.y - a.y);
  };
  auto leftOf = [&](int v) {
    int best = -1;
    double bestX = -1e300;
    for (int e : active) {
      if (e == v || next[e] == v) continue;
      const double x = xAt(e, p[v].y);
      if (x <= p[v].x && x > bestX) {
        bestX = x;
        best = e;
      }
    }
    return best;
  };
  auto remove = [&](int e) {
    auto it = std::find(active.begin(), active.end(), e);
    if (it == active.end()) return false;
    *it = active.back();
    active.pop_back();
    return true;
  };
  auto mergeHelper = [&](int e, int v) {
    if (helper[e] >= 0 && kind[helper[e]] == Merge) diagonals.push_back({v, helper[e]});
  };
  for (int v : order) {
    const int ePrev = prev[v];  // the edge arriving at v
    switch (kind[v]) {
      case Start:
        active.push_back(v);
        helper[v] = v;
        break;
      case End:
        mergeHelper(ePrev, v);
        if (!remove(ePrev)) return false;
        break;
      case Split: {
        const int e = leftOf(v);
        if (e < 0) return false;
        diagonals.push_back({v, helper[e]});
        helper[e] = v;
        active.push_back(v);
        helper[v] = v;
        break;
      }
      case Merge: {
        mergeHelper(ePrev, v);
        if (!remove(ePrev)) return false;
        const int e = leftOf(v);
        if (e < 0) return false;
        mergeHelper(e, v);
        helper[e] = v;
        break;
      }
      case Regular:
        if (above(prev[v], v)) {  // going down: the inside is on the right
          mergeHelper(ePrev, v);
          if (!remove(ePrev)) return false;
          active.push_back(v);
          helper[v] = v;
        } else {
          const int e = leftOf(v);
          if (e < 0) return false;
          mergeHelper(e, v);
          helper[e] = v;
        }
        break;
    }
  }

  // Pieces: walk the edges and diagonals as half-edges; at each corner take the next one clockwise.
  struct Half {
    int from, to;
  };
  std::vector<Half> halves;
  halves.reserve(static_cast<size_t>(n) + 2 * diagonals.size());
  for (int v = 0; v < n; ++v) halves.push_back({v, next[v]});
  for (const auto& [a, b] : diagonals) {
    if (a == b) return false;
    halves.push_back({a, b});
    halves.push_back({b, a});
  }
  // The outgoing half-edges of each corner.
  std::vector<int> firstOut(static_cast<size_t>(n) + 1, 0);
  for (const Half& h : halves) ++firstOut[static_cast<size_t>(h.from) + 1];
  for (int v = 0; v < n; ++v) firstOut[static_cast<size_t>(v) + 1] += firstOut[static_cast<size_t>(v)];
  std::vector<int> outs(halves.size());
  {
    std::vector<int> fill(firstOut.begin(), firstOut.end() - 1);
    for (int h = 0; h < static_cast<int>(halves.size()); ++h) outs[static_cast<size_t>(fill[halves[h].from]++)] = h;
  }
  auto angle = [&](int h) { return std::atan2(p[halves[h].to].y - p[halves[h].from].y, p[halves[h].to].x - p[halves[h].from].x); };
  // The next half-edge round the piece on the left of h (from u to v): at v, the outgoing one first
  // reached turning clockwise from the direction back to u.
  auto nextHalf = [&](int h) {
    const int v = halves[h].to;
    const int u = halves[h].from;
    const int begin = firstOut[v], end = firstOut[v + 1];
    const int count = end - begin;
    if (count == 1) return outs[static_cast<size_t>(begin)];
    const double back = std::atan2(p[u].y - p[v].y, p[u].x - p[v].x);
    int best = -1;
    double bestTurn = 1e300;
    for (int k = begin; k < end; ++k) {
      const int o = outs[static_cast<size_t>(k)];
      if (halves[o].to == u) continue;
      double turn = back - angle(o);
      while (turn <= 0) turn += 6.283185307179586;
      if (turn < bestTurn) {
        bestTurn = turn;
        best = o;
      }
    }
    return best;
  };
  std::vector<char> used(halves.size(), 0);
  std::vector<char> leftChain(static_cast<size_t>(n), 0);
  std::vector<int> piece;
  out->clear();
  out->reserve(static_cast<size_t>(3 * n));
  for (int start = 0; start < static_cast<int>(halves.size()); ++start) {
    if (used[static_cast<size_t>(start)]) continue;
    piece.clear();
    int h = start;
    while (!used[static_cast<size_t>(h)]) {
      used[static_cast<size_t>(h)] = 1;
      piece.push_back(halves[h].from);
      h = nextHalf(h);
      if (h < 0) return false;
      if (piece.size() > static_cast<size_t>(n)) return false;
    }
    if (h != start || piece.size() < 3) return false;
    // A Y-monotone piece, anticlockwise: from its top, the chain along it goes down the left side.
    const int m = static_cast<int>(piece.size());
    int top = 0, bottom = 0;
    for (int k = 1; k < m; ++k) {
      if (above(piece[static_cast<size_t>(k)], piece[static_cast<size_t>(top)])) top = k;
      if (above(piece[static_cast<size_t>(bottom)], piece[static_cast<size_t>(k)])) bottom = k;
    }
    // Corners from the top down, merging the left chain (forward from the top) and the right one.
    std::vector<int> sorted;
    sorted.reserve(static_cast<size_t>(m));
    sorted.push_back(piece[static_cast<size_t>(top)]);
    int left = (top + 1) % m, right = (top + m - 1) % m;
    while (true) {
      if (left == bottom && right == bottom) {
        sorted.push_back(piece[static_cast<size_t>(bottom)]);
        break;
      }
      const bool takeLeft = right == bottom ? true : left == bottom ? false : above(piece[static_cast<size_t>(left)], piece[static_cast<size_t>(right)]);
      if (takeLeft) {
        sorted.push_back(piece[static_cast<size_t>(left)]);
        leftChain[static_cast<size_t>(piece[static_cast<size_t>(left)])] = 1;
        left = (left + 1) % m;
      } else {
        sorted.push_back(piece[static_cast<size_t>(right)]);
        leftChain[static_cast<size_t>(piece[static_cast<size_t>(right)])] = 0;
        right = (right + m - 1) % m;
      }
      if (static_cast<int>(sorted.size()) > m) return false;
    }
    if (static_cast<int>(sorted.size()) != m) return false;
    // The stack walk.
    std::vector<int> stack{sorted[0], sorted[1]};
    auto addTriangle = [&](int a, int b, int c) {
      // Keep every triangle anticlockwise.
      if (cross(a, b, c) < 0) std::swap(b, c);
      out->insert(out->end(), {a, b, c});
    };
    for (int k = 2; k < m - 1; ++k) {
      const int u = sorted[static_cast<size_t>(k)];
      if (leftChain[static_cast<size_t>(u)] != leftChain[static_cast<size_t>(stack.back())]) {
        for (size_t s = stack.size() - 1; s > 0; --s) addTriangle(u, stack[s], stack[s - 1]);
        const int last = stack.back();
        stack = {last, u};
      } else {
        int popped = stack.back();
        stack.pop_back();
        while (!stack.empty()) {
          const int w = stack.back();
          // The diagonal u-w is inside when the turn u, popped, w goes the right way for u's side.
          const double turn = cross(u, popped, w);
          const bool inside = leftChain[static_cast<size_t>(u)] ? turn < 0 : turn > 0;
          if (!inside) break;
          addTriangle(u, popped, w);
          popped = w;
          stack.pop_back();
        }
        stack.push_back(popped);
        stack.push_back(u);
      }
    }
    const int last = sorted[static_cast<size_t>(m - 1)];
    for (size_t s = stack.size() - 1; s > 0; --s) addTriangle(last, stack[s], stack[s - 1]);
  }
  return true;
}

}  // namespace polysweep
