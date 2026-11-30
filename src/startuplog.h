#pragma once

// DaedalCAD.log: what happened while DaedalCAD started (and Qt's warnings after that), written
// line by line so it is there even when DaedalCAD stops halfway. On Windows it also catches a crash
// (crash-<time>.dmp plus a message) and a start-up that hangs (hang-<time>.dmp).
//
// Folder: %LOCALAPPDATA%\DaedalCAD\logs on Windows, ~/.local/state/DaedalCAD/logs elsewhere. The
// run before is kept as DaedalCAD-previous.log.
//
// Detailed mode (Qt's plugin loading, the OpenGL setup and Qt's debug messages too): build with
// -DDAEDALCAD_DEBUG_LOG=ON, start with --debug-log, or set DAEDALCAD_DEBUG_LOG=1.

#include <QString>

namespace startuplog {

// The first thing main() does, before QApplication: opens the log and writes what DaedalCAD is
// running on. Also sets Qt's logging up for detailed mode, which has to happen before QApplication.
void begin(int argc, char** argv);
// A step of the start-up (or anything else worth a line), with the time since begin().
void note(const QString& line);
// Sends Qt's messages to the log too (warnings and worse; everything in detailed mode).
void captureQtMessages();
// The window is up and drawn: stops the hang watch.
void startupFinished();
// The last line, from main() after the event loop.
void end(int exitCode);

QString folder();
QString filePath();
bool detailed();

}  // namespace startuplog
