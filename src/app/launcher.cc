#include "core/core.h"
#include "core/io.h"
#include <shlobj.h>
#include <commdlg.h>

namespace chu {
Path executableDir() {
  wchar_t p[32768]{};
  GetModuleFileNameW(nullptr, p, 32768);
  return Path(p).parent_path();
}
Path pickFolder(HWND w, const Path& current) {
  IFileOpenDialog* dlg = nullptr;
  Path p;
  if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr,
                              CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dlg))))
    fail(L"无法打开目录选择器");
  dlg->SetOptions(FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST |
                  FOS_DONTADDTORECENT);
  dlg->SetTitle(L"选择 CHUNITHM 根目录或 bin 文件夹");
  IShellItem* item = nullptr;
  if (SUCCEEDED(SHCreateItemFromParsingName(current.c_str(), nullptr,
                                            IID_PPV_ARGS(&item)))) {
    dlg->SetFolder(item);
    item->Release();
  }
  if (SUCCEEDED(dlg->Show(w)) && SUCCEEDED(dlg->GetResult(&item))) {
    PWSTR name = nullptr;
    if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &name))) {
      p = name;
      CoTaskMemFree(name);
    }
    item->Release();
  }
  dlg->Release();
  return p;
}
Path pickLauncher(HWND w) {
  wchar_t buf[32768]{}, desktop[MAX_PATH]{};
  SHGetFolderPathW(w, CSIDL_DESKTOPDIRECTORY, nullptr, 0, desktop);
  OPENFILENAMEW f{};
  f.lStructSize = sizeof(f);
  f.hwndOwner = w;
  f.lpstrFilter = L"游戏启动快捷方式或脚本\0*.lnk;*.bat;*.cmd\0\0";
  f.lpstrFile = buf;
  f.nMaxFile = 32768;
  f.lpstrTitle = L"选择桌面上的 CHUNITHM 启动项";
  f.lpstrInitialDir = desktop;
  f.Flags = OFN_NOCHANGEDIR | OFN_NODEREFERENCELINKS | OFN_DONTADDTORECENT |
            OFN_FILEMUSTEXIST;
  return GetOpenFileNameW(&f) ? Path(buf) : Path{};
}
void openPath(HWND w, const Path& p) {
  if (!fs::exists(p)) fail(L"未找到文件或目录\n" + p.wstring());
  if (INT_PTR(ShellExecuteW(w, L"open", p.c_str(), nullptr, nullptr,
                            SW_SHOWNORMAL)) <= 32)
    fail(L"系统无法打开该路径");
}
void checkLaunchSettings(const Ini& saved, const Ini& current) {
  auto now = current.server();
  if (!now.ready()) fail(L"请先在机台设置中填写有效的服务器地址和机台号。");
  if (now != saved.server() ||
      current.get("dns", "aimeDB") != saved.get("dns", "aimeDB"))
    fail(L"服务器或机台号已被其他程序修改，请刷新后确认设置。");
  if (current.get("chuniio", "path") != saved.get("chuniio", "path"))
    fail(L"控制器驱动已更换，请刷新后确认再启动。");
}
void launch(HWND w, const Game& game, const Path& p) {
  ensureGameClosed();
  Game fresh(game.root);
  checkLaunchSettings(Ini{game.original}, fresh.ini);
  auto ext = lower(p.extension());
  if (!fs::is_regular_file(p) ||
      (ext != L".lnk" && ext != L".bat" && ext != L".cmd"))
    fail(L"请先选择桌面的游戏快捷方式或启动脚本。");
  if (INT_PTR(ShellExecuteW(w, L"open", p.c_str(), nullptr, game.bin.c_str(),
                            SW_SHOWNORMAL)) <= 32)
    fail(L"Windows 无法打开启动项。");
}
}  // namespace chu
