#include "startuplog.h"

#include <QByteArray>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QStringList>
#include <QSysInfo>
#include <QtGlobal>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <mutex>
#include <thread>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <dbghelp.h>
#endif

#ifndef DAEDALCAD_VERSION
#define DAEDALCAD_VERSION "0.0.0-dev"
#endif

namespace startuplog {
namespace {

// Allocated once and never freed: the hang watch and late Qt messages may still use them while the
// process is shutting down, after static objects would have been destroyed.
std::mutex& lock() {
  static auto* mutex = new std::mutex;
  return *mutex;
}
std::condition_variable& watchSignal() {
  static auto* signal = new std::condition_variable;
  return *signal;
}

std::FILE* file = nullptr;
QString logFolder;
QString logPath;
QString programFolder;  // where DaedalCAD.exe is
QElapsedTimer clock;
bool enabledMode = false;  // started with --debug: the log is written as it goes
// The lines so far, kept in memory either way: a crash writes them out even without --debug.
QStringList memory;
constexpr int kMemoryLines = 400;
QString lastStep = QStringLiteral("starting");
std::atomic<bool> finished{false};
std::atomic<bool> reported{false};  // a crash is reported once, however many handlers see it
long long written = 0;
bool full = false;
QtMessageHandler previousHandler = nullptr;
constexpr long long kMaxBytes = 4LL * 1024 * 1024;
constexpr int kHangSeconds = 45;

#ifdef _WIN32
const char* kNewline = "\r\n";
#else
const char* kNewline = "\n";
#endif

// With the lock held.
void writeRaw(const QString& line) {
  if (!file || full) return;
  QByteArray text = line.toUtf8() + kNewline;
  if (written + text.size() > kMaxBytes) {
    text = QByteArray("(the log is full; later lines are left out)") + kNewline;
    full = true;
  }
  std::fwrite(text.constData(), 1, static_cast<size_t>(text.size()), file);
  std::fflush(file);
  written += text.size();
}

// With the lock held.
void writeLine(const QString& line) {
  const double seconds = clock.isValid() ? clock.elapsed() / 1000.0 : 0.0;
  const QString stamped = QStringLiteral("%1 s  ").arg(seconds, 8, 'f', 3) + line;
  memory << stamped;
  if (memory.size() > kMemoryLines) memory.removeFirst();
  writeRaw(stamped);
}

// Next to DaedalCAD.exe, where people look first. A copy that cannot write there (in a protected
// folder) uses the user's own folder instead, and the temp folder as a last resort.
QStringList folderChoices();

QString userFolder() {
#ifdef _WIN32
  const QString base = qEnvironmentVariable("LOCALAPPDATA");
  if (!base.isEmpty()) return QDir::cleanPath(base + QStringLiteral("/DaedalCAD/logs"));
#else
  QString state = qEnvironmentVariable("XDG_STATE_HOME");
  if (state.isEmpty() && !qEnvironmentVariable("HOME").isEmpty()) state = qEnvironmentVariable("HOME") + QStringLiteral("/.local/state");
  if (!state.isEmpty()) return QDir::cleanPath(state + QStringLiteral("/DaedalCAD/logs"));
#endif
  return QDir::cleanPath(QDir::tempPath() + QStringLiteral("/DaedalCAD-logs"));
}

std::FILE* openForWriting(const QString& path) {
#ifdef _WIN32
  return _wfopen(reinterpret_cast<const wchar_t*>(path.utf16()), L"wb");
#else
  return std::fopen(QFile::encodeName(path).constData(), "wb");
#endif
}

// DaedalCAD.log, keeping the one before as DaedalCAD-previous.log. When another DaedalCAD has it
// open, this run writes its own file instead.
bool openLog() {
  for (const QString& candidate : folderChoices()) {
    if (!QDir().mkpath(candidate)) continue;
    const QString current = candidate + QStringLiteral("/DaedalCAD.log");
    const QString previous = candidate + QStringLiteral("/DaedalCAD-previous.log");
    QString path = current;
    if (QFileInfo::exists(current)) {
      QFile::remove(previous);
      if (!QFile::rename(current, previous))
        path = candidate + QStringLiteral("/DaedalCAD-%1.log").arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-hhmmss")));
    }
    if (std::FILE* opened = openForWriting(path)) {
      file = opened;
      logFolder = candidate;
      logPath = path;
      return true;
    }
  }
  return false;
}

QStringList folderChoices() {
  QStringList choices;
  if (!programFolder.isEmpty()) choices << QDir::cleanPath(programFolder + QStringLiteral("/logs"));
  choices << userFolder() << QDir::cleanPath(QDir::tempPath() + QStringLiteral("/DaedalCAD-logs"));
  choices.removeDuplicates();
  return choices;
}

// A crash without --debug: the log is opened now, with everything kept in memory so far.
void openForCrash() {
  if (file || !openLog()) return;
  for (const QString& line : memory) writeRaw(line);
}

#ifdef _WIN32
QString fromWide(const wchar_t* text) { return QString::fromWCharArray(text); }

QString moduleAt(const void* address, quintptr* offset) {
  HMODULE module = nullptr;
  if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                          static_cast<LPCWSTR>(address), &module))
    return QStringLiteral("?");
  wchar_t name[MAX_PATH] = {};
  GetModuleFileNameW(module, name, MAX_PATH);
  *offset = reinterpret_cast<quintptr>(address) - reinterpret_cast<quintptr>(module);
  return QFileInfo(fromWide(name)).fileName();
}

// A minidump of the whole process: with the matching DaedalCAD.pdb it shows where every thread was.
QString writeDump(const QString& kind, EXCEPTION_POINTERS* exception) {
  if (logFolder.isEmpty()) return {};
  // Keep the five newest dumps.
  QDir dir(logFolder);
  const QFileInfoList old = dir.entryInfoList(QStringList{QStringLiteral("*.dmp")}, QDir::Files, QDir::Time);
  for (int i = 4; i < old.size(); ++i) QFile::remove(old[i].absoluteFilePath());
  const QString path = logFolder + QStringLiteral("/%1-%2.dmp").arg(kind, QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-hhmmss")));
  HANDLE out = CreateFileW(reinterpret_cast<const wchar_t*>(QDir::toNativeSeparators(path).utf16()), GENERIC_WRITE, 0, nullptr,
                           CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (out == INVALID_HANDLE_VALUE) return {};
  MINIDUMP_EXCEPTION_INFORMATION info{};
  info.ThreadId = GetCurrentThreadId();
  info.ExceptionPointers = exception;
  info.ClientPointers = FALSE;
  const auto type = static_cast<MINIDUMP_TYPE>(MiniDumpWithThreadInfo | MiniDumpWithIndirectlyReferencedMemory | MiniDumpWithUnloadedModules);
  const BOOL ok = MiniDumpWriteDump(GetCurrentProcess(), GetCurrentProcessId(), out, type, exception ? &info : nullptr, nullptr, nullptr);
  CloseHandle(out);
  if (!ok) {
    QFile::remove(path);
    return {};
  }
  return path;
}

void tellUser(const QString& what, const QString& dump) {
  QString text = QStringLiteral("DaedalCAD stopped: %1\n\nA report was saved in:\n%2\n\nPlease send DaedalCAD.log%3 to the developer.")
                     .arg(what, QDir::toNativeSeparators(logFolder),
                          dump.isEmpty() ? QString() : QStringLiteral(" and %1").arg(QFileInfo(dump).fileName()));
  MessageBoxW(nullptr, reinterpret_cast<const wchar_t*>(text.utf16()), L"DaedalCAD", MB_OK | MB_ICONERROR | MB_TOPMOST | MB_SETFOREGROUND);
}

LONG WINAPI onCrash(EXCEPTION_POINTERS* info) {
  if (reported.exchange(true)) return EXCEPTION_CONTINUE_SEARCH;
  const DWORD code = info && info->ExceptionRecord ? info->ExceptionRecord->ExceptionCode : 0;
  const void* address = info && info->ExceptionRecord ? info->ExceptionRecord->ExceptionAddress : nullptr;
  quintptr offset = 0;
  const QString module = address ? moduleAt(address, &offset) : QStringLiteral("?");
  QString step;
  {
    std::lock_guard<std::mutex> guard(lock());
    openForCrash();
    step = lastStep;
    writeLine(QStringLiteral("CRASH: exception 0x%1 in %2+0x%3 (last step: %4)")
                  .arg(static_cast<qulonglong>(code), 8, 16, QLatin1Char('0'))
                  .arg(module)
                  .arg(static_cast<qulonglong>(offset), 0, 16)
                  .arg(step));
  }
  const QString dump = writeDump(QStringLiteral("crash"), info);
  {
    std::lock_guard<std::mutex> guard(lock());
    writeLine(dump.isEmpty() ? QStringLiteral("(no crash dump could be written)") : QStringLiteral("Crash dump: %1").arg(dump));
  }
  tellUser(QStringLiteral("it crashed in %1 (%2).").arg(module, step), dump);
  return EXCEPTION_EXECUTE_HANDLER;
}

void elevationAndCompatibility() {
  HANDLE token = nullptr;
  if (OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) {
    TOKEN_ELEVATION elevation{};
    DWORD size = 0;
    if (GetTokenInformation(token, TokenElevation, &elevation, sizeof(elevation), &size))
      writeLine(QStringLiteral("Running as administrator: %1").arg(elevation.TokenIsElevated ? "yes" : "no"));
    CloseHandle(token);
  }
  // "Run as administrator" and compatibility modes, set on this exe in Explorer or by Windows.
  const QString layer = qEnvironmentVariable("__COMPAT_LAYER");
  if (!layer.isEmpty()) writeLine(QStringLiteral("Compatibility layer: %1").arg(layer));
  wchar_t exe[MAX_PATH] = {};
  GetModuleFileNameW(nullptr, exe, MAX_PATH);
  const wchar_t* layers = L"Software\\Microsoft\\Windows NT\\CurrentVersion\\AppCompatFlags\\Layers";
  for (const auto& [root, name] : {std::pair{HKEY_CURRENT_USER, "this user"}, std::pair{HKEY_LOCAL_MACHINE, "all users"}}) {
    wchar_t value[512] = {};
    DWORD size = sizeof(value);
    if (RegGetValueW(root, layers, exe, RRF_RT_REG_SZ, nullptr, value, &size) == ERROR_SUCCESS)
      writeLine(QStringLiteral("Compatibility settings for %1: %2").arg(QLatin1String(name), fromWide(value)));
  }
}

void graphicsAdapters() {
  QStringList seen;
  DISPLAY_DEVICEW device{};
  device.cb = sizeof(device);
  for (DWORD i = 0; EnumDisplayDevicesW(nullptr, i, &device, 0); ++i) {
    const QString name = fromWide(device.DeviceString);
    if (!name.isEmpty() && !seen.contains(name)) {
      seen << name;
      writeLine(QStringLiteral("Graphics adapter: %1%2").arg(name, (device.StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE) ? " (main screen)" : ""));
    }
    device = DISPLAY_DEVICEW{};
    device.cb = sizeof(device);
  }
}
#endif

void onTerminate() {
  QString what = QStringLiteral("an error nobody caught");
  if (std::exception_ptr error = std::current_exception()) {
    try {
      std::rethrow_exception(error);
    } catch (const std::exception& e) {
      what = QStringLiteral("an error nobody caught: %1").arg(QString::fromLocal8Bit(e.what()));
    } catch (...) {
    }
  }
  if (!reported.exchange(true)) {
    QString step;
    {
      std::lock_guard<std::mutex> guard(lock());
      openForCrash();
      step = lastStep;
      writeLine(QStringLiteral("CRASH: %1 (last step: %2)").arg(what, step));
    }
#ifdef _WIN32
    const QString dump = writeDump(QStringLiteral("crash"), nullptr);
    tellUser(QStringLiteral("%1 (%2).").arg(what, step), dump);
#endif
  }
  std::_Exit(3);
}

void onAbort(int) {
  if (!reported.exchange(true)) {
    QString step;
    {
      std::lock_guard<std::mutex> guard(lock());
      openForCrash();
      step = lastStep;
      writeLine(QStringLiteral("CRASH: stopped by abort() (last step: %1)").arg(step));
    }
#ifdef _WIN32
    const QString dump = writeDump(QStringLiteral("crash"), nullptr);
    tellUser(QStringLiteral("it was stopped (%1).").arg(step), dump);
#endif
  }
  std::_Exit(3);
}

void onQtMessage(QtMsgType type, const QMessageLogContext& context, const QString& message) {
  if (type != QtDebugMsg || enabledMode) {
    const char* level = "debug";
    switch (type) {
      case QtDebugMsg: level = "debug"; break;
      case QtInfoMsg: level = "info"; break;
      case QtWarningMsg: level = "warning"; break;
      case QtCriticalMsg: level = "critical"; break;
      case QtFatalMsg: level = "fatal"; break;
    }
    const QString category = context.category && qstrcmp(context.category, "default") != 0
                                 ? QStringLiteral(" [%1]").arg(QLatin1String(context.category))
                                 : QString();
    std::lock_guard<std::mutex> guard(lock());
    writeLine(QStringLiteral("Qt %1%2: %3").arg(QLatin1String(level), category, message));
  }
  if (previousHandler) previousHandler(type, context, message);
}

// A start-up that never gets to a drawn window: say where it is stuck and, on Windows, save a dump
// with every thread's stack.
void watchForHang() {
  std::thread([] {
    std::unique_lock<std::mutex> guard(lock());
    if (watchSignal().wait_for(guard, std::chrono::seconds(kHangSeconds), [] { return finished.load(); })) return;
    writeLine(QStringLiteral("STILL STARTING after %1 s; last step: %2").arg(kHangSeconds).arg(lastStep));
    guard.unlock();
#ifdef _WIN32
    const QString dump = writeDump(QStringLiteral("hang"), nullptr);
    guard.lock();
    writeLine(dump.isEmpty() ? QStringLiteral("(no hang dump could be written)") : QStringLiteral("Hang dump: %1").arg(dump));
#endif
  }).detach();
}

}  // namespace

void begin(int argc, char** argv) {
  clock.start();
#ifdef _WIN32
  {
    wchar_t exe[MAX_PATH] = {};
    if (GetModuleFileNameW(nullptr, exe, MAX_PATH)) programFolder = QFileInfo(QString::fromWCharArray(exe)).absolutePath();
  }
#else
  if (argc > 0) programFolder = QFileInfo(QFile::decodeName(argv[0])).absolutePath();
#endif
  for (int i = 1; i < argc; ++i)
    if (qstrcmp(argv[i], "--debug") == 0 || qstrcmp(argv[i], "--debug-log") == 0) enabledMode = true;
  if (enabledMode) {
    // Qt reads these when QApplication starts: which plugins it loads and how it sets up OpenGL.
    qputenv("QT_DEBUG_PLUGINS", "1");
    QByteArray rules = qgetenv("QT_LOGGING_RULES");
    if (!rules.isEmpty()) rules += ';';
    rules += "qt.qpa.gl=true;qt.qpa.screen=true;qt.opengl.*=true";
    qputenv("QT_LOGGING_RULES", rules);
  }

  std::lock_guard<std::mutex> guard(lock());
  if (enabledMode) openLog();
  writeLine(QStringLiteral("DaedalCAD %1, started %2").arg(QStringLiteral(DAEDALCAD_VERSION),
                                                            QDateTime::currentDateTime().toString(Qt::ISODate)));
  writeLine(enabledMode ? QStringLiteral("Debug log (started with --debug)") : QStringLiteral("Crash report (start with --debug for the full log)"));
#ifdef _WIN32
  wchar_t exe[MAX_PATH] = {};
  GetModuleFileNameW(nullptr, exe, MAX_PATH);
  writeLine(QStringLiteral("Program: %1").arg(fromWide(exe)));
#else
  writeLine(QStringLiteral("Program: %1").arg(argc > 0 ? QString::fromLocal8Bit(argv[0]) : QString()));
#endif
  QStringList arguments;
  for (int i = 1; i < argc; ++i) arguments << QString::fromLocal8Bit(argv[i]);
  if (!arguments.isEmpty()) writeLine(QStringLiteral("Arguments: %1").arg(arguments.join(QLatin1Char(' '))));
  writeLine(QStringLiteral("Working folder: %1").arg(QDir::toNativeSeparators(QDir::currentPath())));
  writeLine(QStringLiteral("System: %1 (kernel %2, %3)")
                .arg(QSysInfo::prettyProductName(), QSysInfo::kernelVersion(), QSysInfo::currentCpuArchitecture()));
  writeLine(QStringLiteral("Qt: %1 (built with %2)").arg(QLatin1String(qVersion()), QLatin1String(QT_VERSION_STR)));
  for (const char* name : {"QT_QPA_PLATFORM", "QT_OPENGL", "QT_SCALE_FACTOR", "QT_SCREEN_SCALE_FACTORS", "QT_ENABLE_HIGHDPI_SCALING",
                           "QT_PLUGIN_PATH", "QT_QPA_PLATFORM_PLUGIN_PATH", "QT_STYLE_OVERRIDE"}) {
    const QString value = qEnvironmentVariable(name);
    if (!value.isEmpty()) writeLine(QStringLiteral("%1=%2").arg(QLatin1String(name), value));
  }
#ifdef _WIN32
  elevationAndCompatibility();
  graphicsAdapters();
  SetUnhandledExceptionFilter(onCrash);
#endif
  std::set_terminate(onTerminate);
  std::signal(SIGABRT, onAbort);
  if (enabledMode) watchForHang();
}

void note(const QString& line) {
  std::lock_guard<std::mutex> guard(lock());
  lastStep = line;
  writeLine(line);
}

void captureQtMessages() { previousHandler = qInstallMessageHandler(onQtMessage); }

void startupFinished() {
  if (finished.exchange(true)) return;
  {
    std::lock_guard<std::mutex> guard(lock());
    lastStep = QStringLiteral("running");
    writeLine(QStringLiteral("Start-up finished"));
  }
  watchSignal().notify_all();
}

void end(int exitCode) {
  std::lock_guard<std::mutex> guard(lock());
  writeLine(QStringLiteral("Closed (exit code %1)").arg(exitCode));
}

QString folder() {
  if (!logFolder.isEmpty()) return logFolder;
  // Nothing written this run: where a log or crash report would be, or was before.
  const QStringList choices = folderChoices();
  for (const QString& choice : choices)
    if (QFileInfo::exists(choice)) return choice;
  return choices.first();
}
QString filePath() { return logPath; }
bool enabled() { return enabledMode; }

}  // namespace startuplog
