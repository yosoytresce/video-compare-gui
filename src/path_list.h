#pragma once
#include <algorithm>
#include <cctype>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

namespace path_list {

// Splits text such as the one from "Copy as path" in Windows into paths: one
// per line, or several quoted ones on the same line. Quotes are optional when
// the path is alone on its line.
inline std::vector<std::string> parse(const std::string& text) {
  std::vector<std::string> paths;
  const auto add = [&paths](std::string path) {
    const auto is_space = [](const char c) { return std::isspace(static_cast<unsigned char>(c)) != 0; };
    path.erase(path.begin(), std::find_if_not(path.begin(), path.end(), is_space));
    path.erase(std::find_if_not(path.rbegin(), path.rend(), is_space).base(), path.end());
    if (!path.empty()) {
      paths.push_back(std::move(path));
    }
  };

  std::string current;
  for (const char c : text) {
    if (c == '"') {
      add(std::move(current));
      current.clear();
    } else if (c == '\n' || c == '\r') {
      add(std::move(current));
      current.clear();
    } else {
      current += c;
    }
  }
  add(std::move(current));
  return paths;
}

inline bool has_media_extension(const std::string& path) {
  static const char* const extensions[] = {"mp4", "mkv", "mov", "avi",  "webm", "m4v", "ts",   "mts",  "m2ts", "mxf", "wmv", "flv", "mpg", "mpeg", "vob", "3gp", "y4m",
                                           "ivf", "264", "265", "h264", "h265", "hevc", "av1", "png", "jpg",  "jpeg", "bmp", "tif", "tiff", "webp", "exr"};
  const size_t dot = path.find_last_of("./\\");
  if (dot == std::string::npos || path[dot] != '.') {
    return false;
  }
  std::string extension = path.substr(dot + 1);
  std::transform(extension.begin(), extension.end(), extension.begin(), [](const unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return std::find(std::begin(extensions), std::end(extensions), extension) != std::end(extensions);
}

}  // namespace path_list
