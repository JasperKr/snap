import utils;
import surfel;

import sampleDDGI;
import physicallyBased;
import helpers;

uniform RWStructuredBuffer<Surfel>.Handle Surfels;
uniform StructuredBuffer<uint>.Handle SurfelCount;
uniform Sampler2DArray<float3>.Handle IrradianceTextures;
uniform uint CountSource;

[shader("compute")]
[numthreads(32, 1, 1)]
void computeMain(uint index: SV_DispatchThreadID) {
  uint count = SurfelCount[CountSource];

  if (index >= count) {
    return;
  }

  if (CountSource == 1) {
    index = Surfels.getCount() - index - 1;

    Surfel surfel = Surfels[index];
    Surfels[index].Position = textureOct(IrradianceTextures, surfel.GetViewDirection(), 0, 0.0);

    return;
  }

  Surfel surfel = Surfels[index];
  uint rngState = index;
  float3 incoming = surfel.Shade(rngState);

  // Should use diffuse color, but works better with lots of metallics.
  incoming += max(0.0, SampleDDGI(surfel.Position, surfel.GetNormal()) * surfel.GetAlbedo());
  incoming += max(0.0, surfel.GetEmissive());
  Surfels[index].EmissiveRoughnessReflectance = asuint(incoming.xy);
  Surfels[index].AlbedoMetallic = asuint(incoming.z);
}
