#include "support.h"
#include "ui/async_task.h"
#include <QScopeGuard>
#include <QApplication>
#include <QDir>
#include <QFont>
#include <QTemporaryDir>
#include <iostream>

void chu::tests::settle() {
  QApplication::processEvents();
  QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
  QApplication::processEvents();
}

int main(int argc, char** argv) {
  using namespace chu;
  using namespace chu::tests;
  if (FAILED(OleInitialize(nullptr))) return 1;
  int status = 0;
  try {
    QApplication a(argc, argv);
    const auto drain = qScopeGuard(chu::ui::drainTasks);
    a.setStyle("Fusion");
    QFont font("Microsoft YaHei UI");
    font.setPixelSize(13);
    a.setFont(font);
    iniTests();
    musicKeyTests();
    constantTests();
    resultTests();
    rinTests();
    galleryTests();
    screenshotDeleteTests();
    backupCleanupTests();
    startupTests();
    taskPageTests();
    trayTests();
    songLevelTests();
    driverPickerTests();
    chartTests();
    // The miniature resource packs do not require a local game installation.
    if (!running()) {
      QTemporaryDir scratch(QDir::currentPath() + "/build/resources-XXXXXX");
      check(scratch.isValid(), "isolated resource fixtures");
      testResources(scratch.path().toStdWString());
    } else {
      std::cout << "Skipped resource writes while game is running\n";
    }
    Path root = argc > 1 ? Path(QString::fromLocal8Bit(argv[1]).toStdWString())
                         : defaultRoot;
    if (fs::is_directory(root))
      integration(root);
    else
      std::cout << "Skipped integration: no MATE folder\n";
    std::cout << "PASS " << passed << " checks\n";
  } catch (const std::exception& e) {
    std::cerr << "FAIL " << e.what() << "\n";
    status = 1;
  }
  OleUninitialize();
  return status;
}
