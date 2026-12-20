#include "graphicsState.hpp"
#include "Modules/Helpers/hasher.hpp"
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace Graphics {

[[nodiscard]] auto KeyElement::ToString() const -> std::string {
  if (Index != UINT32_MAX) {
    return std::string(Key) + "[" + std::to_string(Index) + "]";
  }

  return Key;
}
[[nodiscard]] auto KeyElement::IsIndexingKey() const -> bool { return Index != UINT32_MAX; }
[[nodiscard]] auto KeyElement::GetIndex() const -> std::optional<uint32_t> { return Index == UINT32_MAX ? std::nullopt : std::optional<uint32_t>{Index}; }
[[nodiscard]] auto KeyElement::Matches(const char *key) const -> bool { return Matches(std::string_view{key}); }
[[nodiscard]] auto KeyElement::Matches(std::string_view key) const -> bool { return Key == key; }
auto KeyElement::operator==(const KeyElement &other) const -> bool { return std::string_view(Key) == std::string_view(other.Key) && Index == other.Index; }

KeyElement::KeyElement(std::string_view key, uint32_t index) : Key(key.data()), Index(index) {}
auto ResourceKeyHash::operator()(const ResourceKey &key) const -> size_t {
  Hash::Hasher hasher;
  for (const auto &element : key) {
    hasher.Add(element.Key);
    hasher.Add(element.Index);
  }

  return hasher.Get();
}
KeyElement::KeyElement(std::string_view key) : Key(key.data()) {}
} // namespace Graphics