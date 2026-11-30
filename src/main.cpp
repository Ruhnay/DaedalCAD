#include "appdirs.h"
#include "mainwindow.h"
#include "startuplog.h"

#include <QApplication>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QScreen>
#include <QIcon>
#include <QSurfaceFormat>


#ifdef _WIN32
// Laptops with two graphics chips: ask for the dedicated NVIDIA or AMD one. It has a full OpenGL
// driver and is much faster; the built-in chip's driver sometimes offers no usable OpenGL at all.
// Windows' Settings > System > Display > Graphics can still choose otherwise for DaedalCAD.
extern "C" {
__declspec(dllexport) unsigned long NvOptimusEnablement = 0x00000001;
__declspec(dllexport) int AmdPowerXpressRequestHighPerformance = 1;
}
#endif

int main(int argc, char** argv) {
  // Before anything else, so a start-up that stops halfway still leaves a trace (see startuplog.h).
  startuplog::begin(argc, argv);
  startuplog::captureQtMessages();
  QSurfaceFormat format;
  format.setDepthBufferSize(24);
  format.setStencilBufferSize(8);
  format.setVersion(3, 3);
  format.setProfile(QSurfaceFormat::CoreProfile);
  QSurfaceFormat::setDefaultFormat(format);

  startuplog::note(QStringLiteral("Starting Qt"));
  QApplication app(argc, argv);
  QApplication::setApplicationName("DaedalCAD");
  QApplication::setOrganizationName("DaedalCAD");
  startuplog::note(QStringLiteral("Qt started, platform %1").arg(QGuiApplication::platformName()));
  for (const QScreen* screen : QGuiApplication::screens())
    startuplog::note(QStringLiteral("Screen %1: %2 x %3 at %4,%5, scale %6")
                         .arg(screen->name())
                         .arg(screen->geometry().width())
                         .arg(screen->geometry().height())
                         .arg(screen->geometry().x())
                         .arg(screen->geometry().y())
                         .arg(screen->devicePixelRatio()));
  // DaedalCAD was called ShapeSynth: carry its settings and data folder over, once.
  startuplog::note(QStringLiteral("Settings and data folder (installed copy: %1, data in %2)")
                       .arg(isInstalledCopy() ? QStringLiteral("yes") : QStringLiteral("no"), QDir::toNativeSeparators(userDataRoot())));
  migrateFromShapeSynth();

  const QString appDir = QCoreApplication::applicationDirPath();
  const QString svgIcon = appDir + QStringLiteral("/appdata/icons/application.svg");
  const QString pngIcon = appDir + QStringLiteral("/appdata/icons/application.png");
  QIcon windowIcon;
  if (QFileInfo::exists(svgIcon)) windowIcon = QIcon(svgIcon);
  if (windowIcon.isNull() && QFileInfo::exists(pngIcon)) windowIcon = QIcon(pngIcon);
  if (!windowIcon.isNull()) QApplication::setWindowIcon(windowIcon);
  // The splash is drawn inside the main window and fades out there (see SplashOverlay).
  startuplog::note(QStringLiteral("Building the main window"));
  MainWindow window;
  startuplog::note(QStringLiteral("Showing the main window"));
  window.showMaximized();
  startuplog::note(QStringLiteral("Main window shown"));
  const int exitCode = app.exec();
  startuplog::end(exitCode);
  return exitCode;
}
