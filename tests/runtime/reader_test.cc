#include "runtime/contract.h"
#include <filesystem>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>
#include <array>
#include <stdexcept>
using namespace chu::runtime;
namespace fs = std::filesystem;
using Data = std::array<unsigned char, bytes>;
void check(bool ok, const char* what) {
  if (!ok) throw std::runtime_error(what);
}
Data fixture(int delta = 0) {
  std::ostringstream out;
  auto put = [&](auto n) {
    out.write(reinterpret_cast<const char*>(&n), sizeof(n));
  };
  auto str = [&](std::string text) {
    put(unsigned(text.size()));
    out << text;
  };
  put(41);
  for (int i = 0; i < 41; i++) {
    put(i);
    str("ID_" + std::to_string(i + 100).substr(1));
    char label[12]{};
    sprintf_s(label, "%.1f", (i - 20) / 10.);
    str(i == 20 ? "0" : label);
    put((i - 20 + delta) / 10.);
    for (int j = 0; j < 5; ++j) put(int(i == 20));
    put(i * 10);
    put(1);
  }
  auto raw = out.str();
  check(raw.size() == bytes, "fixture length");
  Data result;
  memcpy(result.data(), raw.data(), bytes);
  return result;
}
Data load(const fs::path& path, bool crt, unsigned step) {
  Data got{};
  if (crt) {
    FILE* f = nullptr;
    check(!_wfopen_s(&f, path.c_str(), L"rb"), "fopen");
    for (unsigned i = 0; i < bytes; i += step) {
      auto amount = std::min(step, bytes - i);
      check(fread(got.data() + i, 1, amount, f) == amount, "fread");
    }
    fclose(f);
  } else {
    auto f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                         OPEN_EXISTING, 0, nullptr);
    check(f != INVALID_HANDLE_VALUE, "CreateFile");
    for (unsigned i = 0; i < bytes; i += step) {
      DWORD n = 0, amount = std::min(step, bytes - i);
      check(ReadFile(f, got.data() + i, amount, &n, nullptr) && n == amount,
            "ReadFile");
    }
    CloseHandle(f);
  }
  return got;
}
int main(int argc, char** argv) {
  try {
    check(argc == 2, "case");
    std::string mode = argv[1];
    if (mode == "cross") {
      HANDLE handle = OpenFileMappingW(FILE_MAP_WRITE, FALSE, channel);
      check(handle != nullptr, "missing x64 process");
      auto* session = static_cast<Session*>(
          MapViewOfFile(handle, FILE_MAP_WRITE, 0, 0, sizeof(Session)));
      check(session && session->version == protocol &&
                session->options.delta[Play] == 30 &&
                session->options.delta[Judge] == -30,
            "x64 settings");
      wchar_t name[MAX_PATH]{};
      check(GetModuleFileNameW(nullptr, name, MAX_PATH) &&
                !_wcsicmp(name, session->executable),
            "game binding");
      auto bin = fs::path(name).parent_path();
      check(LoadLibraryW((bin / L"OptionReaderTest.dll").c_str()) &&
                session->connected == 1,
            "reader startup");
      for (unsigned i = 0; i < TrackCount; ++i) {
        auto table = bin.parent_path() / L"data" / L"db" / modules[i].table;
        check(load(table, i == 0, 83) == fixture(session->options.delta[i]),
              "cross-architecture value");
      }
      return 0;
    }
    HANDLE h = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE,
                                  0, sizeof(Session), channel);
    check(h && GetLastError() != ERROR_ALREADY_EXISTS, "test session");
    auto* s = static_cast<Session*>(
        MapViewOfFile(h, FILE_MAP_WRITE, 0, 0, sizeof(Session)));
    check(s && GetModuleFileNameW(nullptr, s->executable, MAX_PATH),
          "session mapping");
    s->version = protocol;
    auto exe = fs::path(s->executable);
    auto db = exe.parent_path().parent_path() / L"data" / L"db";
    fs::create_directories(db);
    const bool enabled = mode == "enabled";
    s->options.delta[0] = mode == "invalid" ? maxDeltaTenths + 1 : 10;
    s->options.delta[1] = -10;
    if (mode == "disabled") s->options = {};
    if (mode == "wrong-root") s->executable[0] = '!';
    std::array<fs::path, 3> paths{db / modules[0].table, db / modules[1].table,
                                  db / "OtherTable.bin"};
    Data original = fixture();
    if (mode == "unknown") original[20] ^= 1;
    for (unsigned i = 0; i < paths.size(); ++i) {
      std::ofstream(paths[i], std::ios::binary | std::ios::trunc)
          .write(reinterpret_cast<const char*>(original.data()), bytes);
      auto f = CreateFileW(paths[i].c_str(), GENERIC_READ, FILE_SHARE_READ,
                           nullptr, OPEN_EXISTING, 0, nullptr);
      BY_HANDLE_FILE_INFORMATION info{};
      check(GetFileInformationByHandle(f, &info) != 0, "identity");
      if (i < 2)
        s->ids[i] = {info.dwVolumeSerialNumber, info.nFileIndexHigh,
                     info.nFileIndexLow};
      CloseHandle(f);
    }
    auto lib =
        LoadLibraryW((exe.parent_path() / L"OptionReaderTest.dll").c_str());
    check(lib != nullptr, "reader DLL");
    check(s->connected == (enabled             ? 1
                           : mode == "unknown" ? -1
                                               : 0),
          "load state");
    for (bool crt : {true, false})
      for (unsigned i = 0; i < 3; ++i) {
        auto expected =
            (enabled && i < 2) ? fixture(s->options.delta[i]) : original;
        for (unsigned step : {2318u, 128u, 7u, 1u}) {
          check(load(paths[i], crt, step) == expected,
                crt ? "CRT read mismatch" : "Windows read mismatch");
        }
        if (i < 2 && enabled)
          check(s->observed[i] == -1 && s->tail[i] == 511, "all 41 fields");
      }
    check(!s->fault, "runtime fault");
    printf("x86 %s: whole and split resources, isolation OK\n", mode.c_str());
    return 0;
  } catch (const std::exception& ex) {
    fprintf(stderr, "%s\n", ex.what());
    return 1;
  }
}
