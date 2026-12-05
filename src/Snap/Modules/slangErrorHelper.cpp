#include "slangErrorHelper.hpp"
#include <cstring>
#include <sstream>
#include <string>
#include <unordered_map>

const std::unordered_map<SlangResult, std::string> SlangResultToStringMap = {
    {SLANG_OK, "SLANG_OK"},                                 // NOLINT
    {SLANG_FAIL, "SLANG_FAIL"},                             // NOLINT
    {SLANG_E_NOT_IMPLEMENTED, "SLANG_E_NOT_IMPLEMENTED"},   // NOLINT
    {SLANG_E_OUT_OF_MEMORY, "SLANG_E_OUT_OF_MEMORY"},       // NOLINT
    {SLANG_E_INVALID_ARG, "SLANG_E_INVALID_ARG"},           // NOLINT
    {SLANG_E_BUFFER_TOO_SMALL, "SLANG_E_BUFFER_TOO_SMALL"}, // NOLINT
    {SLANG_E_NOT_FOUND, "SLANG_E_NOT_FOUND"},               // NOLINT
};

auto SlangError::IsError(const SlangResult result) -> bool { return SLANG_FAILED(result); }

// NOLINTNEXTLINE
auto SlangError::Create(SlangResult result, ErrorLevel level) -> Error {
  if (SLANG_SUCCEEDED(result)) {
    return Success();
  }

  auto len = strlen(slang::getLastInternalErrorMessage());
  if (len > 0) {
    return Error::Create(slang::getLastInternalErrorMessage(), static_cast<ErrorCode>(result), level + 1);
  }

  /*
  Severity | Facility | Code
  ---------|----------|-----
  31       |    30-16 | 15-0

  Severity - 1 fail, 0 is success - as SlangResult is signed 32 bits, means
  negative number indicates failure. Facility is where the error originated
  from. Code is the code specific to the facility.

  Result codes have the following styles,
  1) SLANG_name
  2) SLANG_s_f_name
  3) SLANG_s_name

  where s is S for success, E for error
  f is the short version of the facility name

  Style 1 is reserved for SLANG_OK and SLANG_FAIL as they are so commonly used.

  It is acceptable to expand 'f' to a longer name to differentiate a name or
  drop if unique without it. ie for a facility 'DRIVER' it might make sense to
  have an error of the form SLANG_E_DRIVER_OUT_OF_MEMORY
  */

  // Check if the result is in the predefined map
  auto errStrIterator = SlangResultToStringMap.find(result);
  if (errStrIterator != SlangResultToStringMap.end()) {
    return Error::Create(errStrIterator->second, static_cast<ErrorCode>(result), level + 1);
  }

  auto errorBit = (static_cast<ErrorLevel>(result) >> 31U) & 0x1U; // NOLINT
  auto facilityBits = SLANG_GET_RESULT_FACILITY(result);           // NOLINT
  auto codeBits = SLANG_GET_RESULT_CODE(result);                   // NOLINT

  std::ostringstream oss;
  oss << "SlangResult Error - Severity: " << (errorBit == 1U ? "Error" : "Success") << ", Facility: " << facilityBits << ", Code: " << codeBits;
  return Error::Create(oss.str(), static_cast<ErrorCode>(result), level + 1);
}

auto SlangError::Create(Slang::ComPtr<slang::IBlob> &diagnosticsBlob, ErrorLevel level) -> Error {
  if (diagnosticsBlob.readRef() == nullptr) {
    return Success();
  }

  // NOLINTNEXTLINE
  return Error::Create((const char *)diagnosticsBlob->getBufferPointer(), -1, level + 1);
}