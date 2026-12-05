import drawlists;
import utils;
import constants;
import camera;
import material;
import Geometry.transform;

public enum PrefixVisibility : uint {
  Partial,
  Full,
};

uniform RWStructuredBuffer<DrawItem>.Handle DrawItems;
uniform RWStructuredBuffer<PrefixVisibility>.Handle PrefixVisibilities;
uniform RWStructuredBuffer<uint>.Handle DrawItemCount;
uniform uint MaterialVariant;

[shader("compute")]
[numthreads(64, 1, 1)]
void computeMain(uint invocation: SV_DispatchThreadID) {
  if (invocation >= DrawItemCount[MaterialVariant]) {
    return;
  }

  uint prefixOffset = 0;
  uint previousIndex = invocation - 1;

  while (invocation != 0) {
    DeviceMemoryBarrier();

    var visibility = PrefixVisibilities[previousIndex];
    DrawItem item = DrawItems[previousIndex];

    // If the item has a full prefix sum, we're done
    if (visibility == PrefixVisibility.Full) {
      prefixOffset += item.PrefixOffset + item.MeshletCount;
      break;
    }

    if (visibility == PrefixVisibility.Partial) {
      prefixOffset += item.MeshletCount;
    }

    if (previousIndex == 0) {
      break; // Done as well
    }

    previousIndex--;
  }

  DrawItems[invocation].PrefixOffset = prefixOffset;
  PrefixVisibilities[invocation] = PrefixVisibility.Full;
}
