import utils;
import surfel;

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
  surfel.OverrideDataWithIncomingLight(incoming);
}
