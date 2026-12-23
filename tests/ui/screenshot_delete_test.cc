#include "support.h"
#include "ui/widgets.h"
#include <QCheckBox>
#include <QDir>
#include <QTemporaryDir>

namespace chu::tests {
void screenshotDeleteTests() {
  QTemporaryDir scratch(QDir::currentPath() + "/build/screenshots-XXXXXX");
  check(scratch.isValid(), "isolated screenshot deletion");
  const Path base = Path(scratch.path().toStdWString()).lexically_normal();
  const Path root = base / L"game";
  const Path screens = root / L"bin" / L"screenshots", bin = base / L"trash";
  saveText(root / L"bin" / iniName, "[packinfo]\nversion=2.50.00\n");
  fs::create_directories(screens);
  fs::create_directory(bin);
  QImage image(32, 18, QImage::Format_RGB32);
  for (int i = 0; i < 10; ++i) {
    image.fill(qRgb(i * 20, 50, 100));
    const auto file = screens / (to_wstring(i) + L".png");
    check(image.save(QString::fromStdWString(file.wstring())), "test image");
  }
  bool unavailable = false;
  Window w(base / L"local", [&](const Path& file) {
    if (unavailable || !file.is_absolute() || file.parent_path() != screens ||
        file.extension() != L".png" || !fs::is_regular_file(file) || link(file))
      return false;
    fs::rename(file, bin / file.filename());
    return true;
  });
  w.setAttribute(Qt::WA_DontShowOnScreen);
  w.root = root;
  w.data = std::make_unique<Data>(root);
  w.navigate(Gallery);
  w.show();
  settle();
  auto action = [&](const QString& text) {
    for (auto b : w.findChildren<QPushButton*>()) {
      if (!b->isVisible()) continue;
      if (text == "删除截图" ? b->accessibleName().startsWith("删除截图 ")
                             : b->text() == text)
        return b;
    }
    throw std::runtime_error("missing gallery action: " + text.toStdString());
  };
  auto choices = [&] {
    auto boxes = w.findChildren<QCheckBox*>("screenshotSelection");
    check(!boxes.empty(), "screenshot choices visible");
    return boxes;
  };
  auto remove = [&](QPushButton* button, bool accept) {
    bool confirmation = false;
    QTimer respond;
    QObject::connect(&respond, &QTimer::timeout, &respond, [&] {
      auto box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
      if (!box) return;
      if (box->icon() == QMessageBox::Question) {
        auto cancel = box->defaultButton();
        confirmation = cancel && box->buttonRole(cancel) == QMessageBox::RejectRole;
        for (auto choice : box->buttons())
          if (accept && box->buttonRole(choice) == QMessageBox::AcceptRole) {
            choice->click();
            return;
          }
      }
      box->reject();
    });
    respond.start(20);
    button->click();
    respond.stop();
    settle();
    return confirmation;
  };
  auto& photos = w.data->catalog.photos;
  check(photos.size() == 10 && choices().size() == 9 &&
            !action("删除所选")->isEnabled(),
        "no screenshots selected initially");
  check(remove(action("删除截图"), false) && fs::is_empty(bin) &&
            photos.size() == 10,
        "single delete defaults to cancel");
  choices().front()->click();
  action("取消选择")->click();
  settle();
  check(!choices().front()->isChecked(), "clear selection");
  choices().front()->click();
  action("下一页")->click();
  settle();
  auto page = w.findChild<QCheckBox*>("selectPhotoPage");
  check(page && choices().size() == 1 && !page->isChecked(), "last page");
  page->click();
  check(remove(action("删除所选"), true) && photos.size() == 8 &&
            fs::exists(bin / L"9.png") && fs::exists(bin / L"0.png") &&
            choices().size() == 8,
        "cross-page deletion returns to the last remaining page");
  check(remove(action("删除截图"), true) && photos.size() == 7 &&
            fs::exists(bin / L"8.png"),
        "single delete updates the gallery");
  unavailable = true;
  remove(action("删除截图"), true);
  check(photos.size() == 7 && fs::exists(screens / L"7.png"),
        "a failed trash operation never falls back to permanent removal");
  unavailable = false;
  choices().front()->click();
  const auto replaced = photos.front();
  const auto original = read(replaced);
  auto preview = [&] {
    for (auto b : w.findChildren<QPushButton*>())
      if (b->isVisible() && b->accessibleName() == "查看截图 7.png")
        return b->icon().pixmap(32, 18).toImage().pixelColor(0, 0);
    throw std::runtime_error("missing screenshot preview");
  };
  const auto color = preview();
  image.fill(Qt::yellow);
  check(image.save(QString::fromStdWString(replaced.wstring())),
        "replace screenshot under the same name");
  w.navigate(Gallery);
  settle();
  check(!choices().front()->isChecked() && color != preview(),
        "a replaced file invalidates its selection and preview");
  choices().front()->click();
  choices().back()->click();
  saveText(replaced, "replacement");
  remove(action("删除所选"), true);
  check(readText(replaced) == "replacement" &&
            !fs::exists(bin / replaced.filename()) && photos.size() == 7 &&
            fs::exists(screens / L"1.png"),
        "validate the whole selection before moving any file");
  saveText(replaced, S(original.begin(), original.end()));
  w.navigate(Gallery);
  settle();
  w.findChild<QCheckBox*>("selectPhotoPage")->click();
  remove(action("删除所选"), true);
  check(photos.empty() && fs::is_empty(screens) &&
            w.findChildren<QCheckBox*>("screenshotSelection").isEmpty() &&
            w.findChild<QAbstractButton*>("autoResultCapture"),
        "empty gallery retains its capture switch");
}
}  // namespace chu::tests
