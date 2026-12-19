#include <cstdio>
#include <string>
#include <vector>
#include "path_list.h"

static int failures = 0;

static void expect(const char* label, const bool ok) {
  std::printf("%s %s\n", ok ? "PASS" : "FAIL", label);
  failures += ok ? 0 : 1;
}

int main() {
  using path_list::has_media_extension;
  using path_list::parse;

  const std::vector<std::string> two{"G:\\Nueva carpeta\\video.mp4", "G:\\Descargas\\video.mp4"};
  expect("quoted lines", parse("\"G:\\Nueva carpeta\\video.mp4\"\r\n\"G:\\Descargas\\video.mp4\"") == two);
  expect("trailing line break", parse("\"G:\\Nueva carpeta\\video.mp4\"\n\"G:\\Descargas\\video.mp4\"\n\n") == two);
  expect("without quotes", parse("  G:\\Nueva carpeta\\video.mp4 \r\nG:\\Descargas\\video.mp4") == two);
  expect("quoted on one line", parse("\"G:\\Nueva carpeta\\video.mp4\" \"G:\\Descargas\\video.mp4\"") == two);
  expect("one path", parse("\"G:\\a.mp4\"").size() == 1);
  expect("three paths", parse("a.mp4\nb.mp4\nc.mp4").size() == 3);
  expect("empty text", parse(" \r\n\"\"").empty());

  expect("upper case extension", has_media_extension("G:\\A.MP4"));
  expect("other extension", !has_media_extension("G:\\a.txt"));
  expect("no extension", !has_media_extension("G:\\a.mp4\\b"));
  return failures == 0 ? 0 : 1;
}
