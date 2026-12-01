#pragma once

// DaedalCAD.log, for when DaedalCAD will not start or misbehaves. Started with --debug, DaedalCAD
// writes it line by line from the first thing main() does, so it is there even when DaedalCAD stops
// halfway: the system, each start-up step, how Qt loads its plugins and sets up OpenGL, and Qt's
// messages. A start-up that hangs saves hang-<time>.dmp (Windows).
//
// Without --debug nothing is written, except when DaedalCAD crashes: then the lines kept in memory
// go to the log after all, with crash-<time>.dmp and a message saying where (Windows).
//
// Folder: logs next to DaedalCAD.exe (for the installed copy %LOCALAPPDATA%\Programs\DaedalCAD\logs).
// When that cannot be written: %LOCALAPPDATA%\DaedalCAD\logs on Windows, ~/.local/state/DaedalCAD/logs
// elsewhere, and the temp folder last. The run before is kept as DaedalCAD-previous.log.

#include <QString>

namespace startuplog {

// The first thing main() does, before QApplication: notes what DaedalCAD is running on, and with
// --debug opens the log and turns Qt's own logging on (which has to happen before QApplication).
void begin(int argc, char** argv);
// A step of the start-up (or anything else worth a line), with the time since begin().
void note(const QString& line);
// Sends Qt's messages to the log too (warnings and worse; everything with --debug).
void captureQtMessages();
// The window is up and drawn: stops the hang watch.
void startupFinished();
// The last line, from main() after the event loop.
void end(int exitCode);

QString folder();
QString filePath();
// Started with --debug.
bool enabled();

}  // namespace startuplog
