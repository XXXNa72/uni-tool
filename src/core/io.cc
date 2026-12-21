#include "core/core.h"
#include "core/io.h"
#include <bcrypt.h>
#include <tlhelp32.h>
#include <fstream>

namespace chu {
S utf8(const W& s) {
  int n = WideCharToMultiByte(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0,
                              nullptr, nullptr);
  S r(n, ' ');
  WideCharToMultiByte(CP_UTF8, 0, s.data(), int(s.size()), r.data(), n, nullptr,
                      nullptr);
  return r;
}
W wide(const S& s) {
  int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
  W r(n, L' ');
  MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), r.data(), n);
  return r;
}
W lower(W s) {
  if (!s.empty()) CharLowerBuffW(s.data(), DWORD(s.size()));
  return s;
}
S trim(S s) {
  auto i = s.find_first_not_of(" \t\r\n");
  return i == S::npos ? "" : s.substr(i, s.find_last_not_of(" \t\r\n") - i + 1);
}
[[noreturn]] void fail(const W& s) { throw std::runtime_error(utf8(s)); }
void ioError(const W& what, const Path& p) {
  DWORD e = GetLastError();
  fail(what + L"\n" + p.wstring() + L"\nWindows 错误 " + to_wstring(e));
}
bool link(const Path& p) {
  DWORD a = GetFileAttributesW(p.c_str());
  return a != INVALID_FILE_ATTRIBUTES &&
         (a & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
}
Bytes read(const Path& path, size_t limit) {
  std::ifstream f(path, std::ios::ate | std::ios::binary);
  auto n = f.tellg();
  if (!f || n < 0 || uint64_t(n) > limit)
    fail(L"文件不可读或大小异常\n" + path.wstring());
  Bytes b(static_cast<size_t>(n));
  f.seekg(0);
  if (n > 0 && !f.read(reinterpret_cast<char*>(b.data()), n))
    fail(L"文件读取不完整\n" + path.wstring());
  return b;
}
S readText(const Path& p, size_t limit) {
  auto b = read(p, limit);
  return S(b.begin(), b.end());
}
void write(const Path& p, const Bytes& b) {
  HANDLE file = CreateFileW(p.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                            FILE_ATTRIBUTE_NORMAL, nullptr);
  if (file == INVALID_HANDLE_VALUE) ioError(L"无法创建文件", p);
  DWORD n = 0;
  bool ok =
      WriteFile(file, b.data(), static_cast<DWORD>(b.size()), &n, nullptr) &&
      n == b.size() && FlushFileBuffers(file);
  CloseHandle(file);
  if (!ok) {
    DeleteFileW(p.c_str());
    fail(L"文件写入不完整\n" + p.wstring());
  }
}
W uniqueId() {
  GUID id{};
  if (FAILED(CoCreateGuid(&id))) fail(L"无法生成备份编号");
  wchar_t text[48]{};
  StringFromGUID2(id, text, 48);
  return W(text + 1, 36);
}
void saveText(const Path& p, const S& s) {
  fs::create_directories(p.parent_path());
  auto tmp = p.parent_path() / (uniqueId() + L".tmp");
  write(tmp, Bytes(s.begin(), s.end()));
  if (!MoveFileExW(tmp.c_str(), p.c_str(),
                   MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
    DeleteFileW(tmp.c_str());
    fail(L"保存工具设置失败\n" + p.wstring());
  }
}
S sha(const Bytes& b) {
  // A resource batch hashes each file repeatedly. Use the Windows 10 shared
  // provider.
  unsigned char digest[32]{};
  auto status =
      BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0,
                 const_cast<PUCHAR>(b.data()), ULONG(b.size()), digest, 32);
  if (status < 0) fail(L"文件校验失败");
  S hex;
  hex.reserve(64);
  const char* digits = "0123456789abcdef";
  for (auto byte : digest) {
    hex += digits[byte >> 4];
    hex += digits[byte & 15];
  }
  return hex;
}
bool running() {
  HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
  if (snap == INVALID_HANDLE_VALUE) return true;
  PROCESSENTRY32W e{};
  e.dwSize = sizeof(e);
  bool active = !Process32FirstW(snap, &e);
  if (!active) do {
      if (!_wcsicmp(e.szExeFile, appName.c_str()) ||
          !_wcsicmp(e.szExeFile, daemonName.c_str())) {
        active = true;
        break;
      }
    } while (Process32NextW(snap, &e));
  CloseHandle(snap);
  return active;
}
void ensureGameClosed() {
  if (running()) fail(L"请先退出 CHUNITHM 和 amdaemon 再修改文件。");
}
}  // namespace chu
