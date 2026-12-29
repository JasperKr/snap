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

  if (index > count) {
    return;
  }

  var surfel = Surfels[index];
  uint rngIndex = index * 9831U;

  float3 incoming = surfel.Shade(rngIndex);
  incoming += SampleDDGI(surfel.Position, surfel.GetNormal()) * ComputeDiffuseColor(surfel.GetAlbedo(), surfel.GetMetallic());
  incoming += surfel.GetEmissive();
  surfel.OverrideDataWithIncomingLight(incoming);

  Surfels[index] = surfel;
}
