#include "ray.hpp"
#include "Modules/Math/quaternion.hpp"
#include "Modules/Math/vector.hpp"

#include <algorithm>
#include <cmath>

namespace Math {

auto Ray::PointAt(float time) const -> Math::Vec3 { return Origin + Direction * time; }

auto Ray::IntersectPlane(const Math::Plane &plane) const -> std::optional<Math::Vec3> {
  constexpr static float Epsilon = 1e-6F;

  float denom = plane.Normal().Dot(Direction);
  [[likely]]
  if (std::abs(denom) > Epsilon) {
    float time = (plane.Distance() - plane.Normal().Dot(Origin)) / denom;

    if (time >= 0.0F) {
      return PointAt(time);
    }
  }

  return std::nullopt;
}

auto Ray::IntersectPlane2Way(const Math::Plane &plane) const -> std::optional<Math::Vec3> {
  constexpr static float Epsilon = 1e-6F;

  float denom = plane.Normal().Dot(Direction);
  [[likely]]
  if (std::abs(denom) > Epsilon) {
    float time = (plane.Distance() - plane.Normal().Dot(Origin)) / denom;
    return PointAt(time);
  }

  return std::nullopt;
}

auto Ray::IntersectAABB(const Math::Vec3 &min, const Math::Vec3 &max) const -> std::optional<Math::Vec3> {
  float tmin = (min.x - Origin.x) / Direction.x;
  float tmax = (max.x - Origin.x) / Direction.x;

  if (tmin > tmax) {
    std::swap(tmin, tmax);
  }

  float tymin = (min.y - Origin.y) / Direction.y;
  float tymax = (max.y - Origin.y) / Direction.y;

  if (tymin > tymax) {
    std::swap(tymin, tymax);
  }

  if ((tmin > tymax) || (tymin > tmax)) {
    return std::nullopt;
  }

  tmin = std::max(tymin, tmin);
  tmax = std::min(tymax, tmax);

  float tzmin = (min.z - Origin.z) / Direction.z;
  float tzmax = (max.z - Origin.z) / Direction.z;

  if (tzmin > tzmax) {
    std::swap(tzmin, tzmax);
  }

  if ((tmin > tzmax) || (tzmin > tmax)) {
    return std::nullopt;
  }

  tmin = std::max(tzmin, tmin);
  tmax = std::min(tzmax, tmax);

  if (tmin < 0.0F && tmax < 0.0F) {
    return std::nullopt; // Intersection is behind the ray origin
  }

  float intersectionTime = (tmin >= 0.0F) ? tmin : tmax;
  return PointAt(intersectionTime);
}

auto Ray::IntersectSphere(const Math::Vec3 &center, float radius) const -> std::optional<Math::Vec3> {
  // NOLINTBEGIN

  Math::Vec3 originToCenter = Origin - center;
  float a = Direction.Dot(Direction);
  float b = 2.0F * originToCenter.Dot(Direction);
  float c = originToCenter.Dot(originToCenter) - radius * radius;
  float discriminant = (b * b) - (4 * a * c);

  if (discriminant < 0) {
    return std::nullopt; // No intersection
  }

  float t1 = (-b - std::sqrtf(discriminant)) / (2.0F * a);
  float t2 = (-b + std::sqrtf(discriminant)) / (2.0F * a);

  if (t1 >= 0.0F) {
    return PointAt(t1);
  }
  if (t2 >= 0.0F) {
    return PointAt(t2);
  }

  // NOLINTEND

  return std::nullopt; // Intersection is behind the ray origin
}

auto Ray::IntersectTriangle(const Math::Vec3 &vertex0, const Math::Vec3 &vertex1, const Math::Vec3 &vertex2) const -> std::optional<Math::Vec3> {
  // NOLINTBEGIN

  constexpr static float Epsilon = 1e-6F;

  Math::Vec3 edge1 = vertex1 - vertex0;
  Math::Vec3 edge2 = vertex2 - vertex0;

  Math::Vec3 h = Direction.Cross(edge2);
  float a = edge1.Dot(h);

  if (std::abs(a) < Epsilon) {
    return std::nullopt; // Ray is parallel to the triangle
  }

  float f = 1.0F / a;
  Math::Vec3 s = Origin - vertex0;
  float u = f * s.Dot(h);

  if (u < 0.0F || u > 1.0F) {
    return std::nullopt; // Intersection is outside the triangle
  }

  Math::Vec3 q = s.Cross(edge1);
  float v = f * Direction.Dot(q);

  if (v < 0.0F || u + v > 1.0F) {
    return std::nullopt; // Intersection is outside the triangle
  }

  float t = f * edge2.Dot(q);

  if (t > Epsilon) {
    return PointAt(t); // Intersection point
  }

  return std::nullopt; // Intersection is behind the ray origin

  // NOLINTEND
}

auto Ray::ClosestPoint(const Math::Vec3 &point) const -> Math::Vec3 {
  Math::Vec3 originToPoint = point - Origin;
  float time = originToPoint.Dot(Direction);
  return PointAt(time);
}

auto Ray::DistanceToPoint(const Math::Vec3 &point) const -> float {
  Math::Vec3 closestPoint = ClosestPoint(point);
  return (closestPoint - point).Length();
}

auto Ray::DistanceSqrToPoint(const Math::Vec3 &point) const -> float {
  Math::Vec3 closestPoint = ClosestPoint(point);
  return (closestPoint - point).LengthSqr();
}

auto Ray::ClosestPoint(const Ray &other) const -> Math::Vec3 {
  constexpr static float Epsilon = 1e-6F;
  // NOLINTBEGIN

  Math::Vec3 originToOrigin = other.Origin - Origin;
  float a = Direction.Dot(Direction);
  float b = Direction.Dot(other.Direction);
  float c = other.Direction.Dot(other.Direction);
  float d = Direction.Dot(originToOrigin);
  float e = other.Direction.Dot(originToOrigin);

  float denom = (a * c) - (b * b);

  if (std::abs(denom) < Epsilon) {
    return Origin; // Rays are parallel, return the origin of this ray
  }

  float s = ((b * e) - (c * d)) / denom;
  return PointAt(s);

  // NOLINTEND
}

auto Ray::DistanceToRay(const Ray &other) const -> float {
  Math::Vec3 closestPoint = ClosestPoint(other);
  return (closestPoint - other.ClosestPoint(closestPoint)).Length();
}

auto Ray::DistanceSqrToRay(const Ray &other) const -> float {
  Math::Vec3 closestPoint = ClosestPoint(other);
  return (closestPoint - other.ClosestPoint(closestPoint)).LengthSqr();
}

auto Ray::ClosestPointOnSegment(const Math::Vec3 &point, const Math::Vec3 &segmentStart, const Math::Vec3 &segmentEnd) -> Math::Vec3 {
  Math::Vec3 segmentDirection = segmentEnd - segmentStart;
  float segmentLengthSqr = segmentDirection.LengthSqr();

  if (segmentLengthSqr <= 0.0F) {
    return segmentStart; // Segment is a point
  }

  float time = (point - segmentStart).Dot(segmentDirection) / segmentLengthSqr;
  time = std::clamp(time, 0.0F, 1.0F);

  return segmentStart + segmentDirection * time;
}

auto Ray::ToString() const -> std::string { return "Ray(Origin: " + Origin.ToString() + ", Direction: " + Direction.ToString() + ")"; }

[[nodiscard]] auto Ray::IntersectCapsule(const Math::Vec3 &first, const Math::Vec3 &second, float radius) const -> float {
  constexpr static float Epsilon = 1e-6F;
  // NOLINTBEGIN  https://iquilezles.org/articles/intersectors/

  auto ba = second - first;
  auto oa = Origin - first;

  float baba = ba.Dot(ba);
  float bard = ba.Dot(Direction);
  float baoa = ba.Dot(oa);
  float rdoa = Direction.Dot(oa);
  float oaoa = oa.Dot(oa);
  float a = baba - bard * bard;
  float b = baba * rdoa - baoa * bard;
  float c = baba * oaoa - baoa * baoa - radius * radius * baba;
  float h = b * b - a * c;
  if (h >= 0.0) {
    float t = (-b - std::sqrt(h)) / a;
    float y = baoa + t * bard;
    // body
    if (y > 0.0 && y < baba) {
      return t;
    }
    // caps
    Math::Vec3 oc = (y <= 0.0) ? oa : Origin - second;
    b = Direction.Dot(oc);
    c = oc.Dot(oc) - radius * radius;
    h = (b * b) - c;
    if (h > 0.0) {
      return -b - std::sqrt(h);
    }
  }

  // NOLINTEND

  return -1.0;
}

auto Ray::IntersectTorus(const Math::Vec3 &position, const Math::Quaternion &rotation, float radius, float thickness) const -> float {
  Math::Vec3 localOrigin = rotation.Conjugate().RotateVector(Origin - position);
  Math::Vec3 localDir = rotation.Conjugate().RotateVector(Direction);

  // NOLINTBEGIN

  float po = 1.0F;
  float Ra2 = radius * radius;
  float ra2 = thickness * thickness;
  float m = localOrigin.Dot(localOrigin);
  float n = localOrigin.Dot(localDir);
  float k = (m + Ra2 - ra2) / 2.0F;
  float k3 = n;
  float k2 = (n * n) - (Ra2 * Math::Vec2(localDir).Dot(Math::Vec2(localDir))) + k;
  float k1 = (n * k) - (Ra2 * Math::Vec2(localDir).Dot(Math::Vec2(localOrigin)));
  float k0 = (k * k) - (Ra2 * Math::Vec2(localOrigin).Dot(Math::Vec2(localOrigin)));

  if (std::abs((k3 * (k3 * k3 - k2)) + k1) < 0.01F) {
    po = -1.0F;
    float tmp = k1;
    k1 = k3;
    k3 = tmp;
    k0 = 1.0F / k0;
    k1 = k1 * k0;
    k2 = k2 * k0;
    k3 = k3 * k0;
  }

  float c2 = (k2 * 2.0F) - (3.0F * k3 * k3);
  float c1 = (k3 * (k3 * k3 - k2)) + k1;
  float c0 = (k3 * (k3 * (c2 + 2.0F * k2) - 8.0F * k1)) + (4.0F * k0);
  c2 /= 3.0F;
  c1 *= 2.0F;
  c0 /= 3.0F;
  float Q = (c2 * c2) + c0;
  float R = (c2 * c2 * c2) - (3.0F * c2 * c0) + (c1 * c1);
  float h = (R * R) - (Q * Q * Q);

  if (h >= 0.0F) {
    h = std::sqrt(h);
    float v = ((R + h) >= 0.0F ? 1.0F : 0.0F) * std::pow(std::abs(R + h), 1.0F / 3.0F); // cube root
    float u = ((R - h) >= 0.0F ? 1.0F : 0.0F) * std::pow(std::abs(R - h), 1.0F / 3.0F); // cube root
    Math::Vec2 s = Math::Vec2((v + u) + (4.0F * c2), (v - u) * std::numbers::sqrt3_v<float>);
    float y = std::sqrt(0.5F * (s.Length() + s.x));
    float x = 0.5F * s.y / y;
    float r = 2.0F * c1 / (x * x + y * y);
    float t1 = x - r - k3;
    t1 = (po < 0.0F) ? 2.0F / t1 : t1;
    float t2 = -x - r - k3;
    t2 = (po < 0.0F) ? 2.0F / t2 : t2;
    float t = 1e20;
    if (t1 > 0.0F) {
      t = t1;
    }
    if (t2 > 0.0F) {
      t = std::min(t, t2);
    }
    return t;
  }

  float sQ = std::sqrt(Q);
  float w = sQ * std::cos(std::acos(-R / (sQ * Q)) / 3.0F);
  float d2 = -(w + c2);
  if (d2 < 0.0F) {
    return -1.0F;
  }
  float d1 = std::sqrt(d2);
  float h1 = std::sqrt(w - (2.0F * c2) + (c1 / d1));
  float h2 = std::sqrt(w - (2.0F * c2) - (c1 / d1));
  float t1 = -d1 - h1 - k3;
  t1 = (po < 0.0F) ? 2.0F / t1 : t1;
  float t2 = -d1 + h1 - k3;
  t2 = (po < 0.0F) ? 2.0F / t2 : t2;
  float t3 = d1 - h2 - k3;
  t3 = (po < 0.0F) ? 2.0F / t3 : t3;
  float t4 = d1 + h2 - k3;
  t4 = (po < 0.0F) ? 2.0F / t4 : t4;
  float t = 1e20;
  if (t1 > 0.0F) {
    t = t1;
  }
  if (t2 > 0.0F) {
    t = std::min(t, t2);
  }
  if (t3 > 0.0F) {
    t = std::min(t, t3);
  }
  if (t4 > 0.0F) {
    t = std::min(t, t4);
  }

  // NOLINTEND

  return t;
}

} // namespace Math