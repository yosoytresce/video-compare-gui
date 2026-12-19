#pragma once
#include <functional>
#include <string>

// Replaces one file with another: the source is moved to the folder of the
// replaced file and takes its name. Paths are UTF-8.
namespace file_replace {

// Where the source ends up: the folder and name of the replaced file, with the
// extension of the source (an .mkv must not become an .mp4 just by its name).
std::string target_path(const std::string& source, const std::string& replaced);

// Both are existing, different files, and replacing is supported here.
bool can_replace(const std::string& source, const std::string& replaced);

// Gets rid of the replaced file. Returns false if that failed or was cancelled.
using Discard = std::function<bool(const std::string&)>;

// Sends a file to the recycle bin.
bool recycle(const std::string& path);

// Returns the final path. Throws std::runtime_error, with both files left where
// they were, if something fails or the user cancels.
std::string replace(const std::string& source, const std::string& replaced, const Discard& discard = recycle);

}  // namespace file_replace
