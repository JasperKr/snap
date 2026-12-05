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

#ifdef __DEBUG
    if (item.MeshletCount == 0) {
      InterlockedOr(DebugOutput[0].ErrorCode, (uint)RenderError::Invalid_Prefix_Sum);
    }
#endif

    // If the item has a prefix sum, we can skip future work
    if (item.PrefixOffset != 0) {
      prefixOffset += item.PrefixOffset + item.MeshletCount;
      break;
    }

    prefixOffset += item.MeshletCount;

    // Done as well
    if (previousIndex == 0)
      break;

    previousIndex--;
  }

  DrawItems[invocation].PrefixOffset = prefixOffset;
  // PrefixVisibilities[invocation] = PrefixVisibility.Full;
}
