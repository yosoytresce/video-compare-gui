#pragma once
#include <cstdint>

// Decides which of two videos is the better one from their properties alone.
// Zero or negative values are unknown and decide nothing.
struct VideoQuality {
  int64_t pixels{0};
  int64_t file_size{0};
  int64_t bit_rate{0};
  double frame_rate{0.0};
  int bit_depth{0};
  bool hdr{false};
};

struct QualityVerdict {
  // Positive if the first video is better, negative if the second one is.
  int winner{0};
  // The winner's advantage, in Spanish for the user interface.
  const char* reason{""};
};

// Ignores differences that do not matter, such as 1080 and 1088 lines.
inline int compare_quality_value(const double a, const double b) {
  if (a <= 0 || b <= 0) {
    return 0;
  }
  return a > b * 1.02 ? 1 : (b > a * 1.02 ? -1 : 0);
}

inline QualityVerdict compare_quality(const VideoQuality& a, const VideoQuality& b) {
  // At the same resolution the larger file wins, whatever its codec.
  const QualityVerdict steps[] = {
      {compare_quality_value(static_cast<double>(a.pixels), static_cast<double>(b.pixels)), "más resolución"},
      {compare_quality_value(static_cast<double>(a.file_size), static_cast<double>(b.file_size)), "más peso"},
      {static_cast<int>(a.hdr) - static_cast<int>(b.hdr), "HDR"},
      {compare_quality_value(a.bit_depth, b.bit_depth), "más color"},
      {compare_quality_value(a.frame_rate, b.frame_rate), "más cuadros"},
      {compare_quality_value(static_cast<double>(a.bit_rate), static_cast<double>(b.bit_rate)), "más bitrate"},
  };
  for (const QualityVerdict& step : steps) {
    if (step.winner != 0) {
      return step;
    }
  }
  return {};
}
