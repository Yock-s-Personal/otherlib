/**
 * \file services/system_shell.cpp
 **/
#include "services/system_shell.hpp"

#include <filesystem>
#include <format>
#include <string>

#include "core/logger.hpp"

#ifdef OTHER_ENVIRONMENT_WINDOWS
  #ifndef NOMINMAX
    #define NOMINMAX
  #endif
  #include <shellapi.h>
  #include <windows.h>
#endif

namespace other {
  namespace {

    /// the path whole and written the system's way. none when nothing is there
    opt<filepath> there(const filepath& path) {
      std::error_code ec;
      filepath whole = std::filesystem::absolute(path, ec);
      if (ec || !std::filesystem::exists(whole, ec)) {
        return std::nullopt;
      }
      return whole.make_preferred();
    }

  }  // namespace

  bool show_in_file_explorer(const filepath& path) {
    const opt<filepath> whole = there(path);
    if (!whole.has_value()) {
      return false;
    }

#ifdef OTHER_ENVIRONMENT_WINDOWS
    std::error_code ec;
    if (std::filesystem::is_directory(*whole, ec)) {
      /// what the call answers is more than 32 when it did what was asked
      return reinterpret_cast<intptr_t>(ShellExecuteW(nullptr, L"open", whole->c_str(), nullptr, nullptr, SW_SHOWNORMAL)) > 32;
    }
    const std::wstring picked = std::format(L"/select,\"{}\"", whole->wstring());
    return reinterpret_cast<intptr_t>(ShellExecuteW(nullptr, L"open", L"explorer.exe", picked.c_str(), nullptr, SW_SHOWNORMAL)) > 32;
#else
    CORE_LOG_WARN("'{}' was not shown: this system's file explorer is not known to the engine.", whole->generic_string());
    return false;
#endif
  }

  bool open_with_system(const filepath& path) {
    const opt<filepath> whole = there(path);
    if (!whole.has_value()) {
      return false;
    }

#ifdef OTHER_ENVIRONMENT_WINDOWS
    return reinterpret_cast<intptr_t>(ShellExecuteW(nullptr, L"open", whole->c_str(), nullptr, nullptr, SW_SHOWNORMAL)) > 32;
#else
    CORE_LOG_WARN("'{}' was not opened: how this system opens a file is not known to the engine.", whole->generic_string());
    return false;
#endif
  }

}  // namespace other
