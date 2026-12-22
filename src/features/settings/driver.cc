#include "ui/widgets.h"
#include <QDialog>
#include <QDir>
#include <QFileDialog>
#include <QListWidget>
#include <QStandardPaths>

namespace chu {
using namespace ui;
namespace {
template <class T>
bool readHeader(QFile& file, T& header) {
  return file.read(reinterpret_cast<char*>(&header), sizeof(T)) == sizeof(T);
}

// Inspect only the export directory of a 32-bit DLL. Searching the entire
// file would also match the program that imports the controller functions.
bool controllerCandidate(const QString& path) {
  QFile file(path);
  IMAGE_DOS_HEADER dos{};
  IMAGE_NT_HEADERS32 nt{};
  if (!file.open(QIODevice::ReadOnly) || !readHeader(file, dos) ||
      dos.e_magic != IMAGE_DOS_SIGNATURE || dos.e_lfanew < 0 ||
      !file.seek(dos.e_lfanew) || !readHeader(file, nt) ||
      nt.Signature != IMAGE_NT_SIGNATURE ||
      nt.FileHeader.Machine != IMAGE_FILE_MACHINE_I386 ||
      !(nt.FileHeader.Characteristics & IMAGE_FILE_DLL) ||
      nt.FileHeader.SizeOfOptionalHeader != sizeof(nt.OptionalHeader) ||
      nt.OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR32_MAGIC ||
      !nt.OptionalHeader.NumberOfRvaAndSizes ||
      nt.FileHeader.NumberOfSections > 96)
    return false;
  const auto& exports =
      nt.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT];
  if (!exports.VirtualAddress || exports.Size < sizeof(IMAGE_EXPORT_DIRECTORY) ||
      exports.Size > 1024 * 1024)
    return false;
  for (int i = 0; i < nt.FileHeader.NumberOfSections; ++i) {
    IMAGE_SECTION_HEADER section{};
    if (!readHeader(file, section)) return false;
    const qint64 offset = qint64(exports.VirtualAddress) - section.VirtualAddress;
    if (offset < 0 || offset + exports.Size > section.SizeOfRawData) continue;
    if (!file.seek(section.PointerToRawData + offset)) return false;
    const auto names = file.read(exports.Size);
    // The game hook also exports the controller API, but is the host itself.
    return !names.toLower().contains("chusanhook.dll") &&
           names.contains("chuni_io_jvs_init") &&
           names.contains("chuni_io_slider_init");
  }
  return false;
}

QString driverPath(const QDir& bin, const QString& value) {
  if (value.isEmpty()) return {};
  return QDir::toNativeSeparators(QDir::cleanPath(bin.absoluteFilePath(value)));
}
}  // namespace

void Window::chooseDriver() {
  const QDir bin(q(data->game.bin.wstring()));
  const auto saved = q(data->game.ini.get("chuniio", "path"));
  const auto draft = data->driver ? q(data->driver->source.wstring()) : saved;
  const bool importSaved = !data->driver && QFileInfo(saved).fileName() != saved &&
                           QFileInfo(driverPath(bin, saved)).isFile();
  QDialog dialog(this);
  dialog.setObjectName("driverPicker");
  dialog.setWindowTitle("选择控制器驱动");
  dialog.resize(520, 370);
  auto layout = column(&dialog, 20, 12);
  auto heading = row();
  heading->addWidget(label("控制器驱动", "cardTitle"), 1);
  layout->addLayout(heading);
  auto hint = label("选择厂商提供的 DLL。保存时会把驱动和 segatools.ini 放在同一文件夹。",
                    "hint");
  hint->setWordWrap(true);
  layout->addWidget(hint);
  auto list = new QListWidget;
  list->setObjectName("driverList");
  list->setAccessibleName("控制器驱动列表");
  list->setTextElideMode(Qt::ElideMiddle);
  list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  list->setStyleSheet(
      "QListWidget {border:1px solid palette(mid);border-radius:7px;}"
      "QListWidget::item {padding:10px 12px;}"
      "QListWidget::item:selected {background:palette(highlight);"
      "color:palette(highlighted-text);}");
  layout->addWidget(list, 1);
  auto add = [&](const QString& value) {
    const auto path = driverPath(bin, value);
    for (int i = 0; i < list->count(); ++i) {
      auto item = list->item(i);
      const auto other = driverPath(bin, item->data(Qt::UserRole).toString());
      if (path.compare(other, Qt::CaseInsensitive) == 0) return item;
    }
    auto name = path.isEmpty() ? QString("未选择驱动")
                               : QFileInfo(path).fileName();
    if (value == saved && !value.isEmpty()) name += "    ·    当前配置";
    if (!path.isEmpty() && !QFileInfo(path).isFile())
      name += "    ·    文件未找到";
    auto item = new QListWidgetItem(name, list);
    item->setData(Qt::UserRole, value);
    item->setToolTip(path);
    return item;
  };
  add(saved);
  auto selected = add(draft);
  for (const auto& file : bin.entryList({"*.dll"}, QDir::Files, QDir::Name)) {
    if (controllerCandidate(bin.filePath(file))) add(file);
  }
  auto location = label({}, "muted");
  location->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
  location->setTextInteractionFlags(Qt::TextSelectableByMouse);
  layout->addWidget(location);
  auto help = label({}, "muted");
  help->setWordWrap(true);
  layout->addWidget(help);
  auto actions = row();
  auto browseFile = button(
      "选择本地文件…",
      [&] {
        const auto file = QFileDialog::getOpenFileName(
            &dialog, "选择控制器驱动",
            QStandardPaths::writableLocation(QStandardPaths::DownloadLocation),
            "控制器驱动 (*.dll)");
        if (!file.isEmpty())
          list->setCurrentItem(add(QDir::toNativeSeparators(file)));
      },
      0xe8b7);
  browseFile->setObjectName("browseDriver");
  heading->addWidget(browseFile);
  actions->addStretch();
  actions->addWidget(button("取消", [&] { dialog.reject(); }));
  auto ok = button("确认选择", [&] { dialog.accept(); }, 0, "confirmDriver");
  ok->setDefault(true);
  actions->addWidget(ok);
  layout->addLayout(actions);
  auto value = [list] {
    return list->currentItem()->data(Qt::UserRole).toString();
  };
  connect(list, &QListWidget::currentItemChanged, &dialog, [&] {
    if (!list->currentItem()) {
      ok->setEnabled(false);
      return;
    }
    const auto choice = value();
    const auto path = driverPath(bin, choice);
    location->setText(location->fontMetrics().elidedText(
        path.isEmpty() ? QString("尚未指定驱动文件") : path, Qt::ElideMiddle, 470));
    location->setToolTip(path);
    QString error;
    const auto filename = QFileInfo(path).fileName();
    if (choice != saved || importSaved) {
      if (!QFileInfo(path).isFile())
        error = "找不到这个文件，请重新选择。";
      else if (!path.endsWith(".dll", Qt::CaseInsensitive))
        error = "请选择控制器配套的 DLL 文件。";
      else if (filename.compare("chusanhook.dll", Qt::CaseInsensitive) == 0 ||
               filename.compare("chusanamhook.dll", Qt::CaseInsensitive) == 0)
        error = "这是游戏组件，请选择控制器配套的驱动。";
      else if (filename.contains(';') || filename.contains('#'))
        error = "请先移除文件名中的分号或井号，再选择驱动。";
    }
    ok->setEnabled(error.isEmpty() && (choice != draft || importSaved));
    if (!error.isEmpty())
      help->setText(error);
    else if (importSaved && choice == saved)
      help->setText("当前配置使用了完整路径。确认并保存后，将改用同目录的驱动。");
    else if (!choice.isEmpty() && choice != saved && !controllerCandidate(path))
      help->setText("未识别出这款驱动，请先确认文件来源和适用型号。");
    else
      help->setText("请只选择来源可靠的驱动。保存更改后，下次启动游戏时生效。");
  });
  list->setCurrentItem(selected);
  if (dialog.exec() != QDialog::Accepted) return;
  if (value() == saved && !importSaved) {
    data->driver.reset();
  } else {
    auto plan = planDriver(data->game, driverPath(bin, value()).toStdWString());
    if (!plan.copy && q(plan.name).compare(saved, Qt::CaseInsensitive) == 0) {
      data->driver.reset();
      navigate(Settings);
      updateStatus("当前已使用这份驱动");
      return;
    } else {
      data->driver = std::move(plan);
    }
  }
  navigate(Settings);
}
}  // namespace chu
