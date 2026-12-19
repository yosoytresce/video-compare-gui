#pragma once
#include <SDL2/SDL.h>

// Remembers on which monitor the program was last used, also between runs.
// The position on the desktop is stored instead of SDL's display number,
// which can change when monitors are plugged in or out. SDL's video subsystem
// must be running. Failures are ignored: the first display is used then.
namespace last_display {

// Stores the monitor the window is on. Does nothing while it is minimized.
void remember(SDL_Window* window);

// SDL's number for the stored monitor, or 0 if there is none or it is gone.
int get();

}  // namespace last_display
