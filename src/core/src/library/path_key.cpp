#include "library/path_key.h"

#include <filesystem>

#ifdef _WIN32
#include <windows.h>
#endif

namespace nope::music {

#ifdef _WIN32

namespace {

std::wstring Utf8ToWide(const std::string& value) {
  if (value.empty()) {
    return std::wstring();
  }
  const int length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS,
                                         value.c_str(), -1, nullptr, 0);
  if (length <= 0) {
    return std::wstring();
  }
  std::wstring result(static_cast<std::size_t>(length - 1), L'\0');
  if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.c_str(), -1,
                          result.data(), length) <= 0) {
    return std::wstring();
  }
  return result;
}

std::string WideToUtf8(const std::wstring& value) {
  if (value.empty()) {
    return std::string();
  }
  const int length = WideCharToMultiByte(CP_UTF8, 0, value.c_str(), -1, nullptr,
                                         0, nullptr, nullptr);
  if (length <= 0) {
    return std::string();
  }
  std::string result(static_cast<std::size_t>(length - 1), '\0');
  if (WideCharToMultiByte(CP_UTF8, 0, value.c_str(), -1, result.data(), length,
                          nullptr, nullptr) <= 0) {
    return std::string();
  }
  return result;
}

}  // namespace

std::string NormalizePathKey(const std::string& utf8_path) {
  std::wstring wide = Utf8ToWide(utf8_path);
  if (wide.empty()) {
    return std::string();
  }

  const DWORD required = GetFullPathNameW(wide.c_str(), 0, nullptr, nullptr);
  if (required == 0) {
    return std::string();
  }
  std::wstring absolute(required, L'\0');
  const DWORD written =
      GetFullPathNameW(wide.c_str(), required, absolute.data(), nullptr);
  if (written == 0 || written >= required) {
    return std::string();
  }
  absolute.resize(written);

  for (wchar_t& character : absolute) {
    if (character == L'\\') {
      character = L'/';
    }
  }

  const int mapped = LCMapStringEx(LOCALE_NAME_INVARIANT, LCMAP_LOWERCASE,
                                   absolute.c_str(), static_cast<int>(absolute.size()),
                                   absolute.data(), static_cast<int>(absolute.size()),
                                   nullptr, nullptr, 0);
  if (mapped > 0) {
    absolute.resize(static_cast<std::size_t>(mapped));
  }

  return WideToUtf8(absolute);
}

#else

std::string NormalizePathKey(const std::string& utf8_path) {
  if (utf8_path.empty()) {
    return std::string();
  }
  std::error_code error;
  const std::filesystem::path absolute =
      std::filesystem::absolute(std::filesystem::path(utf8_path), error);
  if (error) {
    return std::string();
  }
  return absolute.lexically_normal().generic_string();
}

#endif

}  // namespace nope::music
