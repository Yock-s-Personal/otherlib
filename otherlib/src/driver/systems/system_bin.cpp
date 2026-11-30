/**
 * \file driver/systems/system_bin.cpp
 **/
#include "driver/systems/system_bin.hpp"

#include <filesystem>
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

  bool move_to_system_bin(const filepath& file) {
    std::error_code ec;
    const filepath whole = std::filesystem::absolute(file, ec);
    if (ec || !std::filesystem::exists(whole, ec)) {
      return false;
    }

#ifdef OTHER_ENVIRONMENT_WINDOWS
    /// the list of what goes ends in two nulls, and the path is written the system's way
    std::wstring from = filepath{ whole }.make_preferred().wstring();
    from.push_back(L'\0');
    SHFILEOPSTRUCTW operation = {};
    operation.wFunc = FO_DELETE;
    operation.pFrom = from.c_str();
    operation.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_NOERRORUI | FOF_SILENT;
    const int failed = SHFileOperationW(&operation);
    if (failed != 0 || operation.fAnyOperationsAborted) {
      CORE_LOG_WARN("'{}' was not taken to the system's bin (code {}).", whole.generic_string(), failed);
      return false;
    }
    return !std::filesystem::exists(whole, ec);
#else
    CORE_LOG_WARN("'{}' was not taken away: this system's bin is not known to the engine.", whole.generic_string());
    return false;
#endif
  }

}  // namespace other
