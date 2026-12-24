#pragma once

#include "Modules/Math/vector.hpp"
#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace Engine::SDF {
using namespace Math;

struct Surfaces {

  static auto Sphere(Vec3 position, float radius) -> float {
    return position.Length() - radius; //
  }

  static auto Box(Vec3 position, Vec3 size) -> float {
    Vec3 diff = position.Abs() - size;
    return std::min(std::max({diff.x, diff.y, diff.z}), 0.0F) + position.Max(0.0).Length();
  }

  static auto CappedCone(Vec3 position, Vec3 cone) -> float {
    Vec2 __q = {Vec2(position.x, position.z).Length(), position.y};
    float _d1 = -position.y - cone.z;
    float _d2 = std::max(__q.Dot({cone.x, cone.y}), position.y);
    return Vec2(_d1, _d2).Max(0.0F).Length() + std::min(std::max(_d1, _d2), 0.0F);
  }

  static auto CappedCylinder(Vec3 position, Vec2 cylinder) -> float {
    Vec2 diff = Vec2(Vec2(position.x, position.z).Length(), position.y).Abs() - cylinder;
    return std::min(std::max(diff.x, diff.y), 0.0F) + diff.Max(0.0F).Length();
  }

  static auto Capsule(Vec3 position, Vec3 first, Vec3 second, float radius) -> float {
    Vec3 posToFirst = position - first;
    Vec3 secondToFirst = second - first;
    float time = std::clamp(posToFirst.Dot(secondToFirst) / secondToFirst.Dot(secondToFirst), 0.0F, 1.0F);
    return posToFirst.Distance(secondToFirst * time) - radius;
  }

  static auto CappedCylinder(Vec3 position, Vec3 first, Vec3 second, float radius) {
    Vec3 _ba = second - first;
    Vec3 _pa = position - first;
    float baba = _ba.Dot(_ba);
    float paba = _pa.Dot(_ba);
    float localX = (_pa * baba).Distance(_ba * paba) - (radius * baba);
    float localY = std::abs(paba - (baba * 0.5F)) - (baba * 0.5F);
    float xSqr = localX * localX;
    float ySqrBaba = localY * localY * baba;
    float dist = (std::max(localX, localY) < 0.0F) ? -std::min(xSqr, ySqrBaba) : (((localX > 0.0F) ? xSqr : 0.0F) + ((localY > 0.0F) ? ySqrBaba : 0.0F));
    return (dist >= 0.0F ? 1.0F : -1.0F) * std::sqrt(std::abs(dist)) / baba;
  }

  static auto RoundedCylinder(Vec3 position, float radiusA, float radiusB, float height) {
    Vec2 diff = Vec2(Vec2(position.x, position.z).Length() - radiusA + radiusB, std::abs(position.y) - height + radiusB);
    return std::min(std::max(diff.x, diff.y), 0.0F) + diff.Max(0.0F).Length() - radiusB;
  }
};

} // namespace Engine::SDF