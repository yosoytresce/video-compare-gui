#include "last_display.h"
#include <fstream>
#include <string>

namespace last_display {

static std::string file_path() {
  char* pref_path = SDL_GetPrefPath("Pixop", "video-compare");
  if (pref_path == nullptr) {
    return {};
  }
  const std::string path = std::string(pref_path) + "last_display";
  SDL_free(pref_path);
  return path;
}

void remember(SDL_Window* window) {
  // Windows parks minimized windows outside of the desktop.
  if (window == nullptr || (SDL_GetWindowFlags(window) & SDL_WINDOW_MINIMIZED) != 0) {
    return;
  }
  SDL_Rect bounds;
  const int index = SDL_GetWindowDisplayIndex(window);
  if (index < 0 || SDL_GetDisplayBounds(index, &bounds) != 0) {
    return;
  }
  std::ofstream file(file_path().c_str());
  file << bounds.x + bounds.w / 2 << ' ' << bounds.y + bounds.h / 2 << '\n';
}

int get() {
  std::ifstream file(file_path().c_str());
  SDL_Point center;
  if (!(file >> center.x >> center.y)) {
    return 0;
  }
  for (int i = 0; i < SDL_GetNumVideoDisplays(); i++) {
    SDL_Rect bounds;
    if (SDL_GetDisplayBounds(i, &bounds) == 0 && SDL_PointInRect(&center, &bounds)) {
      return i;
    }
  }
  return 0;
}

}  // namespace last_display
