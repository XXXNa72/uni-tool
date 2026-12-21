#include "ui/widgets.h"

namespace chu {
using namespace ui;
void Window::mods() {
  auto& app = data->app;
  auto& daemon = data->daemon;
  const int enabled = app.active() + daemon.active();
  section(
      "模组管理",
      app.valid() && daemon.valid()
          ? QString("MATE %1 已匹配。已启用 %2 / 10 个程序补丁，每局 %3 首。")
                .arg(q(data->game.version))
                .arg(enabled)
                .arg(app.oldCount)
          : "仅可修改已通过文件校验的项目。");
  auto grid = row(nullptr, 0, 16);
  content->addLayout(grid);
  auto first = column(nullptr, 0, 15), second = column(nullptr, 0, 15);
  grid->addLayout(first, 1);
  grid->addLayout(second, 1);
  auto add = [this](QVBoxLayout* l, Mod& m, size_t i, bool last = false) {
    auto& rule = rules(m.main)[i];
    auto* toggle = new Toggle(q(rule.label), m.values[i] != 0,
                              [this, mod = &m, i](bool on) {
                                mod->values[i] = on;
                                updateStatus();
                              });
    toggle->setObjectName(QString(m.main ? "app%1" : "daemon%1").arg(i));
    option(l, q(rule.label), q(rule.desc), toggle, last);
    return toggle;
  };
  runtimePanel(second);
  auto audio = group(first, "音频", 0xe767);
  if (app.valid()) {
    add(audio, app, 0);
    add(audio, app, 1);
  }
  option(audio, "单曲音频", "延迟播放或裁剪开头。",
         button("选择乐曲", [this] { navigate(Music); }), true);
  if (app.valid()) {
    auto play = group(first, "选曲与结算", 0xe8d6, q(app.name));
    add(play, app, 2);
    auto limit = add(play, app, 3);
    limit->setEnabled(app.count <= 9);
    auto count = spin(3, 12, app.count);
    count->setObjectName("tracks");
    count->setAccessibleName("每局曲数");
    connect(count, &QSpinBox::valueChanged, count, [this, limit](int n) {
      data->app.count = n;
      if (n > 9) limit->setChecked(true);
      limit->setEnabled(n <= 9);
      updateStatus();
    });
    option(play, "每局曲数", "可设置 3 至 12 首。", stepper(count));
    add(play, app, 7, true);
    auto screenGroup = group(second, "显示与调试", 0xe7f4, q(app.name));
    add(screenGroup, app, 4);
    add(screenGroup, app, 5);
    add(screenGroup, app, 6, true);
  } else {
    auto err = label(q(app.name) + "\n" + q(app.problem), "alert");
    err->setWordWrap(true);
    first->addWidget(err);
  }
  if (daemon.valid()) {
    auto other = group(second, "机台服务", 0xe950, q(daemon.name));
    add(other, daemon, 0);
    add(other, daemon, 1, true);
  } else {
    auto err = label(q(daemon.name) + "\n" + q(daemon.problem), "alert");
    err->setWordWrap(true);
    second->addWidget(err);
  }
  first->addStretch();
  second->addStretch();
  auto tip = row();
  tip->addWidget(glyph(0xe946, 16));
  tip->addWidget(
      label(
          "运行时模组单独设置。程序补丁请点击「保存更改」，写入前会自动备份。",
          "muted"),
      1);
  content->addLayout(tip);
}
}  // namespace chu
