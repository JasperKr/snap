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

#pragma once

#include "Modules/Math/vector.hpp"
#include <array>
#include <cstdint>
#include <functional>
#include <vector>

namespace DualContouring {

const float SMALL_NUMBER = 1e-15;

struct TriangleMesh {
  std::vector<Math::Vec3> points;
  std::vector<uint32_t> indices;

  void addPoint(const Math::Vec3 &point);
  void addQuad(uint32_t v_a, uint32_t v_b, uint32_t v_c, uint32_t v_d);
};

auto isosurface(const std::function<float(const Math::Vec3 &)> &func, float isolevel, const std::array<Math::Vec3, 2> &bounding_box,
                const Math::Uvec3 &resolution) -> TriangleMesh;

auto isosurface(const std::vector<float> &distances, float isolevel, const std::array<Math::Vec3, 2> &bounding_box, const Math::Uvec3 &resolution)
    -> TriangleMesh;

} // namespace DualContouring
