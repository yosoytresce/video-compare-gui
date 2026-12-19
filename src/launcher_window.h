#pragma once
#include <string>

// Result of the start-up window shown when video-compare is launched without
// two input files (e.g. by double-clicking the executable).
struct LauncherResult {
  bool accepted{false};
  std::string left;
  std::string right;
  // SDL display the window was on when it closed.
  int display_number{0};
};

// Opens a small window with a left and a right slot. Each slot can be filled
// by clicking it (native file dialog on Windows) or by dragging a video file
// onto it. Dropping two files at once fills both slots. Copying the paths
// of two videos to the clipboard while it is open also picks them. Returns when
// the user presses "Comparar"/Enter (accepted = true) or closes the window/Esc.
//
// initial_left / initial_right pre-fill the slots (may be empty). notice is
// shown in place of the hint at the top, unless it is empty.
[[nodiscard]] LauncherResult run_launcher_window(const std::string& initial_left, const std::string& initial_right, const std::string& notice);
