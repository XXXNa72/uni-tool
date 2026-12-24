#include "ui/widgets.h"
#include <QCheckBox>
#include <QGridLayout>
#include <QPixmapCache>
#include <QScopedValueRollback>
#include <QSignalBlocker>

namespace chu {
using namespace ui;
namespace {
constexpr int photoLimit = 9;

// The preview and selection must refer to the same file revision, even if
// another app reuses its name while the gallery is open.
QString photoKey(const Path& directory, const Path& path) {
  if (!directory.is_absolute() || !isScreenshot(directory, path)) return {};
  for (auto p = directory; p != p.root_path(); p = p.parent_path())
    if (link(p)) return {};
  HANDLE h = CreateFileW(path.c_str(), FILE_READ_ATTRIBUTES,
                         FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                         nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT,
                         nullptr);
  if (h == INVALID_HANDLE_VALUE) return {};
  BY_HANDLE_FILE_INFORMATION info{};
  const bool ok = GetFileInformationByHandle(h, &info);
  CloseHandle(h);
  if (!ok || (info.dwFileAttributes &
              (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY)))
    return {};
  QString key = q(path.wstring());
  for (auto part : {info.dwVolumeSerialNumber, info.nFileIndexHigh,
                    info.nFileIndexLow, info.nFileSizeHigh, info.nFileSizeLow,
                    info.ftLastWriteTime.dwHighDateTime,
                    info.ftLastWriteTime.dwLowDateTime})
    key += "|" + QString::number(part, 16);
  return key;
}

class PhotoLabel final : public QLabel {
 public:
  explicit PhotoLabel(const Path& path) : name(q(path.stem().wstring())) {
    setObjectName("muted");
    setTextFormat(Qt::PlainText);
    setAlignment(Qt::AlignCenter);
    setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    setToolTip(q(path.filename().wstring()));
  }
  void resizeEvent(QResizeEvent* e) override {
    QLabel::resizeEvent(e);
    setText(fontMetrics().elidedText(name, Qt::ElideMiddle, width()));
  }

 private:
  QString name;
};
}  // namespace

void Window::resultSaved(Path path) {
  if (!data) return;
  if (path.empty()) {
    captureError = "未能保存本次截图。请检查截图目录是否可写、磁盘空间是否充足。";
  } else {
    if (path.parent_path() != data->game.screens) return;
    auto& photos = data->catalog.photos;
    auto pos = std::lower_bound(photos.begin(), photos.end(), path,
                                std::greater<Path>());
    // A refresh may have already scanned this PNG before its queued callback.
    // Preserve any selection the user has since made in the new catalog.
    if (pos != photos.end() && *pos == path) return;
    photos.insert(pos, path);
    selectedPhotos.erase(path);
    if (!deletingPhotos && selectedPhotos.empty()) photoPage = 0;
    captureError.clear();
  }
  // Keep pending edits on other pages intact. No game rescan or popup.
  if (page == Gallery && !deletingPhotos) navigate(Gallery);
  updateStatus(path.empty() ? "结算截图保存失败" : "已保存结算截图");
}

void Window::openScreenshots() {
  capture::ensureScreenshotDirectory(data->game.screens);
  open(data->game.screens);
}
void Window::setResultCapture(bool enabled) {
  try {
    if (enabled) capture::ensureScreenshotDirectory(data->game.screens);
    saveText(local / L"result-capture.txt",
             enabled ? utf8(data->game.root.wstring()) : "");
  } catch (const std::exception&) {
    if (page == Gallery) navigate(Gallery);
    fail(L"无法保存自动截图设置，请检查工具和截图目录是否可写。");
  }
  if (enabled)
    resultCapture.start(data->game);
  else
    resultCapture.stop();
  captureError.clear();
  if (page == Gallery) navigate(Gallery);
  updateStatus(enabled ? "已开启结算自动截图" : "已关闭结算自动截图");
}

void Window::deletePhotos(PhotoSelection selected) {
  if (!data || selected.empty() || deletingPhotos) return;
  // ResultCapture may deliver a new file in either nested dialog. Keep the
  // current controls alive and use a frozen selection, never grid positions.
  QScopedValueRollback<bool> busy(deletingPhotos, true);
  const auto directory = data->game.screens;
  const auto previousCount = data->catalog.photos.size();
  auto prompt = selected.size() == 1
                    ? QString("将「%1」移到回收站？")
                          .arg(q(selected.begin()->first.filename().wstring()))
                    : QString("将选中的 %1 张截图移到回收站？")
                          .arg(number(selected.size()));
  if (!confirm("删除截图", prompt + "\n\n需要找回时，可从 Windows 回收站还原。")) {
    if (previousCount != data->catalog.photos.size()) navigate(Gallery);
    return;
  }

  size_t moved = 0;
  QString problem;
  try {
    recycle("删除截图", "正在检查所选截图并移到回收站。", selected.size(),
            [&](const MoveToTrash& move) {
              auto check = [&](const auto& item) {
                if (item.second.isEmpty() ||
                    photoKey(directory, item.first) != item.second)
                  fail(L"有截图已变更或无法访问，请重新选择后再试。");
              };
              for (const auto& item : selected) check(item);
              for (const auto& item : selected) {
                check(item);
                if (!move(item.first))
                  fail(L"无法移到回收站，请检查文件是否被占用或回收站是否可用。");
                ++moved;
              }
            });
  } catch (const std::exception& e) {
    problem = QString::fromUtf8(e.what());
  }

  for (const auto& item : selected) {
    selectedPhotos.erase(item.first);
    QPixmapCache::remove(item.second);
  }
  data->catalog.scanPhotos(data->game);
  navigate(Gallery);
  updateStatus(QString("已将 %1 张截图移到回收站").arg(number(moved)));
  if (!problem.isEmpty()) {
    const auto result = QString("已移到回收站 %1 张，未删除 %2 张。")
                            .arg(number(moved), number(selected.size() - moved));
    QMessageBox::warning(this, "删除未完成", result + "\n" + problem);
  }
}

void Window::gallery() {
  const auto& all = data->catalog.photos;
  section("游戏截图", "按文件名倒序显示。点击缩略图可查看原图。",
          "打开截图目录", [this] { openScreenshots(); });
  auto card = box();
  auto options = column(card);
  auto toggle = new Toggle("结算自动截图", resultCapture.enabled(),
                           [this](bool on) { setResultCapture(on); });
  toggle->setObjectName("autoResultCapture");
  option(options, "结算自动截图",
         "保持工具运行，游戏在前台时，每首乐曲结算后自动保存一张 PNG。",
         toggle, true);
  content->addWidget(card);
  if (!captureError.isEmpty())
    content->addWidget(label(captureError, "alert"));
  if (all.empty()) {
    photoPage = 0;
    selectedPhotos.clear();
    content->addWidget(label("没有找到 PNG 或 JPG 截图。", "hint"));
    return;
  }
  auto pages = row();
  auto selectPage = new QCheckBox("全选本页");
  selectPage->setObjectName("selectPhotoPage");
  pages->addWidget(selectPage);
  auto summary = label({}, "hint");
  pages->addWidget(summary);
  auto clear = button("取消选择", {}, 0, "flat");
  pages->addWidget(clear);
  pages->addStretch();
  auto remove = button("删除所选", [this] { deletePhotos(selectedPhotos); },
                       0xe74d);
  pages->addWidget(remove);
  const int last = (int(all.size()) - 1) / photoLimit;
  photoPage = std::clamp(photoPage, 0, last);
  auto prev = button("上一页", [this] {
    --photoPage;
    navigate(Gallery);
  });
  prev->setEnabled(photoPage > 0);
  pages->addWidget(prev);
  pages->addWidget(
      label(QString("%1 / %2").arg(photoPage + 1).arg(last + 1), "bold"));
  auto after = button("下一页", [this] {
    ++photoPage;
    navigate(Gallery);
  });
  after->setEnabled(photoPage < last);
  pages->addWidget(after);
  content->addLayout(pages);
  auto grid = new QGridLayout;
  grid->setSpacing(12);
  content->addLayout(grid);
  QList<QCheckBox*> checks;
  for (int i = 0;
       i < photoLimit && photoPage * photoLimit + i < int(all.size()); ++i) {
    const auto p = all[photoPage * photoLimit + i];
    const auto key = photoKey(data->game.screens, p);
    const auto selected = selectedPhotos.find(p);
    if (selected != selectedPhotos.end() && selected->second != key) {
      QPixmapCache::remove(selected->second);
      selectedPhotos.erase(selected);
    }
    const auto filename = q(p.filename().wstring());
    auto pic = image(p, false, key);
    auto pane = box();
    auto v = column(pane, 7, 5);
    auto b = button(
        pic.isNull() ? "预览不可用" : "", [this, p] { open(p); }, 0, "flat");
    b->setFixedHeight(137);
    b->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    b->setIcon(QIcon(pic));
    b->setIconSize({207, 132});
    b->setAccessibleName("查看截图 " + filename);
    v->addWidget(b);

    auto actions = row(nullptr, 0, 5);
    auto check = new QCheckBox;
    check->setObjectName("screenshotSelection");
    check->setAccessibleName("选择截图 " + filename);
    check->setEnabled(!key.isEmpty());
    check->setChecked(selectedPhotos.count(p) != 0);
    pane->setProperty("photoSelected", check->isChecked());
    checks.append(check);
    connect(check, &QCheckBox::toggled, pane, [this, p, key, pane](bool on) {
      if (on && !key.isEmpty())
        selectedPhotos[p] = key;
      else
        selectedPhotos.erase(p);
      pane->setProperty("photoSelected", on);
      pane->style()->unpolish(pane);
      pane->style()->polish(pane);
      pane->update();
    });
    actions->addWidget(check);
    actions->addWidget(new PhotoLabel(p), 1);
    auto trash = button(
        {}, [this, p, key] { deletePhotos({{p, key}}); }, 0xe74d, "flat");
    trash->setAccessibleName("删除截图 " + filename);
    trash->setToolTip(key.isEmpty() ? "文件不可用或位于链接目录中。"
                                    : "删除这张截图");
    trash->setFixedSize(30, 28);
    trash->setEnabled(!key.isEmpty());
    actions->addWidget(trash);
    v->addLayout(actions);
    grid->addWidget(pane, i / 3, i % 3);
  }
  for (int i = 0; i < 3; ++i) grid->setColumnStretch(i, 1);

  auto sync = [=] {
    int checked = 0, available = 0;
    for (auto c : checks) {
      if (c->isEnabled()) ++available;
      if (c->isChecked()) ++checked;
    }
    const QSignalBlocker block(selectPage);
    selectPage->setEnabled(available > 0);
    selectPage->setCheckState(!checked               ? Qt::Unchecked
                              : checked == available ? Qt::Checked
                                                     : Qt::PartiallyChecked);
    const auto count = selectedPhotos.size();
    const auto total = data->catalog.photos.size();
    summary->setText(count ? QString("已选 %1 张").arg(number(count))
                           : QString("共 %1 张").arg(number(total)));
    clear->setVisible(count != 0);
    remove->setEnabled(count != 0);
  };
  for (auto check : checks)
    connect(check, &QCheckBox::toggled, selectPage, sync);
  connect(selectPage, &QCheckBox::clicked, selectPage, [checks](bool on) {
    for (auto check : checks)
      if (check->isEnabled()) check->setChecked(on);
  });
  connect(clear, &QPushButton::clicked, clear, [this, checks, sync] {
    selectedPhotos.clear();
    for (auto check : checks) check->setChecked(false);
    sync();
  });
  sync();
}
}  // namespace chu
