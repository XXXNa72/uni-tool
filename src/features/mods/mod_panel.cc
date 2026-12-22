#include "ui/widgets.h"
#include <QDialog>
#include <QDoubleSpinBox>
#include <QGridLayout>
#include <QScopeGuard>
#include <QSignalBlocker>
#include <cmath>

namespace chu {
using namespace ui;
namespace {
QString signedOffset(int n) {
  return (n > 0 ? "+" : "") + QString::number(n / 10., 'f', 1);
}
QString formatProfile(const mods::Profile& profile) {
  if (!profile.active()) return "已关闭";
  return "本机补偿    A " + signedOffset(profile.offsets.delta[runtime::Play]) +
         "    B " + signedOffset(profile.offsets.delta[runtime::Judge]);
}
}  // namespace
void Window::runtimePanel(QVBoxLayout* parent) {
  auto panel = box();
  parent->addWidget(panel);
  auto layout = column(panel);
  cardTitle(layout, "运行时模组", 0xe8f1, "仅本机");
  auto runtimeRow = row(nullptr, 0, 8);
  runtimeRow->setContentsMargins(16, 12, 16, 12);
  auto desc = column(nullptr, 0, 3);
  desc->addWidget(label("A / B 判偏移", "bold"));
  if (runtimeHost.profile().active())
    desc->addWidget(label(formatProfile(runtimeHost.profile()), "muted"));
  auto statusText = label({}, "muted");
  statusText->setWordWrap(true);
  auto update = [this, statusText] {
    auto status = runtimeHost.status();
    statusText->setText(!runtimeHost.problem.empty() ? q(runtimeHost.problem)
                        : status == L"未启用" ? "已关闭 · 从工具启动时加载"
                                              : q(status));
  };
  auto timer = new QTimer(panel);
  connect(timer, &QTimer::timeout, panel, update);
  timer->start(1000);
  update();
  desc->addWidget(statusText);
  runtimeRow->addLayout(desc, 1);
  auto edit = button("设置", [this] { editRuntime(); });
  edit->setObjectName("runtimeSettings");
  edit->setAccessibleName("设置 A/B 判偏移");
  runtimeRow->addWidget(edit);
  layout->addLayout(runtimeRow);
  layout->addWidget(line());
  auto exact = new Toggle("显示谱面定数", runtimeHost.constantsEnabled(),
                          [this](bool on) { setConstants(on); });
  exact->setObjectName("chartConstants");
  exact->setEnabled(data->app.valid());
  exact->setToolTip(QString("保持 %1 运行。只读取前台游戏窗口中的曲卡区域。")
                        .arg(productName));
  option(layout, "显示谱面定数", "即时生效，需保持工具运行。", exact, true);
}

void Window::setConstants(bool enabled) {
  const auto sync = qScopeGuard([this] {
    if (page != ModPage) return;
    auto* toggle = scroll->widget()->findChild<QAbstractButton*>("chartConstants");
    if (toggle) {
      const QSignalBlocker block(toggle);
      toggle->setChecked(runtimeHost.constantsEnabled());
    }
  });
  if (enabled && !data->app.valid())
    fail(L"游戏版本不匹配，无法启用定数显示。");
  runtimeHost.constants(data->game, data->catalog, enabled, true);
  updateStatus(enabled ? "已开启定数显示，请保持工具运行" : "已关闭定数显示");
}

void Window::editRuntime() {
  QDialog dialog(this);
  dialog.setWindowTitle("运行时模组");
  dialog.setObjectName("offsetProfile");
  dialog.setFixedWidth(482);
  auto layout = column(&dialog, 20, 14);
  auto card = box();
  layout->addWidget(card);
  auto form = column(card);
  auto title = cardTitle(form, "A / B 判偏移", 0xe916);
  auto draft = runtimeHost.profile();
  auto enabled = new Toggle("启用本机偏移", draft.enabled, [](bool) {});
  enabled->setObjectName("enableOffsets");
  title->addWidget(enabled);
  std::array<QDoubleSpinBox*, runtime::TrackCount> edits{};
  for (unsigned i = 0; i < runtime::TrackCount; ++i) {
    const auto& mod = runtime::modules[i];
    auto input = new QDoubleSpinBox;
    input->setObjectName(mod.id);
    input->setAccessibleName(q(mod.name));
    input->setDecimals(1);
    input->setRange(-runtime::maxDeltaTenths / 10.,
                    runtime::maxDeltaTenths / 10.);
    input->setSingleStep(.1);
    input->setButtonSymbols(QAbstractSpinBox::NoButtons);
    input->setFixedSize(68, 30);
    input->setAlignment(Qt::AlignCenter);
    input->setValue(draft.offsets.delta[i] / 10.);
    edits[i] = input;
    option(form, q(mod.name),
           i == runtime::Play ? "叠加到 A 判原值" : "叠加到 B 判原值",
           stepper(input));
  }
  auto example = row();
  example->setContentsMargins(16, 10, 16, 10);
  example->addWidget(label("叠加预览", "bold"), 1);
  auto clear = button("归零", [&] {
    for (auto* edit : edits) edit->setValue(0.);
    enabled->setChecked(false);
  });
  clear->setObjectName("offsetReset");
  clear->setAutoDefault(false);
  example->addWidget(clear);
  form->addLayout(example);
  auto preview = new QGridLayout;
  preview->setContentsMargins(16, 0, 16, 15);
  preview->setVerticalSpacing(7);
  preview->addWidget(label("未补偿时", "muted"), 0, 0);
  preview->addWidget(label("A 判叠加后", "muted"), 1, 0);
  preview->addWidget(label("B 判叠加后", "muted"), 2, 0);
  constexpr std::array<int, 3> bases{-20, 0, 20};
  std::array<std::array<QLabel*, 3>, runtime::TrackCount> cells{};
  for (int col = 0; col < 3; ++col) {
    preview->setColumnStretch(col + 1, 1);
    auto header = label(signedOffset(bases[col]), "muted");
    header->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    preview->addWidget(header, 0, col + 1);
    for (unsigned i = 0; i < runtime::TrackCount; ++i) {
      auto value = label({}, "bold");
      value->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
      cells[i][col] = value;
      preview->addWidget(value, int(i) + 1, col + 1);
    }
  }
  form->addLayout(preview);
  auto hint = label(
      "游戏内判定设置显示叠加后的数值，可超过 ±2.0。\n"
      "本机补偿范围为 ±10.0，步长 0.1。所有账号和 60 / 120 FPS 共用。",
      "muted");
  hint->setWordWrap(true);
  layout->addWidget(hint);
  auto note = label({}, "muted");
  note->setWordWrap(true);
  layout->addWidget(note);
  auto actions = row();
  actions->addWidget(label("原表和玩家设置保持不变", "muted"), 1);
  auto cancel = button("取消", [&dialog] { dialog.reject(); });
  cancel->setAutoDefault(false);
  actions->addWidget(cancel);
  auto apply = button(
      "保存到本机",
      [&] {
        runtimeHost.save(draft);
        dialog.accept();
      },
      0xe74e, "primary");
  apply->setObjectName("saveOffsets");
  apply->setDefault(true);
  actions->addWidget(apply);
  layout->addLayout(actions);
  auto sync = [&] {
    draft.enabled = enabled->isChecked();
    for (unsigned i = 0; i < edits.size(); ++i)
      draft.offsets.delta[i] = int(std::lround(edits[i]->value() * 10));
    for (unsigned i = 0; i < edits.size(); ++i) {
      const auto delta = draft.enabled ? draft.offsets.delta[i] : 0;
      for (size_t col = 0; col < bases.size(); ++col)
        cells[i][col]->setText(
            signedOffset(runtime::combinedTenths(bases[col], delta)));
    }
    const bool available = runtimeHost.problem.empty();
    const bool ok = !draft.enabled || (available && draft.offsets.active());
    note->setText(!available ? q(runtimeHost.problem)
                  : !ok      ? "请至少设置一个非零偏移，或关闭上方开关。"
                  : draft.enabled
                      ? "下次从工具启动时生效。可在模组管理中查看读取状态。"
                      : "开关已关闭。保存后保留填写的数值，不加载偏移。");
    apply->setEnabled(ok);
  };
  connect(enabled, &QAbstractButton::toggled, &dialog, sync);
  for (auto edit : edits)
    connect(edit, &QDoubleSpinBox::valueChanged, &dialog, sync);
  sync();
  if (dialog.exec() == QDialog::Accepted) {
    navigate(ModPage);
    updateStatus(draft.active() ? "已保存本机偏移，下次从工具启动时加载"
                                : "已关闭本机偏移");
  }
}
}  // namespace chu
