#include "ui/widgets.h"
#include "features/charts/chart.h"
#include "features/charts/difficulty_colors.h"
#include <QCollator>
#include <QPixmapCache>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QScrollBar>
#include <QSet>
#include <QSignalBlocker>
#include <QStyledItemDelegate>
#include <QStyleOptionViewItem>
namespace chu {
using namespace ui;
namespace {
uint32_t rgb(uint32_t x) {
  return 0xff000000 | (((x >> 11) * 255 / 31) << 16) |
         ((((x >> 5) & 63) * 255 / 63) << 8) | ((x & 31) * 255 / 31);
}
uint32_t mix(uint32_t a, uint32_t b, unsigned m, unsigned n) {
  uint32_t r = 0xff000000;
  for (int i = 0; i < 24; i += 8)
    r |= ((((a >> i) & 255) * m + ((b >> i) & 255) * n) / (m + n)) << i;
  return r;
}
}  // namespace
QImage readJacket(const Path& p) {
  auto b = read(p, 4194304);
  if (b.size() < 128 || memcmp(b.data(), "DDS ", 4)) return {};
  auto word = [&](size_t i) {
    uint32_t n;
    memcpy(&n, &b[i], 4);
    return n;
  };
  unsigned w = word(16), h = word(12);
  if (!w || !h || w > 1024 || h > 1024) return {};
  // Some MATE songs and option packs use BC3 or uncompressed RGB565 covers.
  if ((word(80) & 0x40) && word(88) == 16 && word(92) == 0xf800 &&
      word(96) == 0x7e0 && word(100) == 0x1f) {
    unsigned pitch = word(20);
    if (pitch < w * 2 || pitch > (b.size() - 128) / h) return {};
    return QImage(b.data() + 128, int(w), int(h), int(pitch),
                  QImage::Format_RGB16)
        .scaled(96, 96, Qt::KeepAspectRatio, Qt::SmoothTransformation)
        .copy();
  }
  bool bc3 = !memcmp(&b[84], "DXT5", 4);
  unsigned block = bc3 ? 16 : 8;
  if ((!bc3 && memcmp(&b[84], "DXT1", 4)) ||
      b.size() < 128 + ((w + 3) / 4) * ((h + 3) / 4) * block)
    return {};
  QImage output(int(w), int(h), QImage::Format_ARGB32);
  auto* pixels = reinterpret_cast<uint32_t*>(output.bits());
  size_t pos = 128;
  for (unsigned y = 0; y < h; y += 4)
    for (unsigned x = 0; x < w; x += 4, pos += block) {
      size_t color = pos + (bc3 ? 8 : 0);
      uint32_t a = word(color) & 65535, z = word(color) >> 16,
               mask = word(color + 4);
      uint32_t c[] = {rgb(a), rgb(z), 0, 0};
      c[2] = mix(c[0], c[1], bc3 || a > z ? 2 : 1, 1);
      if (bc3 || a > z) c[3] = mix(c[0], c[1], 1, 2);
      unsigned alpha[8]{};
      uint64_t indices = 0;
      if (bc3) {
        alpha[0] = b[pos];
        alpha[1] = b[pos + 1];
        unsigned n = alpha[0] > alpha[1] ? 7 : 5;
        alpha[7] = 255;
        for (unsigned k = 1; k < n; ++k)
          alpha[k + 1] = ((n - k) * alpha[0] + k * alpha[1]) / n;
        memcpy(&indices, &b[pos + 2], 6);
      }
      for (unsigned j = 0; j < 4; ++j)
        for (unsigned i = 0; i < 4; ++i, mask >>= 2, indices >>= 3)
          if (y + j < h && x + i < w) {
            auto value = c[mask & 3];
            if (bc3) value = (value & 0x00ffffff) | (alpha[indices & 7] << 24);
            pixels[(y + j) * w + x + i] = value;
          }
    }
  return output.scaled(96, 96, Qt::KeepAspectRatio, Qt::SmoothTransformation);
}

namespace {
constexpr int songLimit = 40, photoLimit = 9;
constexpr int levelMatchRole = Qt::UserRole;

QStringList availableLevels(const Catalog& catalog) {
  QSet<QString> levels;
  for (const auto& song : catalog.songs)
    for (const auto& level : song.levels)
      if (!level.empty()) levels.insert(q(level));
  auto sorted = levels.values();
  QCollator order(QLocale::English);
  order.setNumericMode(true);
  std::sort(sorted.begin(), sorted.end(), order);
  return sorted;
}

// Bare numbers still search song IDs. A plus sign or Lv prefix is explicit.
QString levelShortcut(const QString& text) {
  static const QRegularExpression pattern(
      R"(^(?:LV[.:]?\s*([0-9]+\+?|WE)|([0-9]+\+))$)");
  const auto match = pattern.match(text.trimmed().toUpper());
  return match.captured(1).isEmpty() ? match.captured(2) : match.captured(1);
}

// Choose text colors at paint time so switching themes preserves the user's
// current row and scroll position, without rebuilding the song list.
class SongDelegate final : public QStyledItemDelegate {
 public:
  using QStyledItemDelegate::QStyledItemDelegate;

  void paint(QPainter* painter, const QStyleOptionViewItem& option,
             const QModelIndex& index) const override {
    QStyledItemDelegate::paint(painter, option, index);
    if (!index.data(levelMatchRole).toBool()) return;
    auto tint = option.palette.color(QPalette::Link);
    tint.setAlpha(40);
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing);
    painter->setPen(Qt::NoPen);
    painter->setBrush(tint);
    painter->drawRoundedRect(option.rect.adjusted(5, 13, -5, -13), 6, 6);
    painter->restore();
  }

 protected:
  void initStyleOption(QStyleOptionViewItem* option,
                       const QModelIndex& index) const override {
    QStyledItemDelegate::initStyleOption(option, index);
    const int difficulty = index.column() - 2;
    if (difficulty < 0 || difficulty >= 6) return;
    const auto ink = option->text == "–"
                         ? option->palette.color(QPalette::PlaceholderText)
                         : QColor(difficultyInk(difficulty));
    option->palette.setColor(QPalette::Text, ink);
  }
};
QTableWidget* table(QStringList heads) {
  auto w = new QTableWidget(0, int(heads.size()));
  w->setHorizontalHeaderLabels(heads);
  w->verticalHeader()->hide();
  w->setShowGrid(false);
  w->setSelectionBehavior(QAbstractItemView::SelectRows);
  w->setSelectionMode(QAbstractItemView::SingleSelection);
  w->setEditTriggers(QAbstractItemView::NoEditTriggers);
  w->horizontalHeader()->setHighlightSections(false);
  w->verticalHeader()->setDefaultSectionSize(52);
  w->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
  w->setMinimumHeight(270);
  w->setFocusPolicy(Qt::StrongFocus);
  return w;
}
QTableWidgetItem* cell(QString text, bool center = true) {
  auto item = new QTableWidgetItem(text);
  if (center) item->setTextAlignment(Qt::AlignCenter);
  item->setToolTip(text);
  return item;
}
}  // namespace
QPixmap image(const Path& path, bool dds) {
  if (path.empty()) return {};
  QString key = q(path.wstring());
  QPixmap result;
  if (QPixmapCache::find(key, &result)) return result;
  try {
    if (dds)
      result = QPixmap::fromImage(readJacket(path));
    else {
      QImageReader reader(key);
      auto size = reader.size();
      if (!size.isValid() || size.width() > 16384 || size.height() > 16384)
        return {};
      reader.setAutoTransform(true);
      reader.setScaledSize(size.scaled(560, 290, Qt::KeepAspectRatio));
      result = QPixmap::fromImage(reader.read());
    }
    if (!result.isNull()) QPixmapCache::insert(key, result);
  } catch (const std::exception&) {
    return {};
  }
  return result;
}
void Window::music() {
  auto& cat = data->catalog;
  section(
      "乐曲库",
      QString(
          "已合并 %1 条重复记录，跳过 %2 条异常记录。双击难度可预览对应谱面。")
          .arg(cat.merged)
          .arg(cat.skipped));
  auto filter = row();
  content->addLayout(filter);
  auto search = new QLineEdit(query);
  search->setObjectName("search");
  search->setPlaceholderText("曲名/艺术家/ID/Lv13");
  search->setToolTip("输入 Lv13、13+ 或 LvWE 精确搜索等级，纯数字仍用于搜索 ID");
  search->setClearButtonEnabled(true);
  search->setFixedHeight(36);
  search->addAction(QIcon(symbol(0xe721, 16)), QLineEdit::LeadingPosition);
  filter->addWidget(search, 1);
  auto kind = new FilterBox;
  kind->setFixedSize(140, 36);
  kind->addItem("所有分类");
  for (auto& s : cat.genres) kind->addItem(q(s));
  auto levels = new FilterBox;
  levels->setObjectName("songLevel");
  levels->setAccessibleName("谱面等级");
  levels->setToolTip("匹配任一难度的谱面等级，区分 13 和 13+");
  levels->setFixedSize(104, 36);
  levels->addItem("所有等级");
  levels->addItems(availableLevels(cat));
  // A shortcut takes over the level selector until the user edits either input.
  const auto syncLevel = [this, levels] {
    const QSignalBlocker blocker(levels);
    const auto shortcut = levelShortcut(query);
    const int index = levels->findText(shortcut.isEmpty() ? songLevel : shortcut);
    levels->setCurrentIndex(std::max(0, index));
    if (index < 0 || !shortcut.isEmpty()) songLevel.clear();
  };
  syncLevel();
  auto source = new FilterBox;
  source->setFixedSize(118, 36);
  source->addItem("所有数据包");
  for (auto& p : cat.packs) source->addItem(q(p.name));
  kind->setCurrentIndex(std::max(0, kind->findText(genre)));
  source->setCurrentIndex(std::max(0, source->findText(pack)));
  genre = kind->currentIndex() ? kind->currentText() : QString();
  pack = source->currentIndex() ? source->currentText() : QString();
  for (auto box : {levels, kind, source}) {
    box->setStyleSheet("QComboBox {padding-right:6px;}");
    filter->addWidget(box);
  }
  filter->addWidget(button(
      "随机一首",
      [this] {
        if (filtered.empty()) return;
        int pos = QRandomGenerator::global()->bounded(int(filtered.size()));
        songPage = pos / songLimit;
        fillMusic();
        songs->selectRow(pos % songLimit);
        songs->scrollToItem(songs->item(pos % songLimit, 0));
      },
      0xe8b1));
  auto preview = [this](int r, int col) {
    if (!songs || r < 0 || songPage * songLimit + r >= int(filtered.size()))
      return;
    const auto& s =
        data->catalog.songs.at(filtered.at(songPage * songLimit + r));
    int d = col >= 2 && col < 8 ? col - 2 : -1;
    if (d >= 0 && s.levels[d].empty()) {
      updateStatus("当前乐曲没有该难度的谱面");
      return;
    }
    if (d < 0) {
      for (int j = 0; j < 6; ++j) {
        if (songs->item(r, j + 2)->data(levelMatchRole).toBool()) {
          d = j;
          break;
        }
      }
    }
    previewChart(this, s, d, local);
  };
  songs = table({"ID", "乐曲 / 艺术家", "BAS", "ADV", "EXP", "MAS", "ULT", "WE",
                 "数据包"});
  songs->setItemDelegate(new SongDelegate(songs));
  songs->setIconSize({39, 39});
  songs->setColumnWidth(0, 70);
  songs->setColumnWidth(8, 78);
  for (int i = 2; i < 8; ++i) songs->setColumnWidth(i, 51);
  songs->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
  content->addWidget(songs, 1);
  auto foot = row();
  content->addLayout(foot);
  songStats = label({}, "muted");
  auto launchPreview = button(
      "谱面预览",
      [this, preview] {
        int col = songs->currentColumn();
        int r = songs->currentRow();
        if (r < 0 || songPage * songLimit + r >= int(filtered.size())) return;
        if (col >= 2 && col < 8 &&
            data->catalog.songs.at(filtered.at(songPage * songLimit + r))
                .levels[col - 2]
                .empty())
          col = -1;
        preview(r, col);
      },
      0xe768, "primary");
  launchPreview->setAccessibleName("谱面预览");
  auto audio = button(
      "单曲音频",
      [this] {
        int r = songs->currentRow();
        if (r >= 0 && songPage * songLimit + r < int(filtered.size()))
          editAudio(
              data->catalog.songs.at(filtered.at(songPage * songLimit + r)));
      },
      0xe767);
  audio->setAccessibleName("单曲音频");
  audio->setEnabled(false);
  auto folder = button(
      "所在目录",
      [this] {
        int r = songs->currentRow();
        if (r >= 0 && songPage * songLimit + r < int(filtered.size()))
          open(data->catalog.songs.at(filtered.at(songPage * songLimit + r))
                   .folder);
      },
      0xe8b7);
  folder->setEnabled(false);
  launchPreview->setEnabled(false);
  connect(songs, &QTableWidget::currentCellChanged, songs,
          [launchPreview, folder, audio](int r, int, int, int) {
            audio->setEnabled(r >= 0);
            launchPreview->setEnabled(r >= 0);
            folder->setEnabled(r >= 0);
          });
  foot->addWidget(launchPreview);
  foot->addWidget(audio);
  foot->addWidget(folder);
  foot->addWidget(songStats);
  foot->addStretch();
  previous = button("上一页", [this] {
    --songPage;
    fillMusic();
  });
  next = button("下一页", [this] {
    ++songPage;
    fillMusic();
  });
  pageNumber = label("", "bold");
  pageNumber->setMinimumWidth(64);
  pageNumber->setAlignment(Qt::AlignCenter);
  foot->addWidget(previous);
  foot->addWidget(pageNumber);
  foot->addWidget(next);
  connect(search, &QLineEdit::textChanged, search,
          [this, syncLevel](const QString& value) {
            query = value;
            syncLevel();
            songPage = 0;
            fillMusic();
          });
  connect(levels, &QComboBox::currentIndexChanged, levels,
          [this, levels, search](int i) {
            songLevel = i ? levels->currentText() : QString();
            if (!levelShortcut(query).isEmpty()) {
              search->clear();
              return;
            }
            songPage = 0;
            fillMusic();
          });
  connect(kind, &QComboBox::currentIndexChanged, kind, [this, kind](int i) {
    genre = i ? kind->currentText() : QString();
    songPage = 0;
    fillMusic();
  });
  connect(source, &QComboBox::currentIndexChanged, source,
          [this, source](int i) {
            pack = i ? source->currentText() : QString();
            songPage = 0;
            fillMusic();
          });
  connect(
      songs, &QTableWidget::cellActivated, songs,
      [this, preview](int r, int c) { guard(this, [&] { preview(r, c); }); });
  fillMusic();
}
void Window::fillMusic() {
  auto& library = data->catalog.songs;
  filtered.clear();
  const QString shortcut = levelShortcut(query);
  const W level = (shortcut.isEmpty() ? songLevel : shortcut).toStdWString();
  const W term = shortcut.isEmpty() ? chu::lower(query.trimmed().toStdWString())
                                    : W{};
  const W kind = genre.toStdWString(), source = pack.toStdWString();
  for (int i = 0; i < int(library.size()); ++i) {
    const auto& s = library[i];
    if ((kind.empty() || s.genre == kind) &&
        (source.empty() || s.pack == source) &&
        (level.empty() || std::find(s.levels.begin(), s.levels.end(), level) !=
                              s.levels.end()) &&
        (term.empty() || s.keywords.find(term) != W::npos))
      filtered.push_back(i);
  }
  const int total = int(filtered.size()),
            maxPage = std::max(0, total - 1) / songLimit;
  songPage = std::clamp(songPage, 0, maxPage);
  previous->setEnabled(songPage > 0);
  next->setEnabled(songPage < maxPage);
  pageNumber->setText(QString("%1 / %2").arg(songPage + 1).arg(maxPage + 1));
  songStats->setText(total ? QString("共 %1 首乐曲").arg(number(total))
                           : "没有匹配的乐曲");
  int first = songPage * songLimit, n = std::min(total - first, songLimit);
  songs->setUpdatesEnabled(false);
  songs->clearContents();
  songs->setRowCount(n);
  for (int i = 0; i < n; ++i) {
    auto& s = library[filtered[first + i]];
    songs->setItem(i, 0, cell(QString::number(s.id)));
    auto title = cell(q(s.title) + "\n" + q(s.artist), false);
    auto jacket = image(s.jacket, true);
    if (!jacket.isNull()) title->setIcon(QIcon(jacket));
    songs->setItem(i, 1, title);
    for (int j = 0; j < 6; ++j) {
      bool present = !s.levels[j].empty();
      auto lv = cell(present ? q(s.levels[j]) : "–");
      if (present) lv->setToolTip("双击预览谱面");
      if (present && s.levels[j] == level) lv->setData(levelMatchRole, true);
      auto font = lv->font();
      font.setBold(present);
      lv->setFont(font);
      songs->setItem(i, j + 2, lv);
    }
    songs->setItem(i, 8, cell(q(s.pack)));
  }
  if (songs->rowCount() > 0)
    songs->setCurrentCell(0, 1);
  else
    songs->setCurrentCell(-1, -1);
  songs->scrollToTop();
  songs->setUpdatesEnabled(true);
}
void Window::packages() {
  section(
      "扩展包",
      "列出基础数据和扩展目录。曲目数按包统计，同一首乐曲可能出现在多个包中。",
      "打开扩展目录", [this] { open(data->game.options); });
  auto list = table({"数据包", "类型", "资源目录", "乐曲数", "操作"});
  list->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
  list->horizontalHeader()->setSectionResizeMode(4, QHeaderView::Fixed);
  list->setColumnWidth(4, 230);
  content->addWidget(list, 1);
  for (auto& p : data->catalog.packs) {
    const int i = list->rowCount();
    list->insertRow(i);
    list->setItem(i, 0, cell(q(p.name)));
    list->setItem(i, 1,
                  cell(p.folder == data->game.base ? "基础数据" : "扩展包"));
    list->setItem(i, 2, cell(QString::number(p.groups)));
    list->setItem(i, 3, cell(number(p.songs)));
    auto actions = box("actions");
    auto h = row(actions, 7, 8);
    auto filter = button("查看乐曲", [this, name = q(p.name)] {
      query.clear();
      genre.clear();
      songLevel.clear();
      pack = name;
      songPage = 0;
      navigate(Music);
    });
    filter->setEnabled(p.songs > 0);
    h->addWidget(filter);
    h->addWidget(
        button("打开目录", [this, path = p.folder] { open(path); }, 0xe8b7));
    list->setCellWidget(i, 4, actions);
  }
}
void Window::resultSaved(Path path) {
  if (!data) return;
  if (path.empty()) {
    captureError = "未能保存本次截图。请检查截图目录是否可写、磁盘空间是否充足。";
  } else {
    if (path.parent_path() != data->game.screens) return;
    auto& photos = data->catalog.photos;
    auto pos = std::lower_bound(photos.begin(), photos.end(), path,
                                std::greater<Path>());
    if (pos == photos.end() || *pos != path) photos.insert(pos, path);
    photoPage = 0;
    captureError.clear();
  }
  // Keep pending edits on other pages intact. No game rescan or popup.
  if (page == Gallery) navigate(Gallery);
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
    content->addWidget(label("没有找到 PNG 或 JPG 截图。", "hint"));
    return;
  }
  auto pages = row();
  pages->addWidget(label(QString("共 %1 张").arg(number(all.size())), "hint"));
  pages->addStretch();
  int last = (int(all.size()) - 1) / photoLimit;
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
  for (int i = 0;
       i < photoLimit && photoPage * photoLimit + i < int(all.size()); ++i) {
    auto p = all[photoPage * photoLimit + i];
    auto pic = image(p, false);
    auto pane = box();
    auto v = column(pane, 7, 5);
    auto b = button(
        pic.isNull() ? "预览不可用" : "", [this, p] { open(p); }, 0, "flat");
    b->setFixedHeight(137);
    b->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    b->setIcon(QIcon(pic));
    b->setIconSize({207, 132});
    v->addWidget(b);
    auto name = label(q(p.stem().wstring()), "muted");
    name->setAlignment(Qt::AlignCenter);
    name->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    v->addWidget(name);
    grid->addWidget(pane, i / 3, i % 3);
  }
  for (int i = 0; i < 3; ++i) grid->setColumnStretch(i, 1);
}
}  // namespace chu
