#pragma once

#include "error.hpp"
#include "slang/slang-com-ptr.h"
#include "slang/slang.h"

struct SlangError : Error {
  // NOLINTNEXTLINE
  static auto Create(SlangResult result, ErrorLevel level = 0) -> Error;

  static auto Create(Slang::ComPtr<slang::IBlob> &diagnosticsBlob, ErrorLevel level = 0) -> Error;

  static auto IsError(SlangResult result) -> bool;

  template <typename T> static auto Create(SlangResult result, Slang::ComPtr<slang::IBlob> diagnosticsBlob, T *output = nullptr) -> Error {
    if (diagnosticsBlob != nullptr && diagnosticsBlob.readRef() != nullptr) {
      return Create(diagnosticsBlob);
    }
    if (IsError(result)) {
      return Create(result, 1);
    }
    if (output == nullptr) {
      return Error::Create("Output pointer is null", -1, 1);
    }
    return Success();
  }
};