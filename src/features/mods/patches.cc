#include "core/core.h"
#include "features/mods/patches.h"

namespace chu {
// Fixed, reversible MATE rules. No external code or offsets are loaded at
// runtime.
constexpr size_t trackPos = 0x181D178;
const std::vector<Rule>& rules(bool main) {
  static const std::vector<Rule> app = {
      {L"强制共享音频",
       L"需使用 48,000 Hz，可能增加延迟。",
       {{0xE5E663, {1}, {0}}}},
      {L"强制双声道",
       L"适用于耳机或双声道音箱。",
       {{0xE5E71B, {0x75, 0x3F}, {0x90, 0x90}}}},
      {L"禁用选曲计时器",
       L"停留在选曲界面时不再倒计时。",
       {{0x3D7210, {0x32, 0xC0}, {0xB0, 1}}}},
      {L"解除最大曲数限制",
       L"每局超过 9 首时需要开启。",
       {{0x7108D2, {0xF0}, {0xC0}}}},
      {L"跳过 1080p 检测",
       L"放宽对 1920 × 1080 分辨率的要求。",
       {{0x15B13C,
         {0x81, 0xBC, 0x24, 0x34, 2, 0, 0, 0x80, 7, 0, 0, 0x75, 0x1F,
          0x81, 0xBC, 0x24, 0x38, 2, 0, 0, 0x38, 4, 0, 0, 0x75, 0x12},
         Bytes(26, 0x90)}}},
      {L"跳过所有显示器检测",
       L"跳过刷新率和分辨率检查。",
       {{0x15B12E, {0x85, 0xC0, 0x74, 0x3F}, {0xEB, 0x30, 0xEB, 0x2E}}}},
      {L"启用内部调试信息输出",
       L"用于排查运行问题，可能增加日志量。",
       {{0x226946, {0}, {1}}}},
      {L"隐藏结算成就",
       L"隐藏 CHUNITHM ACHIEVEMENT。",
       {{0x8EC7D3, {0x74, 0x12}, {0x90, 0x90}}}}};
  static const std::vector<Rule> daemon = {{L"锁定投币数",
                                            L"仅限个人机台，不增加初始投币。",
                                            {{0x2DD8F8, {0x28}, {8}}}},
                                           {L"忽略 6401 错误",
                                            L"可能掩盖故障，先检查控制器。",
                                            {{0x24D008, {1, 0x19}, {0, 0}},
                                             {0x2503B0, {1, 0x19}, {0, 0}},
                                             {0x25131F, {1, 0x19}, {0, 0}},
                                             {0x251520, {1, 0x19}, {0, 0}}}}};
  return main ? app : daemon;
}
Mod::Mod(const Game& g, bool mainFile)
    : main(mainFile), name(mainFile ? appName : daemonName) {
  try {
    if (g.version != "2.50.00") fail(L"仅支持 MATE 2.50.00 的已验证构建。");
    Path p = g.bin / name;
    if (!fs::exists(p)) fail(L"未找到 " + name);
    if (fs::file_size(p) != (main ? 26306048u : 10276864u))
      fail(L"文件大小与已验证构建不一致。");
    auto b = read(p);
    hash = sha(b);
    for (auto& rule : rules(main)) {
      int state = -1;
      for (auto& a : rule.spans) {
        if (a.on.size() != a.off.size() || a.pos + a.on.size() > b.size())
          fail(L"补丁边界无效");
        auto at = b.begin() + a.pos;
        int v = std::equal(a.off.begin(), a.off.end(), at) ? 0
                : std::equal(a.on.begin(), a.on.end(), at) ? 1
                                                           : -1;
        if (v < 0 || (state >= 0 && state != v))
          fail(rule.label + L" 状态不完整，已阻止修改。");
        state = v;
        std::fill_n(at, a.on.size(), uint8_t(0));
      }
      original.push_back(state);
    }
    values = original;
    if (main) {
      count = oldCount = b[trackPos];
      if (count < 3 || count > 12) fail(L"曲数超出支持范围 3 至 12。");
      b[trackPos] = 0;
    }
    // Mask only editable bytes before matching the tested build.
    if (sha(b) != (main ? "231723b81a6368c6f8ed66b6e17b5b42cf8a019e97d6fd1c45d1"
                          "ceae0fc4ad3b"
                        : "c136a4ddc080b07ddc2bd30d90ad2312bb998880d64fef48db80"
                          "76ad35c5679e"))
      fail(L"文件指纹与已验证构建不符，已阻止修改。");
  } catch (const std::exception& e) {
    problem = wide(e.what());
  }
}
Change Mod::change(const Game& game) const {
  if (!valid() || values.size() != rules(main).size()) fail(L"未通过版本校验");
  auto b = read(game.bin / name);
  if (sha(b) != hash) fail(name + L" 已被其他程序修改，请刷新。");
  if (main) {
    if (count < 3 || count > 12 || (count > 9 && !values[3]))
      fail(L"曲数须为 3 至 12。超过 9 首时请开启解除最大曲数限制。");
    b[trackPos] = uint8_t(count);
  }
  for (size_t i = 0; i < values.size(); ++i)
    for (auto& a : rules(main)[i].spans) {
      const auto& bytes = values[i] ? a.on : a.off;
      std::copy(bytes.begin(), bytes.end(), b.begin() + a.pos);
    }
  return {name, hash, std::move(b)};
}
W Mod::preview() const {
  if (!dirty()) return L"";
  W s = name + L"\n";
  for (size_t i = 0; i < values.size(); ++i)
    if (original[i] != values[i])
      s += L"   " + rules(main)[i].label +
           (values[i] ? L"    关闭 → 开启\n" : L"    开启 → 关闭\n");
  if (count != oldCount)
    s += L"   每局曲数    " + to_wstring(oldCount) + L" → " +
         to_wstring(count) + L"\n";
  return s + L"\n";
}
void verifyProgramBackup(const Game& game, const W& name, const Bytes& bytes) {
  Mod m(game, name == appName);
  if (!m.valid()) fail(L"当前程序与受支持构建不一致，已中止恢复。");
  // Verify that the backup differs only at our whitelisted fields.
  for (size_t j = 0; j < m.values.size(); ++j) {
    auto& a = rules(m.main)[j].spans.front();
    if (bytes.size() != fs::file_size(game.bin / name)) fail(L"备份大小不符");
    m.values[j] = std::equal(a.on.begin(), a.on.end(), bytes.begin() + a.pos);
  }
  if (m.main) m.count = bytes[trackPos];
  if (m.change(game).data != bytes) fail(L"该备份包含受支持项目以外的变更。");
}
}  // namespace chu
