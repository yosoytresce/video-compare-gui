#pragma once
#include <atomic>
#include <cstddef>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

// Background search for the moments where two videos show different content.
//
// 1. Finds the time offset between the files, from their audio when possible
//    and from the pictures otherwise.
// 2. Samples both videos a few times per second, reduces the pictures to the
//    same small size and scores how much they differ, so that resolution,
//    bit rate, codec and frame rate do not matter.
//
// All times are seconds on the left video's timeline, which starts at zero on
// the first video frame (like the player's own time stamps).
namespace difference_analyzer {

enum class Sensitivity { Low, Medium, High };

struct Range {
  double start{0.0};
  double end{0.0};
};

enum class AlignmentMethod { None, Audio, Image };

struct Alignment {
  bool found{false};  // false: no reliable match, offset is zero
  AlignmentMethod method{AlignmentMethod::None};
  double offset{0.0};  // right time minus left time of the same content
};

struct OffsetEstimate {
  bool found{false};
  double offset{0.0};
  double score{0.0};
};

// Best lag between two feature sequences with "rate" values per second: the
// result is the time in "right" minus the time in "left" of the same content.
OffsetEstimate estimate_offset(const std::vector<float>& left, const std::vector<float>& right, double rate);

// Turns the per-sample scores into time ranges. Values that are usual for this
// pair of videos (general quality loss) are not reported.
std::vector<Range> find_ranges(const std::vector<double>& times, const std::vector<float>& scores, double sample_interval, Sensitivity sensitivity);

enum class Phase { Aligning, Comparing, Finished, Failed };

struct Snapshot {
  Phase phase{Phase::Aligning};
  float progress{0.0F};  // of the comparison, 0..1
  size_t sample_count{0};
  std::string error;
};

class Analyzer {
 public:
  // With find_offset == false, "offset" is used as it is.
  Analyzer(std::string left_file, std::string right_file, bool find_offset, double offset);
  ~Analyzer();

  Analyzer(const Analyzer&) = delete;
  Analyzer& operator=(const Analyzer&) = delete;

  Snapshot snapshot() const;
  std::vector<Range> ranges(Sensitivity sensitivity) const;

  // True once, when the search for the offset has ended.
  bool consume_alignment(Alignment& alignment);

  // For tests and diagnostics.
  void wait();
  void copy_samples(std::vector<double>& times, std::vector<float>& scores) const;

 private:
  void run();

  const std::string left_file_;
  const std::string right_file_;
  const bool find_offset_;
  const double initial_offset_;

  mutable std::mutex mutex_;
  Snapshot state_;
  Alignment alignment_;
  bool alignment_pending_{false};
  std::vector<double> times_;
  std::vector<float> scores_;

  std::atomic_bool cancelled_{false};
  std::thread thread_;
};

}  // namespace difference_analyzer
