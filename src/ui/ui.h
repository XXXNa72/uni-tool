#ifndef UNI_TOOL_SRC_UI_UI_H_
#define UNI_TOOL_SRC_UI_UI_H_

#include "app/identity.h"
#include <QApplication>
#include <QCloseEvent>
#include <QScrollArea>
#include <QVBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QComboBox>
#include <QTableWidget>
#include "core/core.h"
#include "features/audio/music_cue.h"
#include "features/capture/results.h"
#include "features/mods/mod_host.h"
#include "features/scores/rin.h"
#include "ui/async_task.h"

class QSystemTrayIcon;

namespace chu {
struct Data {
  Game game;
  Mod app, daemon;
  Catalog catalog;
  mods::HostSnapshot runtime;
  bool captureEnabled = false;
  ServerSettings server = game.ini.server();
  std::optional<ControllerDriver> driver;
  bool syncAime = true;
  bool serverChanged() const { return server != game.ini.server(); }
  Ini pendingIni() const {
    auto pending = game.ini.withServer(server, syncAime);
    if (driver) pending.set("chuniio", "path", utf8(driver->name));
    return pending;
  }

  explicit Data(const Path& root, std::stop_token stop = {})
      : game(root), app(loadMod(game, true, stop)),
        daemon(loadMod(game, false, stop)) {
    catalog.scan(game, stop);
  }

 private:
  static Mod loadMod(const Game& game, bool mainFile, std::stop_token stop) {
    if (stop.stop_requested()) fail(L"已取消读取曲库。");
    return Mod(game, mainFile);
  }
};
enum Page {
  Home,
  ModPage,
  Settings,
  Music,
  Packages,
  Resources,
  Gallery,
  Scores,
  History,
  PageCount
};
QImage readJacket(const Path& path);
QPixmap image(const Path& path, bool dds, QString cacheKey = {});
QString configDiff(const Game& g, const Ini& pending);
class Window : public QWidget {
 public:
  using MoveToTrash = std::function<bool(const Path&)>;
  explicit Window(Path base, MoveToTrash trash = {},
                  rin::Transport transport = rin::send);
  void enableTray();
  void refresh();
  void finish();
  void navigate(Page p);
  bool dirty() const;
  Path local, launcher, root;
  std::unique_ptr<Data> data;
  ui::AsyncTask<std::unique_ptr<Data>> loading;
  QString error;
  std::vector<int> filtered;

 protected:
  void showEvent(QShowEvent* event) override;
  void closeEvent(QCloseEvent* event) override;

 private:
  QSystemTrayIcon* tray{};
  bool closeToTray = true;
  void restoreWindow();
  bool confirmExit();
  bool confirm(QString, QString);
  void applyTheme();
  void chooseRoot();
  void chooseLauncher();
  void chooseDriver();
  void start();
  void saveAll();
  void discard();
  void restore(Backup backup);
  MoveToTrash moveToTrash;
  void recycle(QString title, QString message, size_t count,
               const std::function<void(const MoveToTrash&)>& work);
  void updateStatus(QString text = {});
  void home();
  void mods();
  void settings();
  void music();
  void editAudio(const Song& song);
  void packages();
  void resources();
  void gallery();
  void scores();
  void runRin(QString message, std::function<rin::Session(const rin::Client&)> work);
  void queryRin(size_t index);
  rin::Transport rinTransport;
  rin::Session rinSession;
  ui::AsyncTask<rin::Session> rinTask;
  QString rinMessage;
  using PhotoSelection = std::map<Path, QString>;
  PhotoSelection selectedPhotos;
  bool deletingPhotos = false;
  void deletePhotos(PhotoSelection selected);
  void openScreenshots();
  void setResultCapture(bool enabled);
  void resultSaved(Path path);
  void history();
  void section(QString title, QString hint, QString action = {},
               std::function<void()> fn = {});
  void fillMusic();
  void open(const Path&);
  HWND handle() { return reinterpret_cast<HWND>(winId()); }
  Page page = Home;
  bool gameNotFound = false;
  QComboBox* themeMode{};
  mods::Host runtimeHost;
  capture::ResultCapture resultCapture;
  QString captureError;
  void runtimePanel(QVBoxLayout* parent);
  void editRuntime();
  void setConstants(bool enabled);
  QScrollArea* scroll{};
  QVBoxLayout* content{};
  std::array<QPushButton*, PageCount> nav{};
  QLabel *status{}, *pathLabel{}, *footer{}, *sectionName{};
  QPushButton *save{}, *reset{}, *reload{}, *browse{};
  QString notice;
  QString query, genre, pack, songLevel;
  int songPage = 0, photoPage = 0;
  QTableWidget* songs{};
  QLabel *songStats{}, *pageNumber{};
  QPushButton *previous{}, *next{};
};
}  // namespace chu

#endif  // UNI_TOOL_SRC_UI_UI_H_
