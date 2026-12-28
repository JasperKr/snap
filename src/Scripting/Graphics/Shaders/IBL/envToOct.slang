uniform SamplerCube.Handle EnvironmentTexture;

#include "fullscreen.slang"

import constants;
import helpers;

uniform highp float Lod;

struct FragmentInput {
  float2 VertexCoords : TEXCOORD0;
};

[shader("fragment")]
float4 fragmentMain(FragmentInput input) {
  float3 normal = DecodeOctahedron(input.VertexCoords);
  return EnvironmentTexture.SampleLevel(normal, Lod);
}
