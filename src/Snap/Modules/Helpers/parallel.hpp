#pragma once

#include <algorithm>
#include <cstddef>
#include <execution>
#include <numeric>
#include <type_traits>
#include <utility>
#include <vector>

namespace Utils {

template <typename F> void ParallelFor(size_t count, F &&func) {
  std::vector<size_t> indices(count);
  std::ranges::iota(indices, 0);

  std::for_each(std::execution::par, indices.begin(), indices.end(), std::forward<F>(func));
}

template <typename T, typename F>
  requires(std::same_as<std::invoke_result_t<F &, T &>, void>)
void ParallelFor(std::vector<T> &data, F &&func) {
  std::vector<size_t> indices(data.size());
  std::ranges::iota(indices, 0);

  std::for_each(std::execution::par, indices.begin(), indices.end(), [&](const size_t index) -> void { std::forward<F>(func)(data.at(index)); });
}

template <typename F>
  requires(std::same_as<std::invoke_result_t<F &, size_t>, Error>)
auto ParallelFor(size_t count, F &&func) -> Error {
  std::vector<size_t> indices(count);
  std::ranges::iota(indices, 0);

  std::atomic<bool> hasError{false};
  auto error = Error::Success();

  std::for_each(std::execution::par, indices.begin(), indices.end(), [&](const auto &index) -> void {
    if (hasError.load()) {
      return;
    }

    auto err = std::forward<F>(func)(index);

    if (Error::IsError(err)) {
      if (!hasError.exchange(true, std::memory_order_relaxed)) {
        error = err;
      }
    }
  });

  return error;
}

} // namespace Utils