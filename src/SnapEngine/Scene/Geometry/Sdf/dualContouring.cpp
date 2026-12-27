/*
MIT License

Copyright (c) 2023 Peter Salvi

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
*/

// Translated but algo is exactly the same

#include "Scene/Geometry/Sdf/dualContouring.hpp"
#include "Modules/Math/vector.hpp"
#include <array>
#include <cstdint>
#include <cstdlib>
#include <functional>
#include <public/tracy/Tracy.hpp>
#include <vector>

namespace DualContouring {

void TriangleMesh::addPoint(const Math::Vec3 &point) { points.emplace_back(point); }

void TriangleMesh::addQuad(uint32_t v_a, uint32_t v_b, uint32_t v_c, uint32_t v_d) {
  indices.emplace_back(v_b - 1);
  indices.emplace_back(v_a - 1);
  indices.emplace_back(v_c - 1);

  indices.emplace_back(v_c - 1);
  indices.emplace_back(v_a - 1);
  indices.emplace_back(v_d - 1);
}

auto computeCell(const Math::Vec3 &origin, const std::array<Math::Vec3, 3> &dirs, const std::array<float, 8> &vertices, Math::Vec3 &surface_point) -> bool {
  bool negative = false;
  bool positive = false;

  for (uint32_t i = 0; i < 8; ++i) {
    if (vertices.at(i) < 0) {
      negative = true;
    } else {
      positive = true;
    }
  }

  if (!negative || !positive) {
    return false;
  }

  // Find all edge intersections, and take their mean
  static constexpr std::array<uint32_t, 24> edges = {0, 4, 1, 5, 2, 6, 3, 7, 0, 2, 1, 3, 4, 6, 5, 7, 0, 1, 2, 3, 4, 5, 6, 7};

  Math::Vec3 mean(0, 0, 0);
  float count = 0;
  for (uint32_t i = 0; i < 12; ++i) {
    uint32_t vertex1 = edges.at(2UL * i);
    uint32_t vertex2 = edges.at((2 * i) + 1);

    float first = vertices.at(vertex1);
    float second = vertices.at(vertex2);

    if (first * second > 0.0F) {
      continue;
    }

    float denom = std::abs(second - first);
    float __x = denom < SMALL_NUMBER ? 0.5F : std::abs(first) / denom;
    // NOLINTNEXTLINE
    mean += dirs[0] * float(vertex1 / 4) + dirs[1] * float((vertex1 % 4) / 2) + dirs[2] * float(vertex1 % 2) + dirs.at(i / 4) * __x;
    ++count;
  }
  surface_point = origin + mean / count;
  return true;
}

auto addPoints(TriangleMesh &mesh, const std::vector<float> &values, const Math::Vec3 &corner, const Math::Vec3 &delta, const Math::Uvec3 &resolution)
    -> std::vector<uint32_t> {
  ZoneScoped;

  std::vector<uint32_t> cells;

  auto size = resolution.x * resolution.y * resolution.z;
  cells.reserve(size);

  std::array<Math::Vec3, 3> dirs = {{{delta[0], 0, 0}, {0, delta[1], 0}, {0, 0, delta[2]}}};

  uint32_t _mi = (resolution.y + 1) * (resolution.z + 1);
  uint32_t _mj = (resolution.z + 1);
  uint32_t point_index = 1;
  std::array<float, 8> vertices{};

  for (uint32_t i = 0; i < resolution.x; ++i) {
    uint32_t index1 = i * _mi;
    for (uint32_t j = 0; j < resolution.y; ++j) {
      uint32_t index2 = index1 + (j * _mj);
      for (uint32_t k = 0; k < resolution.z; ++k) {
        uint32_t index = index2 + k;

        // Gather the distance values for cell (i,j,k)
        for (uint32_t di = 0, vi = 0; di <= 1; ++di) {
          for (uint32_t dj = 0; dj <= 1; ++dj) {
            for (uint32_t dk = 0; dk <= 1; ++dk, ++vi) {
              vertices.at(vi) = values[index + (di * _mi) + (dj * _mj) + dk];
            }
          }
        }

        Math::Vec3 origin = corner + Math::Vec3(delta[0] * float(i), delta[1] * float(j), delta[2] * float(k));
        Math::Vec3 surface_point;
        if (computeCell(origin, dirs, vertices, surface_point)) {
          mesh.addPoint(surface_point);
          cells.emplace_back(point_index++);
        } else {
          cells.emplace_back(0);
        }
      }
    }
  }

  return cells;
}

void addQuads(TriangleMesh &mesh, const std::vector<float> &values, const std::vector<uint32_t> &cells, const Math::Uvec3 &resolution) {
  ZoneScoped;

  static constexpr std::array<uint32_t, 3> _c1 = {1, 2, 0};
  static constexpr std::array<uint32_t, 3> _c2 = {2, 0, 1};

  std::array<uint32_t, 3> _ns = {resolution.y * resolution.z, resolution.z, 1};
  std::array<uint32_t, 3> _ms = {(resolution.y + 1) * (resolution.z + 1), resolution.z + 1, 1};
  const auto *res = reinterpret_cast<uint32_t const *>(resolution.Ptr()); // NOLINT

  for (uint32_t _c = 0; _c < 3; ++_c) {
    uint32_t _ni = _ns.at(_c);
    uint32_t _nj = _ns.at(_c1.at(_c));
    uint32_t _nk = _ns.at(_c2.at(_c));

    uint32_t _mi = _ms.at(_c);
    uint32_t _mj = _ms.at(_c1.at(_c));
    uint32_t _mk = _ms.at(_c2.at(_c));

    for (uint32_t i = 0; i < res[_c]; ++i) {             // NOLINT
      for (uint32_t j = 1; j < res[_c1.at(_c)]; ++j) {   // NOLINT
        for (uint32_t k = 1; k < res[_c2.at(_c)]; ++k) { // NOLINT
          uint32_t index = (i * _ni) + (j * _nj) + (k * _nk);
          uint32_t v_a = cells[index];
          uint32_t v_b = cells[index - _nj];
          uint32_t v_c = cells[index - _nj - _nk];
          uint32_t v_d = cells[index - _nk];

          if (v_a * v_b * v_c * v_d == 0) {
            continue;
          }

          uint32_t _vi = (i * _mi) + (j * _mj) + (k * _mk);
          float _v1 = values[_vi];
          float _v2 = values[_vi + _mi];

          if (_v1 * _v2 > 0) {
            continue;
          }

          if (_v1 < 0) {
            mesh.addQuad(v_a, v_b, v_c, v_d);
          } else {
            mesh.addQuad(v_d, v_c, v_b, v_a); // NOLINT
          }
        }
      }
    }
  }
}

auto isosurface(const std::function<float(const Math::Vec3 &)> &func, float isolevel, const std::array<Math::Vec3, 2> &bounding_box,
                const Math::Uvec3 &resolution) -> TriangleMesh {
  ZoneScoped;
  auto axis = bounding_box[1] - bounding_box[0];
  Math::Vec3 delta(axis[0] / float(resolution.x), axis[1] / float(resolution.y), axis[2] / float(resolution.z));

  // Compute distances at the cell corners
  std::vector<float> values;
  values.reserve((resolution.x + 1UL) * (resolution.y + 1UL) * (resolution.z + 1UL));
  for (uint32_t i = 0; i <= resolution.x; ++i) {
    float x_pos = delta[0] * float(i);
    for (uint32_t j = 0; j <= resolution.y; ++j) {
      float y_pos = delta[1] * float(j);
      for (uint32_t k = 0; k <= resolution.z; ++k) {
        float z_pos = delta[2] * float(k);
        float val = func(bounding_box[0] + Math::Vec3(x_pos, y_pos, z_pos)) - isolevel;

        // NOLINTNEXTLINE
        values.emplace_back(std::abs(val) < SMALL_NUMBER ? (val < 0.0F ? -SMALL_NUMBER : SMALL_NUMBER) : val);
      }
    }
  }

  TriangleMesh mesh;
  auto cells = addPoints(mesh, values, bounding_box[0], delta, resolution);
  addQuads(mesh, values, cells, resolution);

  return mesh;
}

auto isosurface(const std::vector<float> &distances, float isolevel, const std::array<Math::Vec3, 2> &bounding_box, const Math::Uvec3 &resolution)
    -> TriangleMesh {
  auto axis = bounding_box[1] - bounding_box[0];
  Math::Vec3 delta(axis[0] / float(resolution.x), axis[1] / float(resolution.y), axis[2] / float(resolution.z));

  std::vector<float> values = distances;
  for (float &val : values) {
    val -= isolevel;

    if (std::abs(val) < SMALL_NUMBER) {
      val = val < 0 ? -SMALL_NUMBER : SMALL_NUMBER;
    }
  }

  TriangleMesh mesh;
  auto cells = addPoints(mesh, values, bounding_box[0], delta, resolution);
  addQuads(mesh, values, cells, resolution);

  return mesh;
}

} // namespace DualContouring