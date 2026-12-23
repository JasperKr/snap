import camera;
import utils;
import pixel;
import constants;

#include "fullscreen.slang"

uniform Sampler2D.Handle DepthTexture;
uniform float4 OutlineColor;

static const float weights[5] = { 0.125, 0.25, 0.5, 0.25, 0.125 };

[shader("fragment")]
float4 fragmentMain(float2 tex_coord: TEXCOORDS) {
  bool inside = DepthTexture.Sample(tex_coord).r != DepthFarPlane;

  float totalWeight = 0.0f;
  float value = 0.0f;

  float2 texelSize;
  DepthTexture.GetDimensions(texelSize.x, texelSize.y);
  texelSize = rcp(texelSize);

  for (int x = -2; x <= 2; x++) {
    float xWeight = weights[x + 2];
    for (int y = -2; y <= 2; y++) {
      float weight = weights[y + 2] * xWeight;
      float2 sampleCoords = tex_coord + float2(x, y) * texelSize;
      bool sampleInside = DepthTexture.Sample(sampleCoords).r != DepthFarPlane;

      value += weight * float(sampleInside != inside);
      totalWeight += weight;
    }
  }

  return OutlineColor * float4(1.0, 1.0, 1.0, value / totalWeight);
}
