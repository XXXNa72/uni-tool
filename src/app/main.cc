#include "ui/ui.h"
#include "app/startup/startup.h"
#include <QScopeGuard>
int main(int argc, char** argv) {
  if (FAILED(OleInitialize(nullptr))) return 1;
  int result = 1;
  try {
    QApplication app(argc, argv);
    const auto drain = qScopeGuard(chu::ui::drainTasks);
    app.setApplicationName(chu::productName);
    app.setStyle("Fusion");
    QFont font("Microsoft YaHei UI");
    font.setPixelSize(13);
    app.setFont(font);
    chu::Window window(chu::executableDir() / L".local");
    window.refresh();
    if (app.arguments().contains("--smoke-test")) {
      window.loading.wait();
      window.finish();
      result = window.data && !window.grab().isNull() ? 0 : 2;
    } else {
      window.enableTray();
      chu::StartupSplash splash(window);
      splash.start();
      result = app.exec();
    }
  } catch (const std::exception& e) {
    MessageBoxW(nullptr, chu::wide(e.what()).c_str(),
                chu::wide(chu::productName).c_str(), MB_ICONERROR);
  }
  OleUninitialize();
  return result;
}
