#pragma once

#include <flecs.h>
#include <vector>
namespace Engine {

struct Node {
  auto DrawGUI(flecs::entity entity, const std::vector<flecs::entity> &entityList) -> void;
};

} // namespace Engine