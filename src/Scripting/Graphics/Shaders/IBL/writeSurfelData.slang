import utils;
import ddgiProbe;
import surfel;
import helpers;

uniform float UpdateRate;
uniform StructuredBuffer<Surfel>.Handle Surfels;
uniform StructuredBuffer<uint>.Handle SurfelCount;
uniform StructuredBuffer<Cascade>.Handle Cascades;
uniform RWTexture2DArray<float3>.Handle ProbeRadiance;
uniform RWTexture2DArray<float2>.Handle ProbeDepth;

// Compute dispatches get 32-bit count on the x axis, while y,z are both 16-bit
// Thus we use a nx8x8 dispatch, instead of 8x8xn
[shader("compute")]
[numthreads(1, 8, 8)]
void computeMain(uint3 dispatch: SV_DispatchThreadID) {
  uint count = SurfelCount[0];

  if (dispatch.x >= count) {
    return;
  }

  Surfel surfel = Surfels[dispatch.x];
  uint probeIndexWithCascade = surfel.GetProbeIndex();
  uint cascadeIndex = (probeIndexWithCascade >> 12U) & 0x7U;
  uint probeIndex = probeIndexWithCascade & 0xFFFU;

  uint3 probeGridPosition = uint3(probeIndex % 16, (probeIndex / 16) % 16, probeIndex / (16 * 16));

  Cascade cascade = Cascades[cascadeIndex];
  Probe probe = cascade.Probes[probeIndex];
  float3 position = cascade.Position + cascade.Size * float3(probeGridPosition) * (1.0F / float3(cascade.Resolution));

  float dist = distance(position, surfel.Position);
  dist = saturate(dist / 1000.0F); // We store to R16_Unorm; since 1000.0F is the ray TMax we can more optimally store it this way.

  float3 probeToSurfel = normalize(surfel.Position - position);

  uint2 baseTextureCoords = dispatch.yz * 2;
  float multiplier = 1.0 - UpdateRate;
  uint2 atlasCoords = probe.GetAltasCoords().xy;

  float3 incoming = surfel.ReadIncomingLight();

  for (uint x = 0; x < 2; x++) {
    for (uint y = 0; y < 2; y++) {
      uint2 baseCoords = baseTextureCoords + uint2(x, y);
      float2 uvs = float2(baseCoords) * 0.0625F; // (1 / 16)
      uint2 depthCoords = baseCoords + atlasCoords * 16;

      float influence = max(0.0F, dot(probeToSurfel, DecodeOctahedron(uvs)));

      float2 previousDist = ProbeDepth.Load(uint3(depthCoords, cascadeIndex));
      ProbeDepth.Store(uint3(depthCoords, cascadeIndex), lerp(previousDist, float2(dist, dist * dist), multiplier * influence));

      if (all(baseCoords < 9)) {
        float2 uvs = float2(baseCoords) / 9.0F;
        uint2 textureCoords = baseCoords + atlasCoords * 9;

        influence = max(0.0F, dot(probeToSurfel, DecodeOctahedron(uvs)));

        float3 previousIncoming = ProbeRadiance.Load(uint3(textureCoords, cascadeIndex));
        ProbeRadiance.Store(uint3(textureCoords, cascadeIndex), lerp(previousIncoming, incoming, multiplier * influence));
      }
    }
  }
}
