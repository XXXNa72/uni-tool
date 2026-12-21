// Native CHUNITHM MATE 2.50 resource reader. This component runs only inside
// the selected game. The manager never opens a game process for writing.
#include "runtime/contract.h"
#include <io.h>
#include <cstdio>
#include <cerrno>
#include <cwchar>

namespace {
using namespace chu::runtime;
static_assert(sizeof(void*) == 4);
Session* session;
Options options;
FileId ids[TrackCount];
Table tables[TrackCount];
HANDLE originals[TrackCount];
decltype(&::fread) downstreamCrt;
decltype(&::ReadFile) downstreamWin;
volatile LONG seen[TrackCount][slots];
struct Errors {
  DWORD win = GetLastError();
  int crt = errno;
  ~Errors() {
    errno = crt;
    SetLastError(win);
  }
};
bool loadTables(wchar_t* path) {
  wchar_t* end = wcsrchr(path, L'\\');
  if (!end) return false;
  *end = 0;
  end = wcsrchr(path, L'\\');
  if (!end || _wcsicmp(end + 1, L"bin")) return false;
  end[1] = 0;
  for (unsigned i = 0; i < TrackCount; ++i) {
    wchar_t filename[MAX_PATH]{};
    if (wcslen(path) + wcslen(modules[i].table) + 9 >= MAX_PATH) return false;
    if (swprintf_s(filename, L"%lsdata\\db\\%ls", path, modules[i].table) < 0)
      return false;
    HANDLE f = CreateFileW(
        filename, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    originals[i] = f;
    BY_HANDLE_FILE_INFORMATION inf{};
    DWORD got = 0;
    if (!GetFileInformationByHandle(f, &inf) ||
        (inf.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) ||
        !ids[i].matches(inf) ||
        !ReadFile(f, tables[i].original, bytes, &got, nullptr) ||
        got != bytes || !tables[i].decode(options.delta[i]))
      return false;
  }
  return ids[0].volume != ids[1].volume || ids[0].high != ids[1].high ||
         ids[0].low != ids[1].low;
}
void closeTables() {
  for (HANDLE& f : originals)
    if (f) {
      CloseHandle(f);
      f = nullptr;
    }
}
int target(HANDLE f) {
  if (!f || f == INVALID_HANDLE_VALUE || GetFileType(f) != FILE_TYPE_DISK)
    return -1;
  LARGE_INTEGER size;
  if (!GetFileSizeEx(f, &size) || size.QuadPart != bytes) return -1;
  BY_HANDLE_FILE_INFORMATION inf{};
  if (!GetFileInformationByHandle(f, &inf)) return -1;
  for (unsigned i = 0; i < TrackCount; ++i)
    if (options.delta[i] && ids[i].matches(inf)) return int(i);
  return -1;
}
void complete(int which, void* buf, unsigned count, long long end) {
  if (end < count || end > bytes || !count) return;
  const unsigned pos = unsigned(end) - count;
  auto& table = tables[which];
  if (!table.apply(static_cast<unsigned char*>(buf), pos, count)) {
    InterlockedOr(&session->fault, 1L << which);
    return;
  }
  for (int i = 0; i < slots; ++i) {
    unsigned start = table.positions[i];
    if (start >= unsigned(end)) break;
    if (start + 8 <= pos) continue;
    unsigned lo = pos > start ? pos - start : 0,
             hi = unsigned(end) < start + 8 ? unsigned(end) - start : 8;
    const LONG mask = LONG((1u << hi) - (1u << lo));
    auto previous = InterlockedOr(&seen[which][i], mask);
    if ((previous | mask) == 255) {
      volatile LONG* bank =
          i < 32 ? &session->observed[which] : &session->tail[which];
      InterlockedOr(bank, LONG(1u << (i % 32)));
    }
  }
}
size_t __cdecl readOptionStream(void* data, size_t size, size_t count,
                                FILE* stream) {
  const size_t n = downstreamCrt(data, size, count, stream);
  if (!size || !n || n > bytes / size) return n;
  Errors preserve;
  int fd = _fileno(stream);
  if (fd < 0) return n;
  int which = target(reinterpret_cast<HANDLE>(_get_osfhandle(fd)));
  if (which >= 0) complete(which, data, unsigned(n * size), _ftelli64(stream));
  return n;
}
BOOL WINAPI readOptionFile(HANDLE f, LPVOID data, DWORD size, LPDWORD count,
                           LPOVERLAPPED async) {
  const BOOL ok = downstreamWin(f, data, size, count, async);
  if (!ok || async || !count || !*count || *count > bytes) return ok;
  Errors preserve;
  int which = target(f);
  LARGE_INTEGER pos{};
  if (which >= 0 && SetFilePointerEx(f, {}, &pos, FILE_CURRENT))
    complete(which, data, *count, pos.QuadPart);
  return ok;
}

// Limit the reader to the two synchronous input calls in the MATE main module.
// No code bytes, system libraries, controller plug-ins or other processes are
// changed.
bool bindOptionReaders() {
  auto* game = reinterpret_cast<BYTE*>(GetModuleHandleW(nullptr));
  auto* dos = reinterpret_cast<IMAGE_DOS_HEADER*>(game);
  auto* nt = reinterpret_cast<IMAGE_NT_HEADERS32*>(game + dos->e_lfanew);
#ifndef CHU_READER_TEST
  if (nt->FileHeader.TimeDateStamp != 0x6A0A7162 ||
      nt->OptionalHeader.SizeOfImage != 0x1E9E000)
    return false;
#endif
  auto& imports =
      nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
  if (!imports.VirtualAddress) return false;
  auto* descriptor =
      reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR*>(game + imports.VirtualAddress);
  ULONG_PTR* crt = nullptr;
  ULONG_PTR* win = nullptr;
  for (; descriptor->Name; ++descriptor) {
    const auto* library =
        reinterpret_cast<const char*>(game + descriptor->Name);
    const bool stdio =
        _stricmp(library, "api-ms-win-crt-stdio-l1-1-0.dll") == 0;
    const bool kernel = _stricmp(library, "kernel32.dll") == 0;
    if ((!stdio && !kernel) || !descriptor->OriginalFirstThunk) continue;
    auto* names = reinterpret_cast<IMAGE_THUNK_DATA32*>(
        game + descriptor->OriginalFirstThunk);
    auto* calls =
        reinterpret_cast<IMAGE_THUNK_DATA32*>(game + descriptor->FirstThunk);
    for (; names->u1.AddressOfData; ++names, ++calls) {
      if (IMAGE_SNAP_BY_ORDINAL32(names->u1.Ordinal)) continue;
      auto* entry = reinterpret_cast<IMAGE_IMPORT_BY_NAME*>(
          game + names->u1.AddressOfData);
      if (stdio && !strcmp(entry->Name, "fread")) crt = &calls->u1.Function;
      if (kernel && !strcmp(entry->Name, "ReadFile")) win = &calls->u1.Function;
    }
  }
  if (!crt || !win || !*crt || !*win) return false;
  downstreamCrt = reinterpret_cast<decltype(downstreamCrt)>(*crt);
  downstreamWin = reinterpret_cast<decltype(downstreamWin)>(*win);
  DWORD oldCrt, oldWin, ignored;
  if (!VirtualProtect(crt, sizeof(*crt), PAGE_READWRITE, &oldCrt)) return false;
  if (!VirtualProtect(win, sizeof(*win), PAGE_READWRITE, &oldWin)) {
    VirtualProtect(crt, sizeof(*crt), oldCrt, &ignored);
    return false;
  }
  *crt = reinterpret_cast<ULONG_PTR>(&readOptionStream);
  *win = reinterpret_cast<ULONG_PTR>(&readOptionFile);
  VirtualProtect(win, sizeof(*win), oldWin, &ignored);
  VirtualProtect(crt, sizeof(*crt), oldCrt, &ignored);
  return true;
}
void initialize(HMODULE module) {
  wchar_t exe[MAX_PATH]{};
  auto len = GetModuleFileNameW(nullptr, exe, MAX_PATH);
  if (!len || len >= MAX_PATH) return;
  wchar_t* name = wcsrchr(exe, L'\\');
#ifdef CHU_READER_TEST
  if (!name || _wcsicmp(name + 1, L"OptionProbe.exe")) return;
#else
  if (!name || _wcsicmp(name + 1, L"chusanApp.exe")) return;
#endif
  HANDLE h = OpenFileMappingW(FILE_MAP_WRITE, FALSE, channel);
  if (!h) return;
  session = static_cast<Session*>(
      MapViewOfFile(h, FILE_MAP_WRITE, 0, 0, sizeof(Session)));
  CloseHandle(h);
  if (!session) return;
  options = session->options;
  std::memcpy(ids, session->ids, sizeof(ids));
  if (session->version != protocol || !options.valid() || !options.active() ||
      session->executable[MAX_PATH - 1] || _wcsicmp(session->executable, exe)) {
    UnmapViewOfFile(session);
    session = nullptr;
    return;
  }
  HMODULE pinned = nullptr;
  if (!loadTables(exe) ||
      !GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                              GET_MODULE_HANDLE_EX_FLAG_PIN,
                          reinterpret_cast<LPCWSTR>(module), &pinned) ||
      !bindOptionReaders()) {
    closeTables();
    InterlockedExchange(&session->connected, -1);
    return;
  }
  closeTables();
  InterlockedExchange(&session->connected, 1);
}
}  // namespace

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID) {
  if (reason == DLL_PROCESS_ATTACH) initialize(instance);
  return TRUE;
}
