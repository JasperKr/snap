import utils;
import surfel;

import sampleDDGI;
import physicallyBased;

uniform RWStructuredBuffer<Surfel>.Handle Surfels;
uniform StructuredBuffer<uint>.Handle SurfelCount;

[shader("compute")]
[numthreads(64, 1, 1)]
void computeMain(uint index: SV_DispatchThreadID) {
  uint count = SurfelCount[0];

  if (index >= count) {
    return;
  }

  Surfel surfel = Surfels[index];
  uint rngState = index;
  float3 incoming = surfel.Shade(rngState);
  incoming += max(0.0, SampleDDGI(surfel.Position, surfel.GetNormal()) * ComputeDiffuseColor(surfel.GetAlbedo(), surfel.GetMetallic()));
  incoming += max(0.0, surfel.GetEmissive());

  Surfels[index].EmissiveRoughnessReflectance = asuint(incoming.xy);
  Surfels[index].AlbedoMetallic = asuint(incoming.z);
  Surfels[index].Normal = 0;
}
