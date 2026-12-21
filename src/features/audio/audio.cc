#include "ui/widgets.h"
#include <QDialog>

namespace chu {
using namespace ui;
namespace {
QString duration(int ms) {
  return QString("%1:%2.%3")
      .arg(ms / 60000)
      .arg(ms % 60000 / 1000, 2, 10, QChar('0'))
      .arg(ms % 1000, 3, 10, QChar('0'));
}
QString actionText(int ms) {
  if (!ms) return "原始起点";
  return QString(ms > 0 ? "开头静音 %1 ms" : "裁剪开头 %1 ms")
      .arg(std::abs(ms));
}
}  // namespace
void Window::editAudio(const Song& song) {
  auto cue = findMusicCue(data->game, data->catalog, song);
  QStringList affected;
  for (const auto& other : data->catalog.songs)
    if (other.cueId == song.cueId && other.id != song.id)
      affected << QString("%1 · %2").arg(other.id).arg(q(other.title));
  QDialog dialog(this);
  dialog.setObjectName("musicOffsetDialog");
  dialog.setWindowTitle("单曲音频");
  dialog.setFixedWidth(512);
  auto layout = column(&dialog, 20, 14);
  auto title = row(nullptr, 0, 14);
  auto cover = label({});
  cover->setFixedSize(64, 64);
  if (!song.jacket.empty()) {
    auto pix = image(song.jacket, true);
    cover->setPixmap(
        pix.scaled(64, 64, Qt::KeepAspectRatio, Qt::SmoothTransformation));
  }
  title->addWidget(cover);
  auto text = column(nullptr, 0, 5);
  auto songName = label(q(song.title), "cardTitle");
  songName->setWordWrap(true);
  text->addWidget(songName);
  text->addWidget(
      label(QString("ID %1   ·   %2").arg(song.id).arg(q(cue.key)), "muted"));
  title->addLayout(text, 1);
  layout->addLayout(title);
  auto panel = box();
  auto editor = column(panel);
  cardTitle(editor, "游玩音乐偏移", 0xe767, "单位  ms");
  auto settings = column(nullptr, 0, 12);
  settings->setContentsMargins(16, 14, 16, 14);
  editor->addLayout(settings);
  auto input = spin(std::max(-60000, 1 - cue.durationMs), 60000, cue.offsetMs);
  input->setKeyboardTracking(true);
  input->setObjectName("audioOffsetMs");
  input->setAccessibleName("单曲音频偏移毫秒");
  input->setFixedSize(74, 30);
  auto edit = row();
  edit->addWidget(label("正值延迟，负值裁剪开头。", "muted"), 1);
  edit->addWidget(stepper(input));
  settings->addLayout(edit);
  auto steps = row(nullptr, 0, 6);
  for (int amount : {-100, -10, 0, 10, 100}) {
    auto btn = button(
        !amount ? "归零" : (amount > 0 ? "+" : "") + QString::number(amount),
        [input, amount] {
          input->setValue(amount ? input->value() + amount : 0);
        });
    btn->setAutoDefault(false);
    steps->addWidget(btn, 1);
  }
  settings->addLayout(steps);
  settings->addWidget(line());
  auto summary = row();
  auto operation = label({}, "bold"), total = label({}, "muted");
  summary->addWidget(operation);
  summary->addStretch();
  summary->addWidget(total);
  settings->addLayout(summary);
  layout->addWidget(panel);
  auto note = label(
      "相对原曲设置，覆盖上次偏移。所有难度共用，选曲试听不变。设为 0 "
      "可恢复原始起点。",
      "muted");
  note->setWordWrap(true);
  layout->addWidget(note);
  if (!affected.isEmpty()) {
    auto warning = label(QString("另有 %1 首乐曲共用这份音频，会一起生效。\n%2")
                             .arg(affected.size())
                             .arg(affected.mid(0, 3).join("、")),
                         "alert");
    warning->setToolTip(affected.join("\n"));
    warning->setWordWrap(true);
    layout->addWidget(warning);
  }
  auto actions = row();
  actions->addWidget(label("当前  " + actionText(cue.offsetMs), "muted"));
  actions->addStretch();
  auto cancel = button("取消", [&dialog] { dialog.reject(); });
  cancel->setAutoDefault(false);
  actions->addWidget(cancel);
  auto saveAudio = button(
      "保存音频偏移",
      [&] {
        int ms = input->value();
        if (ms == cue.offsetMs) return;
        QString question = q(song.title) + "\n" + actionText(cue.offsetMs) +
                           "  →  " + actionText(ms) + "\n\n";
        if (!affected.isEmpty())
          question += QString("将影响共用这份音频的 %1 首乐曲。\n")
                          .arg(affected.size() + 1);
        if (!confirm(
                "保存单曲偏移",
                question + "仅修改游玩音乐的 ACB 播放指令，写入前自动备份。"))
          return;
        auto latest = findMusicCue(data->game, data->catalog, song);
        if (latest.key != cue.key || latest.source != cue.source)
          fail(L"音频包已变化，请刷新曲库后再试。");
        Store(local, data->game)
            .apply(L"单曲音频 · " + to_wstring(song.id) + L" · " +
                       to_wstring(ms) + L" ms",
                   {cue.change(ms)});
        dialog.accept();
        updateStatus("已保存音频偏移并备份原文件");
      },
      0xe74e, "primary");
  saveAudio->setDefault(true);
  actions->addWidget(saveAudio);
  layout->addLayout(actions);
  auto showOffset = [&](int ms) {
    total->setText(duration(cue.durationMs) + "  →  " +
                   duration(cue.durationMs + ms));
    operation->setText(actionText(ms));
    saveAudio->setEnabled(ms != cue.offsetMs);
  };
  connect(input, &QSpinBox::valueChanged, &dialog, showOffset);
  showOffset(cue.offsetMs);
  dialog.exec();
}
}  // namespace chu
