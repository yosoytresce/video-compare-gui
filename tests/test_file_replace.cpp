#include <cstdio>
#include <stdexcept>
#include <string>
#include "file_replace.h"
#ifdef _WIN32
#include <windows.h>
#endif

static int failures = 0;

static void expect(const char* label, const bool ok) {
  std::printf("%s %s\n", ok ? "PASS" : "FAIL", label);
  failures += ok ? 0 : 1;
}

#ifdef _WIN32
static std::wstring wide(const std::string& text) {
  wchar_t buffer[1024];
  MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, buffer, 1024);
  return buffer;
}

static void write(const std::string& path, const std::string& content) {
  std::FILE* file = _wfopen(wide(path).c_str(), L"wb");
  std::fwrite(content.data(), 1, content.size(), file);
  std::fclose(file);
}

// Content of the file, or "-" if there is none.
static std::string read(const std::string& path) {
  std::FILE* file = _wfopen(wide(path).c_str(), L"rb");
  if (file == nullptr) {
    return "-";
  }
  char buffer[64];
  const size_t size = std::fread(buffer, 1, sizeof(buffer), file);
  std::fclose(file);
  return std::string(buffer, size);
}

static bool erase(const std::string& path) {
  return DeleteFileW(wide(path).c_str()) != 0;
}

static bool throws(const std::string& source, const std::string& replaced, const file_replace::Discard& discard) {
  try {
    file_replace::replace(source, replaced, discard);
    return false;
  } catch (const std::runtime_error&) {
    return true;
  }
}

static void test_files() {
  wchar_t temp[MAX_PATH];
  GetTempPathW(MAX_PATH, temp);
  const std::wstring root = std::wstring(temp) + L"vc_replace_" + std::to_wstring(GetCurrentProcessId());
  char utf8[1024];
  WideCharToMultiByte(CP_UTF8, 0, root.c_str(), -1, utf8, 1024, nullptr, nullptr);
  const std::string one = std::string(utf8) + "\\uno ñ\\";
  const std::string two = std::string(utf8) + "\\dos\\";
  CreateDirectoryW(root.c_str(), nullptr);
  CreateDirectoryW(wide(one).c_str(), nullptr);
  CreateDirectoryW(wide(two).c_str(), nullptr);

  const std::string source = one + "vídeo nuevo.mp4";
  const std::string old = two + "película.mp4";
  const auto reset = [&] {
    write(source, "new");
    write(old, "old");
  };
  const auto untouched = [&] { return read(source) == "new" && read(old) == "old"; };

  reset();
  expect("can replace", file_replace::can_replace(source, old));
  expect("not itself", !file_replace::can_replace(source, one + ".\\VÍDEO NUEVO.mp4"));
  expect("not a missing file", !file_replace::can_replace(source, two + "x.mp4"));
  expect("not a folder", !file_replace::can_replace(source, two));
  expect("not a url", !file_replace::can_replace(source, "https://example.com/a.mp4"));

  std::string seen;
  expect("returns the final path", file_replace::replace(source, old, [&](const std::string& path) {
                                     seen = read(path);
                                     return erase(path);
                                   }) == old);
  expect("discards the old file", seen == "old");
  expect("moved and renamed", read(old) == "new" && read(source) == "-");

  reset();
  expect("cancelled discard throws", throws(source, old, [](const std::string&) { return false; }));
  expect("cancelled discard restores both", untouched());

  const HANDLE in_use = CreateFileW(wide(source).c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
  bool discarded = false;
  expect("source in use throws", throws(source, old, [&](const std::string&) { return discarded = true; }));
  CloseHandle(in_use);
  expect("source in use discards nothing", !discarded && untouched());

  const std::string mkv = one + "b.mkv";
  const std::string third = two + "película.mkv";
  write(mkv, "mkv");
  write(third, "third");
  expect("a third file is in the way", throws(mkv, old, erase));
  expect("the third file is kept", read(third) == "third" && read(mkv) == "mkv" && read(old) == "old");
  erase(third);
  expect("keeps its own extension", file_replace::replace(mkv, old, erase) == third && read(third) == "mkv" && read(old) == "-" && read(mkv) == "-");

  write(old, "old");
  expect("same name in the same folder", file_replace::replace(third, old, erase) == third && read(third) == "mkv" && read(old) == "-");

  for (const std::string& path : {source, old, mkv, third}) {
    erase(path);
  }
  RemoveDirectoryW(wide(one).c_str());
  RemoveDirectoryW(wide(two).c_str());
  expect("no temporary files left", RemoveDirectoryW(root.c_str()) != 0);
}
#endif

int main() {
  using file_replace::target_path;
  expect("same extension", target_path("a/new.mp4", "b/old.mp4") == "b/old.mp4");
  expect("other extension", target_path("a/new.mkv", "b/old.mp4") == "b/old.mkv");
  expect("dots in the name", target_path("new.mkv", "b.c/old.v1.mp4") == "b.c/old.v1.mkv");
  expect("dot only in the folder", target_path("a.b/new", "b.c/old") == "b.c/old");
#ifdef _WIN32
  expect("backslashes", target_path("G:\\a.b\\new", "G:\\c.d\\old.mp4") == "G:\\c.d\\old");
  test_files();
#endif
  return failures == 0 ? 0 : 1;
}
