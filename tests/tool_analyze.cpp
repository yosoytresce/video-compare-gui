// Prints what the difference analyzer finds in two videos. Not part of the
// automatic tests: make tests/tool_analyze.exe && tests/tool_analyze.exe a b
#include <algorithm>
#include <chrono>
#include <cstdio>
#include "difference_analyzer.h"
extern "C" {
#include <libavutil/log.h>
}

int main(int argc, char** argv) {
  using namespace difference_analyzer;
  if (argc < 3) {
    std::fprintf(stderr, "usage: tool_analyze left right [scores]\n");
    return 2;
  }
  av_log_set_level(AV_LOG_ERROR);

  const auto start = std::chrono::steady_clock::now();
  Analyzer analyzer(argv[1], argv[2], true, 0.0);
  analyzer.wait();

  Alignment alignment;
  analyzer.consume_alignment(alignment);
  const Snapshot state = analyzer.snapshot();
  const char* const methods[] = {"none", "audio", "image"};
  std::printf("found=%d method=%s offset=%.3f samples=%zu failed=%d %s\n", alignment.found, methods[static_cast<int>(alignment.method)], alignment.offset, state.sample_count, state.phase == Phase::Failed, state.error.c_str());

  std::vector<double> times;
  std::vector<float> scores;
  analyzer.copy_samples(times, scores);
  if (argc > 3) {
    for (size_t i = 0; i < times.size(); ++i) {
      std::printf("%.2f:%.1f ", times[i], scores[i]);
    }
    std::printf("\n");
  }
  std::vector<float> sorted = scores;
  std::sort(sorted.begin(), sorted.end());
  if (!sorted.empty()) {
    std::printf("score median=%.1f p95=%.1f max=%.1f\n", sorted[sorted.size() / 2], sorted[sorted.size() * 95 / 100], sorted.back());
  }
  const char* const names[] = {"low", "medium", "high"};
  for (int i = 0; i < 3; ++i) {
    std::printf("  %-6s", names[i]);
    for (const Range& range : analyzer.ranges(static_cast<Sensitivity>(i))) {
      std::printf(" [%.1f-%.1f]", range.start, range.end);
    }
    std::printf("\n");
  }
  std::printf("%.1f s\n", std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count());
  return 0;
}
