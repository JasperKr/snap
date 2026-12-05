#include "identifier.hpp"
#include "Modules/type.hpp"
#include <format>
#include <string>

namespace Engine {

auto UniqueName(const Type *type) -> std::string {
  Identifier identifier = GenerateItentifier(type);
  return std::format("{}_{}", type->GetName(), identifier);
}

}; // namespace Engine