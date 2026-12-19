#include "launcher_window.h"
#include <SDL2/SDL.h>
#include <SDL2/SDL_ttf.h>
#include <algorithm>
#include <fstream>
#include <initializer_list>
#include <stdexcept>
#include <utility>
#include <vector>
#include "core_types.h"
#include "font_selection.h"
#include "last_display.h"
#include "path_list.h"
#include "video_compare_icon.h"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <SDL2/SDL_syswm.h>
#include <windows.h>
#include <commdlg.h>
#undef RELATIVE
#endif

namespace {

constexpr int WINDOW_WIDTH = 860;
constexpr int WINDOW_HEIGHT = 480;
constexpr int MARGIN = 24;
constexpr int GAP = 24;
constexpr int PANEL_TOP = 96;
constexpr int BOTTOM_AREA = 88;
constexpr int BUTTON_HEIGHT = 44;
constexpr int COMPARE_BUTTON_WIDTH = 220;
constexpr int SWAP_BUTTON_WIDTH = 170;
constexpr int CLEAR_SIZE = 28;
constexpr int CLIPBOARD_CHECK_MS = 200;

namespace palette {
const SDL_Color background{22, 24, 28, 255};
const SDL_Color panel{34, 37, 43, 255};
const SDL_Color panel_hover{44, 48, 56, 255};
const SDL_Color border{70, 74, 84, 255};
const SDL_Color left_accent{66, 140, 235, 255};
const SDL_Color right_accent{236, 150, 52, 255};
const SDL_Color text{232, 234, 238, 255};
const SDL_Color text_dim{140, 146, 158, 255};
const SDL_Color button{56, 126, 228, 255};
const SDL_Color button_hover{78, 146, 245, 255};
const SDL_Color button_disabled{52, 55, 62, 255};
const SDL_Color button_secondary{48, 52, 60, 255};
const SDL_Color button_secondary_hover{62, 67, 77, 255};
}  // namespace palette

struct Layout {
  SDL_Rect panels[2];
  SDL_Rect clear_buttons[2];
  SDL_Rect swap_button;
  SDL_Rect compare_button;
};

Layout compute_layout(int width, int height) {
  Layout layout{};
  const int panel_width = (width - 2 * MARGIN - GAP) / 2;
  const int panel_height = std::max(120, height - PANEL_TOP - BOTTOM_AREA);

  layout.panels[0] = {MARGIN, PANEL_TOP, panel_width, panel_height};
  layout.panels[1] = {MARGIN + panel_width + GAP, PANEL_TOP, panel_width, panel_height};

  for (int i = 0; i < 2; ++i) {
    const SDL_Rect& p = layout.panels[i];
    layout.clear_buttons[i] = {p.x + p.w - CLEAR_SIZE - 10, p.y + 10, CLEAR_SIZE, CLEAR_SIZE};
  }

  const int button_y = height - BOTTOM_AREA + (BOTTOM_AREA - BUTTON_HEIGHT) / 2;
  layout.compare_button = {width - MARGIN - COMPARE_BUTTON_WIDTH, button_y, COMPARE_BUTTON_WIDTH, BUTTON_HEIGHT};
  layout.swap_button = {layout.compare_button.x - 16 - SWAP_BUTTON_WIDTH, button_y, SWAP_BUTTON_WIDTH, BUTTON_HEIGHT};
  return layout;
}

bool point_in(const SDL_Rect& r, int x, int y) {
  const SDL_Point p{x, y};
  return SDL_PointInRect(&p, &r) == SDL_TRUE;
}

std::string base_name(const std::string& path) {
  const size_t pos = path.find_last_of("/\\");
  return pos == std::string::npos ? path : path.substr(pos + 1);
}

std::string dir_name(const std::string& path) {
  const size_t pos = path.find_last_of("/\\");
  return pos == std::string::npos ? std::string{} : path.substr(0, pos);
}

// Removes UTF-8 code points from the front until the text fits, keeping the end
// of the string visible (the most informative part of a path or filename).
std::string fit_text_keep_end(TTF_Font* font, const std::string& text, int max_width) {
  int w = 0;
  if (TTF_SizeUTF8(font, text.c_str(), &w, nullptr) == 0 && w <= max_width) {
    return text;
  }
  static const std::string ellipsis = "...";
  size_t start = 0;
  while (start < text.size()) {
    // Advance one code point (skip UTF-8 continuation bytes).
    ++start;
    while (start < text.size() && (static_cast<unsigned char>(text[start]) & 0xC0) == 0x80) {
      ++start;
    }
    const std::string candidate = ellipsis + text.substr(start);
    if (TTF_SizeUTF8(font, candidate.c_str(), &w, nullptr) == 0 && w <= max_width) {
      return candidate;
    }
  }
  return ellipsis;
}

class LauncherWindow {
 public:
  LauncherWindow(const std::string& initial_left, const std::string& initial_right, const std::string& notice) : notice_(notice) {
    files_[0] = initial_left;
    files_[1] = initial_right;

    SDL_SetHint(SDL_HINT_MOUSE_FOCUS_CLICKTHROUGH, "1");
    if (SDL_InitSubSystem(SDL_INIT_VIDEO) != 0) {
      throw std::runtime_error{std::string("SDL init (launcher) - ") + SDL_GetError()};
    }
    if (TTF_Init() != 0) {
      SDL_QuitSubSystem(SDL_INIT_VIDEO);
      throw std::runtime_error{std::string("TTF init (launcher) - ") + TTF_GetError()};
    }

    const int position = SDL_WINDOWPOS_CENTERED_DISPLAY(last_display::get());
    window_ = SDL_CreateWindow("video-compare", position, position, WINDOW_WIDTH, WINDOW_HEIGHT, SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI);
    if (window_ == nullptr) {
      cleanup();
      throw std::runtime_error{std::string("SDL create launcher window - ") + SDL_GetError()};
    }
    SDL_SetWindowMinimumSize(window_, 640, 360);

    SDL_RWops* icon_rw = SDL_RWFromConstMem(VIDEO_COMPARE_ICON_BMP, VIDEO_COMPARE_ICON_BMP_LEN);
    if (icon_rw != nullptr) {
      SDL_Surface* icon = SDL_LoadBMP_RW(icon_rw, 1);
      if (icon != nullptr) {
        SDL_SetWindowIcon(window_, icon);
        SDL_FreeSurface(icon);
      }
    }

    renderer_ = SDL_CreateRenderer(window_, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    if (renderer_ == nullptr) {
      renderer_ = SDL_CreateRenderer(window_, -1, SDL_RENDERER_SOFTWARE);
    }
    if (renderer_ == nullptr) {
      cleanup();
      throw std::runtime_error{std::string("SDL create launcher renderer - ") + SDL_GetError()};
    }

    update_pixel_scale();
    open_fonts();
    clipboard_changed();
  }

  ~LauncherWindow() { cleanup(); }

  LauncherWindow(const LauncherWindow&) = delete;
  LauncherWindow& operator=(const LauncherWindow&) = delete;

  LauncherResult run() {
    LauncherResult result;
    redraw();

    SDL_Event event;
    for (;;) {
      bool done = false;
      const bool has_event = SDL_WaitEventTimeout(&event, CLIPBOARD_CHECK_MS) != 0;
      if (has_event) {
        handle_event(event, result, done);
      }
      // Drain everything already queued before repainting.
      while (!done && SDL_PollEvent(&event) != 0) {
        handle_event(event, result, done);
      }
      if (!done && clipboard_changed()) {
        accept_clipboard(result, done);
      }
      if (done) {
        break;
      }
      if (has_event) {
        redraw();
      }
    }

    last_display::remember(window_);
    result.display_number = last_display::get();
    return result;
  }

 private:
  void cleanup() {
    close_fonts();
    if (renderer_ != nullptr) {
      SDL_DestroyRenderer(renderer_);
      renderer_ = nullptr;
    }
    if (window_ != nullptr) {
      SDL_DestroyWindow(window_);
      window_ = nullptr;
    }
    if (TTF_WasInit() != 0) {
      TTF_Quit();
    }
    SDL_QuitSubSystem(SDL_INIT_VIDEO);
  }

  void update_pixel_scale() {
    int window_w = 0;
    int output_w = 0;
    SDL_GetWindowSize(window_, &window_w, nullptr);
    SDL_GetRendererOutputSize(renderer_, &output_w, nullptr);
    scale_ = (window_w > 0 && output_w > 0) ? static_cast<float>(output_w) / static_cast<float>(window_w) : 1.0F;
  }

  void open_fonts() {
    const FontSelection selection{};
    const auto size = [this](int pt) { return std::max(8, static_cast<int>(pt * scale_ + 0.5F)); };
    title_font_ = open_ui_font_at_size(selection, EmbeddedFont::SourceCodePro, size(22), "launcher title text");
    body_font_ = open_ui_font_at_size(selection, EmbeddedFont::SourceCodePro, size(17), "launcher body text");
    small_font_ = open_ui_font_at_size(selection, EmbeddedFont::SourceCodePro, size(13), "launcher small text");
    // Sarasa covers CJK and many other scripts; used for file names that
    // Source Code Pro cannot render.
    body_font_wide_ = open_ui_font_at_size(selection, EmbeddedFont::Sarasa, size(17), "launcher body text");
    small_font_wide_ = open_ui_font_at_size(selection, EmbeddedFont::Sarasa, size(13), "launcher small text");
  }

  TTF_Font* font_for(TTF_Font* primary, TTF_Font* wide, const std::string& text) const { return font_supports_utf8_text(primary, text) ? primary : wide; }

  Layout layout() const {
    int w = 0;
    int h = 0;
    SDL_GetWindowSize(window_, &w, &h);
    return compute_layout(w, h);
  }

  bool both_selected() const { return !files_[0].empty() && !files_[1].empty(); }

  void handle_event(const SDL_Event& event, LauncherResult& result, bool& done) {
    switch (event.type) {
      case SDL_QUIT:
        done = true;
        break;
      case SDL_KEYDOWN:
        if (event.key.keysym.sym == SDLK_ESCAPE) {
          done = true;
        } else if ((event.key.keysym.sym == SDLK_RETURN || event.key.keysym.sym == SDLK_KP_ENTER) && both_selected()) {
          accept(result, done);
        } else if (event.key.keysym.sym == SDLK_v && (event.key.keysym.mod & (KMOD_CTRL | KMOD_GUI)) != 0) {
          accept_clipboard(result, done);
        } else if (event.key.keysym.sym == SDLK_s) {
          std::swap(files_[0], files_[1]);
        }
        break;
      case SDL_CLIPBOARDUPDATE:
        clipboard_event_ = true;
        break;
      case SDL_MOUSEMOTION:
        mouse_x_ = event.motion.x;
        mouse_y_ = event.motion.y;
        break;
      case SDL_WINDOWEVENT:
        if (event.window.event == SDL_WINDOWEVENT_LEAVE) {
          mouse_x_ = mouse_y_ = -1;
        } else if (event.window.event == SDL_WINDOWEVENT_SIZE_CHANGED) {
          const float old_scale = scale_;
          update_pixel_scale();
          if (old_scale != scale_) {
            close_fonts();
            open_fonts();
          }
        }
        break;
      case SDL_MOUSEBUTTONUP:
        if (event.button.button == SDL_BUTTON_LEFT) {
          handle_click(event.button.x, event.button.y, result, done);
        }
        break;
      case SDL_DROPBEGIN:
        dropped_.clear();
        break;
      case SDL_DROPFILE:
        if (event.drop.file != nullptr) {
          dropped_.emplace_back(event.drop.file);
          SDL_free(event.drop.file);
        }
        break;
      case SDL_DROPCOMPLETE:
        // Dropping videos that leave both slots filled (two at once, or one
        // after the other) starts the comparison right away.
        if (apply_drop() && both_selected()) {
          accept(result, done);
        }
        break;
      default:
        break;
    }
  }

  // True once after something is copied while this window is open. What was
  // copied before does not count: acting on it would start the same comparison
  // again each time one is closed.
  bool clipboard_changed() {
#ifdef _WIN32
    // SDL only reports changes when its window gets the focus, but the paths
    // are copied in another program.
    const DWORD sequence = GetClipboardSequenceNumber();
    const bool changed = sequence != clipboard_sequence_;
    clipboard_sequence_ = sequence;
#else
    const bool changed = clipboard_event_;
#endif
    clipboard_event_ = false;
    return changed;
  }

  // Starts the comparison if the clipboard holds exactly two paths of existing
  // videos; anything else is ignored.
  void accept_clipboard(LauncherResult& result, bool& done) {
    char* text = SDL_GetClipboardText();
    if (text == nullptr) {
      return;
    }
    const std::vector<std::string> paths = path_list::parse(text);
    SDL_free(text);
    if (paths.size() != 2 || !std::all_of(paths.begin(), paths.end(), [](const std::string& path) { return path_list::has_media_extension(path) && file_exists(path); })) {
      return;
    }

    files_[0] = paths[0];
    files_[1] = paths[1];
    // The paths are copied in another program: come to the front, so that the
    // comparison does not open behind it.
    SDL_SetHint(SDL_HINT_FORCE_RAISEWINDOW, "1");
    if ((SDL_GetWindowFlags(window_) & SDL_WINDOW_MINIMIZED) != 0) {
      SDL_RestoreWindow(window_);
    }
    SDL_RaiseWindow(window_);
    accept(result, done);
  }

  void close_fonts() {
    for (TTF_Font** font : {&title_font_, &body_font_, &small_font_, &body_font_wide_, &small_font_wide_}) {
      if (*font != nullptr) {
        TTF_CloseFont(*font);
        *font = nullptr;
      }
    }
  }

  void accept(LauncherResult& result, bool& done) {
    result.accepted = true;
    result.left = files_[0];
    result.right = files_[1];
    done = true;
  }

  void handle_click(int x, int y, LauncherResult& result, bool& done) {
    const Layout l = layout();
    for (int i = 0; i < 2; ++i) {
      if (!files_[i].empty() && point_in(l.clear_buttons[i], x, y)) {
        files_[i].clear();
        return;
      }
    }
    for (int i = 0; i < 2; ++i) {
      if (point_in(l.panels[i], x, y)) {
        const std::string chosen = open_file_dialog(i);
        if (!chosen.empty()) {
          files_[i] = chosen;
        }
        return;
      }
    }
    if (point_in(l.swap_button, x, y)) {
      std::swap(files_[0], files_[1]);
    } else if (point_in(l.compare_button, x, y) && both_selected()) {
      accept(result, done);
    }
  }

  // Returns true if any file was dropped.
  bool apply_drop() {
    std::vector<std::string> files;
    files.swap(dropped_);
    if (files.empty()) {
      return false;
    }

    if (files.size() >= 2) {
      files_[0] = files[0];
      files_[1] = files[1];
    } else {
      // A single file goes to the slot under the cursor (left or right half).
      int global_x = 0;
      int global_y = 0;
      int window_x = 0;
      int window_y = 0;
      int window_w = 0;
      SDL_GetGlobalMouseState(&global_x, &global_y);
      SDL_GetWindowPosition(window_, &window_x, &window_y);
      SDL_GetWindowSize(window_, &window_w, nullptr);
      const int local_x = global_x - window_x;
      files_[local_x < window_w / 2 ? 0 : 1] = files[0];
    }
    SDL_RaiseWindow(window_);
    return true;
  }

#ifdef _WIN32
  static std::wstring utf8_to_wide(const std::string& s) {
    if (s.empty()) {
      return {};
    }
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
    std::wstring w(static_cast<size_t>(std::max(0, n)), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, &w[0], n);
    if (!w.empty() && w.back() == L'\0') {
      w.pop_back();
    }
    return w;
  }

  static std::string wide_to_utf8(const wchar_t* w) {
    const int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
    std::string s(static_cast<size_t>(std::max(0, n)), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w, -1, &s[0], n, nullptr, nullptr);
    if (!s.empty() && s.back() == '\0') {
      s.pop_back();
    }
    return s;
  }

  std::string open_file_dialog(int slot) {
    static const wchar_t filter[] =
        L"Videos e im\u00e1genes\0*.mp4;*.mkv;*.mov;*.avi;*.webm;*.m4v;*.ts;*.mts;*.m2ts;*.mxf;*.wmv;*.flv;*.mpg;*.mpeg;*.vob;*.3gp;*.y4m;*.ivf;*.264;*.265;*.h264;*.h265;*.hevc;*.av1;*.png;*.jpg;*.jpeg;*.bmp;*.tif;*.tiff;*.webp;*.exr\0"
        L"Todos los archivos\0*.*\0";

    std::vector<wchar_t> buffer(32768, L'\0');

    // Start in the folder of the clicked slot's file, or the other slot's file.
    const std::string& reference = !files_[slot].empty() ? files_[slot] : files_[1 - slot];
    const std::wstring initial_dir = utf8_to_wide(dir_name(reference));
    const std::wstring title = slot == 0 ? L"Elegir video izquierdo" : L"Elegir video derecho";

    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    SDL_SysWMinfo wm_info;
    SDL_VERSION(&wm_info.version);
    if (SDL_GetWindowWMInfo(window_, &wm_info) == SDL_TRUE) {
      ofn.hwndOwner = wm_info.info.win.window;
    }
    ofn.lpstrFilter = filter;
    ofn.nFilterIndex = 1;
    ofn.lpstrFile = buffer.data();
    ofn.nMaxFile = static_cast<DWORD>(buffer.size());
    ofn.lpstrInitialDir = initial_dir.empty() ? nullptr : initial_dir.c_str();
    ofn.lpstrTitle = title.c_str();
    ofn.Flags = OFN_EXPLORER | OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_HIDEREADONLY;

    if (GetOpenFileNameW(&ofn) == 0) {
      return {};
    }
    return wide_to_utf8(buffer.data());
  }

  static bool file_exists(const std::string& path) {
    const DWORD attributes = GetFileAttributesW(utf8_to_wide(path).c_str());
    return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0;
  }
#else
  std::string open_file_dialog(int) { return {}; }

  static bool file_exists(const std::string& path) { return std::ifstream(path).good(); }
#endif

  // --- drawing -------------------------------------------------------------

  SDL_Rect px(const SDL_Rect& r) const {
    return {static_cast<int>(r.x * scale_), static_cast<int>(r.y * scale_), static_cast<int>(r.w * scale_), static_cast<int>(r.h * scale_)};
  }

  void set_color(const SDL_Color& c) { SDL_SetRenderDrawColor(renderer_, c.r, c.g, c.b, c.a); }

  void fill(const SDL_Rect& r, const SDL_Color& c) {
    set_color(c);
    const SDL_Rect p = px(r);
    SDL_RenderFillRect(renderer_, &p);
  }

  void outline(const SDL_Rect& r, const SDL_Color& c, int thickness) {
    set_color(c);
    SDL_Rect p = px(r);
    const int t = std::max(1, static_cast<int>(thickness * scale_ + 0.5F));
    for (int i = 0; i < t; ++i) {
      SDL_RenderDrawRect(renderer_, &p);
      p.x += 1;
      p.y += 1;
      p.w -= 2;
      p.h -= 2;
    }
  }

  enum class Align { Left, Center, Right };

  // x/y/max_width are in window coordinates; returns the text height in window coordinates.
  int text(TTF_Font* font, const std::string& s, const SDL_Color& color, int x, int y, Align align, int max_width = 0) {
    if (s.empty() || font == nullptr) {
      return 0;
    }
    const std::string shown = max_width > 0 ? fit_text_keep_end(font, s, static_cast<int>(max_width * scale_)) : s;
    SDL_Surface* surface = TTF_RenderUTF8_Blended(font, shown.c_str(), color);
    if (surface == nullptr) {
      return 0;
    }
    SDL_Texture* texture = SDL_CreateTextureFromSurface(renderer_, surface);
    SDL_Rect dst{static_cast<int>(x * scale_), static_cast<int>(y * scale_), surface->w, surface->h};
    if (align == Align::Center) {
      dst.x -= surface->w / 2;
    } else if (align == Align::Right) {
      dst.x -= surface->w;
    }
    const int height = static_cast<int>(surface->h / scale_);
    SDL_FreeSurface(surface);
    if (texture != nullptr) {
      SDL_RenderCopy(renderer_, texture, nullptr, &dst);
      SDL_DestroyTexture(texture);
    }
    return height;
  }

  void draw_button(const SDL_Rect& r, const std::string& label, bool enabled, bool primary) {
    const bool hover = enabled && point_in(r, mouse_x_, mouse_y_);
    SDL_Color bg;
    if (!enabled) {
      bg = palette::button_disabled;
    } else if (primary) {
      bg = hover ? palette::button_hover : palette::button;
    } else {
      bg = hover ? palette::button_secondary_hover : palette::button_secondary;
    }
    fill(r, bg);
    if (!primary) {
      outline(r, palette::border, 1);
    }
    int th = 0;
    TTF_SizeUTF8(body_font_, label.c_str(), nullptr, &th);
    const int text_h = static_cast<int>(th / scale_);
    text(body_font_, label, enabled ? palette::text : palette::text_dim, r.x + r.w / 2, r.y + (r.h - text_h) / 2, Align::Center);
  }

  void draw_panel(const Layout& l, int i) {
    const SDL_Rect& r = l.panels[i];
    const bool filled = !files_[i].empty();
    const bool hover = point_in(r, mouse_x_, mouse_y_);
    const SDL_Color& accent = i == 0 ? palette::left_accent : palette::right_accent;

    fill(r, hover ? palette::panel_hover : palette::panel);
    outline(r, filled ? accent : (hover ? palette::text_dim : palette::border), filled ? 2 : 1);
    fill({r.x, r.y, r.w, 4}, accent);

    const int inner_x = r.x + 20;
    const int inner_w = r.w - 40;
    text(small_font_, i == 0 ? "IZQUIERDO" : "DERECHO", accent, inner_x, r.y + 16, Align::Left);

    const int center_x = r.x + r.w / 2;
    const int center_y = r.y + r.h / 2;

    if (!filled) {
      text(title_font_, "+", palette::text_dim, center_x, center_y - 52, Align::Center);
#ifdef _WIN32
      text(body_font_, "Haz click para elegir", palette::text, center_x, center_y - 8, Align::Center, inner_w);
      text(body_font_, "o arrastra un video aquí", palette::text_dim, center_x, center_y + 18, Align::Center, inner_w);
#else
      text(body_font_, "Arrastra un video aquí", palette::text, center_x, center_y - 8, Align::Center, inner_w);
#endif
      return;
    }

    const std::string name = base_name(files_[i]);
    const std::string folder = dir_name(files_[i]);
    TTF_Font* name_font = font_for(body_font_, body_font_wide_, name);
    TTF_Font* folder_font = font_for(small_font_, small_font_wide_, folder);

    text(name_font, name, palette::text, center_x, center_y - 22, Align::Center, inner_w);
    text(folder_font, folder, palette::text_dim, center_x, center_y + 8, Align::Center, inner_w);
#ifdef _WIN32
    text(small_font_, "click o arrastra para cambiar", palette::text_dim, center_x, r.y + r.h - 34, Align::Center, inner_w);
#else
    text(small_font_, "arrastra otro para cambiar", palette::text_dim, center_x, r.y + r.h - 34, Align::Center, inner_w);
#endif

    // Clear ("x") button.
    const SDL_Rect& c = l.clear_buttons[i];
    const bool clear_hover = point_in(c, mouse_x_, mouse_y_);
    if (clear_hover) {
      fill(c, palette::button_secondary_hover);
    }
    int th = 0;
    TTF_SizeUTF8(body_font_, "x", nullptr, &th);
    text(body_font_, "x", clear_hover ? palette::text : palette::text_dim, c.x + c.w / 2, c.y + (c.h - static_cast<int>(th / scale_)) / 2, Align::Center);
  }

  void redraw() {
    int w = 0;
    int h = 0;
    SDL_GetWindowSize(window_, &w, &h);
    const Layout l = compute_layout(w, h);

    set_color(palette::background);
    SDL_RenderClear(renderer_);

    text(title_font_, "Elige los dos videos a comparar", palette::text, MARGIN, 22, Align::Left, w - 2 * MARGIN);
    const bool has_notice = !notice_.empty();
    text(small_font_, has_notice ? notice_ : "Arrastra dos videos, o copia sus dos rutas, y la comparación empieza sola.", has_notice ? palette::text : palette::text_dim, MARGIN, 58, Align::Left, w - 2 * MARGIN);

    draw_panel(l, 0);
    draw_panel(l, 1);

    const int hint_y = l.compare_button.y + (BUTTON_HEIGHT - 16) / 2;
    text(small_font_, "Enter: comparar   S: intercambiar   Esc: salir", palette::text_dim, MARGIN, hint_y, Align::Left, l.swap_button.x - MARGIN - 16);

    draw_button(l.swap_button, "Intercambiar", !files_[0].empty() || !files_[1].empty(), false);
    draw_button(l.compare_button, "Comparar", both_selected(), true);

    SDL_RenderPresent(renderer_);
  }

  SDL_Window* window_{nullptr};
  SDL_Renderer* renderer_{nullptr};
  TTF_Font* title_font_{nullptr};
  TTF_Font* body_font_{nullptr};
  TTF_Font* small_font_{nullptr};
  TTF_Font* body_font_wide_{nullptr};
  TTF_Font* small_font_wide_{nullptr};
  float scale_{1.0F};

  std::string notice_;
  std::string files_[2];
  std::vector<std::string> dropped_;
  int mouse_x_{-1};
  int mouse_y_{-1};
  bool clipboard_event_{false};
#ifdef _WIN32
  DWORD clipboard_sequence_{0};
#endif
};

}  // namespace

LauncherResult run_launcher_window(const std::string& initial_left, const std::string& initial_right, const std::string& notice) {
  LauncherWindow window{initial_left, initial_right, notice};
  return window.run();
}
