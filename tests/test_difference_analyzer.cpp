#include <cmath>
#include <cstdio>
#include <random>
#include <vector>
#include "difference_analyzer.h"

static int failures = 0;

static void expect(const char* label, const bool ok) {
  std::printf("%s %s\n", ok ? "PASS" : "FAIL", label);
  failures += ok ? 0 : 1;
}

int main() {
  using difference_analyzer::estimate_offset;
  using difference_analyzer::find_ranges;
  using difference_analyzer::Sensitivity;

  constexpr double rate = 50.0;
  std::mt19937 random(7);
  std::normal_distribution<float> noise(0.0F, 1.0F);

  // 60 seconds of content; the right side lacks the first three seconds.
  std::vector<float> left(3000);
  for (float& value : left) {
    value = noise(random);
  }
  std::vector<float> right(left.begin() + 150, left.end());
  for (float& value : right) {
    value = value * 0.5F + noise(random) * 0.1F;
  }
  std::vector<float> unrelated(3000);
  for (float& value : unrelated) {
    value = noise(random);
  }

  const auto cut = estimate_offset(left, right, rate);
  expect("content missing on the right gives a negative offset", cut.found && std::abs(cut.offset + 3.0) < 0.03);
  const auto lead = estimate_offset(right, left, rate);
  expect("extra content on the right gives a positive offset", lead.found && std::abs(lead.offset - 3.0) < 0.03);
  const auto same = estimate_offset(left, left, rate);
  expect("identical content has no offset", same.found && std::abs(same.offset) < 0.03);
  expect("unrelated content has no match", !estimate_offset(left, unrelated, rate).found);
  expect("empty input has no match", !estimate_offset({}, {}, rate).found);

  // General quality loss everywhere and a real change from 10 to 12 seconds.
  std::vector<double> times;
  std::vector<float> scores;
  std::vector<float> clean;
  for (int i = 0; i < 200; ++i) {
    times.push_back(i * 0.2);
    clean.push_back(3.0F + 0.5F * static_cast<float>(i % 3));
    scores.push_back(i >= 50 && i < 60 ? 80.0F : clean.back());
  }
  for (const Sensitivity sensitivity : {Sensitivity::Low, Sensitivity::Medium, Sensitivity::High}) {
    expect("quality loss alone is not a difference", find_ranges(times, clean, 0.2, sensitivity).empty());
    const auto ranges = find_ranges(times, scores, 0.2, sensitivity);
    expect("the changed part is one range", ranges.size() == 1 && std::abs(ranges[0].start - 10.0) < 0.25 && std::abs(ranges[0].end - 12.0) < 0.25);
  }
  expect("no samples give no ranges", find_ranges({}, {}, 0.2, Sensitivity::Medium).empty());

  return failures == 0 ? 0 : 1;
}
