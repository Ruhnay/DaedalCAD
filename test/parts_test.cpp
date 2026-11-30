// Assembly mode's parts: which part an object is in (through the group it sits in), naming new
// parts, and parts following their objects through group, ungroup, repeat, duplicate and removal.
#include <QGuiApplication>
#include <QStringList>
#include <cstdio>
#include "document.h"

static int failures = 0;

static void expect(bool ok, const char* what) {
  std::printf("%s %s\n", ok ? "  ok  " : "  FAIL", what);
  if (!ok) ++failures;
}

int main(int argc, char** argv) {
  QGuiApplication app(argc, argv);
  Document doc;
  const QString a = doc.addShape(QStringLiteral("box"), 0, 0);
  const QString b = doc.addShape(QStringLiteral("cylinder"), 40, 0);
  const QString c = doc.addShape(QStringLiteral("sphere"), -40, 0);
  const QString d = doc.addShape(QStringLiteral("box"), 0, 40);

  const QString p1 = doc.createPart(QStringList{a, b});
  const QString p2 = doc.createPart(QStringList{c});
  expect(doc.findPart(p1) && doc.findPart(p1)->name == QStringLiteral("Part 1"), "first part is Part 1");
  expect(doc.findPart(p2) && doc.findPart(p2)->name == QStringLiteral("Part 2"), "second part is Part 2");
  expect(doc.partOf(a) == p1 && doc.partOf(b) == p1 && doc.partOf(c) == p2, "objects are in their parts");
  expect(doc.partOf(d).isEmpty(), "an object not put in a part is in none");
  expect(doc.createPart(QStringList{}).isEmpty(), "a part needs something in it");

  // A group made of objects in a part is in that part; what is inside it follows the group.
  QString error;
  expect(doc.groupSelected(QStringList{a, b}, &error), "group the two objects of Part 1");
  const QString group = doc.nodes.back().id;
  expect(doc.partOf(group) == p1 && doc.partOf(a) == p1, "the group and its contents are in Part 1");
  expect(doc.topLevelOf(a) == group, "an object inside a group belongs to the group on the bed");
  doc.assignToPart(QStringList{a}, p2);  // picking an object inside moves the whole group
  expect(doc.partOf(group) == p2 && doc.partOf(b) == p2, "moving an object inside a group moves the group");
  doc.assignToPart(QStringList{group}, p1);
  expect(doc.ungroup(group, &error), "ungroup");
  expect(doc.partOf(a) == p1 && doc.partOf(b) == p1, "ungrouped objects stay in the group's part");

  // A repeat and a copy stay in the part.
  const double move[3] = {10, 0, 0}, turn[3] = {0, 0, 0}, size[3] = {1, 1, 1};
  expect(doc.repeat(QStringList{c}, 3, move, turn, size, &error), "repeat the sphere");
  const QString pattern = doc.nodes.back().id;
  expect(doc.partOf(pattern) == p2, "a repeat stays in the part of what it repeats");
  doc.duplicate(a);
  expect(doc.partOf(doc.nodes.back().id) == p1, "a copy is in the same part");

  // Removing a part leaves its objects, in no part; part names reuse the first free number.
  doc.removePart(p1);
  expect(!doc.findPart(p1) && doc.partOf(a).isEmpty() && doc.find(a), "removing a part keeps its objects");
  const QString p3 = doc.createPart(QStringList{d});
  expect(doc.findPart(p3) && doc.findPart(p3)->name == QStringLiteral("Part 1"), "the next new part takes the free name Part 1");
  const QString empty = doc.addPart();
  expect(doc.findPart(empty) && doc.findPart(empty)->name == QStringLiteral("Part 3"), "an empty part can be added (Assembly starts with one)");
  doc.assignToPart(QStringList{d}, QString());
  expect(doc.partOf(d).isEmpty(), "an object can be taken out of its part");

  std::printf("%d failure%s\n", failures, failures == 1 ? "" : "s");
  return failures ? 1 : 0;
}
