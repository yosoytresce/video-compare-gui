#include "file_replace.h"
#include <stdexcept>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#endif

namespace file_replace {

static size_t name_start(const std::string& path) {
#ifdef _WIN32
  const size_t separator = path.find_last_of("/\\");
#else
  const size_t separator = path.find_last_of('/');
#endif
  return separator == std::string::npos ? 0 : separator + 1;
}

// Position of the extension's dot, or the end of the path without one.
static size_t extension_start(const std::string& path) {
  const size_t dot = path.find_last_of('.');
  return dot == std::string::npos || dot <= name_start(path) ? path.size() : dot;
}

std::string target_path(const std::string& source, const std::string& replaced) {
  return replaced.substr(0, extension_start(replaced)) + source.substr(extension_start(source));
}

#ifdef _WIN32

static std::wstring to_wide(const std::string& text) {
  const int n = MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, nullptr, 0);
  std::wstring wide(static_cast<size_t>(n > 0 ? n : 1), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, &wide[0], n);
  wide.resize(wide.size() - 1);
  return wide;
}

// The shell only uses the recycle bin for complete paths.
static std::wstring full_path(const std::string& path) {
  const std::wstring wide = to_wide(path);
  const DWORD size = GetFullPathNameW(wide.c_str(), 0, nullptr, nullptr);
  std::wstring full(size, L'\0');
  full.resize(size == 0 ? 0 : GetFullPathNameW(wide.c_str(), size, &full[0], nullptr));
  return full;
}

static bool exists(const std::wstring& path) {
  return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES;
}

static bool is_file(const std::wstring& path) {
  const DWORD attributes = GetFileAttributesW(path.c_str());
  return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

static bool file_information(const std::wstring& path, BY_HANDLE_FILE_INFORMATION& information) {
  const HANDLE file = CreateFileW(path.c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
  if (file == INVALID_HANDLE_VALUE) {
    return false;
  }
  const bool ok = GetFileInformationByHandle(file, &information) != 0;
  CloseHandle(file);
  return ok;
}

// Also true for two spellings of one path, and for hard links.
static bool same_file(const std::wstring& a, const std::wstring& b) {
  BY_HANDLE_FILE_INFORMATION x;
  BY_HANDLE_FILE_INFORMATION y;
  return file_information(a, x) && file_information(b, y) && x.dwVolumeSerialNumber == y.dwVolumeSerialNumber && x.nFileIndexHigh == y.nFileIndexHigh && x.nFileIndexLow == y.nFileIndexLow;
}

static bool shell_operation(const UINT operation, std::wstring from, std::wstring to, const FILEOP_FLAGS flags) {
  // The shell takes lists of paths, ended by an empty one.
  from.push_back(L'\0');
  to.push_back(L'\0');
  SHFILEOPSTRUCTW parameters{};
  parameters.wFunc = operation;
  parameters.pFrom = from.c_str();
  parameters.pTo = operation == FO_DELETE ? nullptr : to.c_str();
  parameters.fFlags = flags;
  return SHFileOperationW(&parameters) == 0 && parameters.fAnyOperationsAborted == 0;
}

static bool move_file(const std::wstring& from, const std::wstring& to) {
  if (MoveFileExW(from.c_str(), to.c_str(), 0) != 0) {
    return true;
  }
  // To another drive it has to be copied: let Windows show its progress.
  return GetLastError() == ERROR_NOT_SAME_DEVICE && shell_operation(FO_MOVE, from, to, FOF_NOCONFIRMATION | FOF_NO_CONNECTED_ELEMENTS) && !exists(from) && is_file(to);
}

bool can_replace(const std::string& source, const std::string& replaced) {
  const std::wstring from = full_path(source);
  const std::wstring old = full_path(replaced);
  return is_file(from) && is_file(old) && !same_file(from, old);
}

bool recycle(const std::string& path) {
  const std::wstring full = full_path(path);
  // Windows asks first if the drive has no recycle bin.
  return shell_operation(FO_DELETE, full, {}, FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_WANTNUKEWARNING | FOF_NO_CONNECTED_ELEMENTS) && !exists(full);
}

std::string replace(const std::string& source, const std::string& replaced, const Discard& discard) {
  if (!can_replace(source, replaced)) {
    throw std::runtime_error("No se puede reemplazar: falta alguno de los dos videos o son el mismo archivo.");
  }
  const std::string target = target_path(source, replaced);
  const std::wstring from = full_path(source);
  const std::wstring old = full_path(replaced);
  const std::wstring to = full_path(target);

  const bool already_there = same_file(from, to);
  if (!already_there && exists(to) && !same_file(old, to)) {
    throw std::runtime_error("No se reemplazó nada: ya existe otro archivo llamado\n" + target);
  }

  // Bring the source next to the replaced file first: that is the slow step and
  // the likeliest to fail, and until it is done nothing is discarded.
  std::wstring staged = from;
  if (!already_there) {
    for (int i = 0; i == 0 || exists(staged); ++i) {
      staged = to + L".reemplazo" + std::to_wstring(i);
    }
    if (!move_file(from, staged)) {
      throw std::runtime_error("No se reemplazó nada: no se pudo mover\n" + source);
    }
  }
  if (!discard(replaced)) {
    if (!already_there && !move_file(staged, from)) {
      throw std::runtime_error("No se pudo enviar a la papelera\n" + replaced + "\n\nEl otro video quedó en esa misma carpeta, con un nombre terminado en \".reemplazo\".");
    }
    throw std::runtime_error("No se reemplazó nada: no se pudo enviar a la papelera\n" + replaced);
  }
  if (!already_there && !move_file(staged, to)) {
    throw std::runtime_error("El video anterior está en la papelera, pero el nuevo no se pudo renombrar a\n" + target + "\n\nQuedó en esa misma carpeta, con un nombre terminado en \".reemplazo\".");
  }
  return target;
}

#else

bool can_replace(const std::string&, const std::string&) {
  return false;
}

bool recycle(const std::string&) {
  return false;
}

std::string replace(const std::string&, const std::string&, const Discard&) {
  throw std::runtime_error("Reemplazar videos solo funciona en Windows.");
}

#endif

}  // namespace file_replace
