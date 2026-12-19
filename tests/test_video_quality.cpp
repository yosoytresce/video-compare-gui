#include <cstdio>
#include <string>
#include "video_quality.h"

static int failures = 0;

// Checks the verdict in both orders.
static void expect(const char* label, const VideoQuality& a, const VideoQuality& b, const int winner, const std::string& reason) {
  const QualityVerdict one = compare_quality(a, b);
  const QualityVerdict two = compare_quality(b, a);
  const bool ok = one.winner == winner && two.winner == -winner && one.reason == reason && two.reason == reason;
  std::printf("%s %s\n", ok ? "PASS" : "FAIL", label);
  failures += ok ? 0 : 1;
}

int main() {
  const int64_t hd = 1280 * 720;
  const int64_t full_hd = 1920 * 1080;
  // pixels, file size, bit rate, frame rate, bit depth, HDR
  expect("same resolution, larger file", {full_hd, 900, 5, 30, 8, false}, {full_hd, 500, 5, 30, 8, false}, 1, "más peso");
  expect("size beats fps, color and bit rate", {full_hd, 900, 5, 30, 8, false}, {full_hd, 500, 9, 60, 10, true}, 1, "más peso");
  expect("resolution beats size", {full_hd, 500, 5, 30, 8, false}, {hd, 900, 9, 60, 8, false}, 1, "más resolución");
  expect("1080 and 1088 lines are the same", {1920 * 1088, 500, 5, 30, 8, false}, {full_hd, 900, 5, 30, 8, false}, -1, "más peso");
  expect("vertical is the same resolution", {1080 * 1920, 900, 5, 30, 8, false}, {full_hd, 500, 5, 30, 8, false}, 1, "más peso");
  expect("same size, HDR", {full_hd, 500, 5, 30, 10, true}, {full_hd, 500, 5, 30, 10, false}, 1, "HDR");
  expect("same size, bit depth", {full_hd, 500, 5, 30, 10, false}, {full_hd, 500, 5, 60, 8, false}, 1, "más color");
  expect("same size, frame rate", {full_hd, 500, 5, 60, 8, false}, {full_hd, 500, 5, 30, 8, false}, 1, "más cuadros");
  expect("unknown size, bit rate", {full_hd, -1, 9, 30, 8, false}, {full_hd, 500, 5, 30, 8, false}, 1, "más bitrate");
  expect("equal", {full_hd, 500, 5, 30, 8, false}, {full_hd, 500, 5, 29.97, 8, false}, 0, "");
  return failures == 0 ? 0 : 1;
}
