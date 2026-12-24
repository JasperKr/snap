#include "identifier.hpp"
#include "Modules/type.hpp"
#include <format>
#include <mutex>
#include <string>

namespace Engine {

auto UniqueName(const Type *type) -> std::string {
  Identifier identifier = GenerateItentifier(type);
  return std::format("{}_{}", type->GetName(), identifier);
}

auto GetUniqueName(const std::string &baseName) -> std::string {
  static std::mutex mutex;
  static std::unordered_map<std::string, uint64_t> NameDuplicateCount;

  std::unique_lock<std::mutex> lock(mutex);

  auto countIter = NameDuplicateCount.find(baseName);
  uint64_t count = 0;
  if (countIter != NameDuplicateCount.end()) {
    count = countIter->second + 1;
    countIter->second = count;
  } else {
    NameDuplicateCount[baseName] = 0;
  }

  if (count == 0) {
    return baseName;
  }

  return baseName + "_" + std::to_string(count);
}
}; // namespace Engine