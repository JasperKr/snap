import drawlists;

public enum PrefixVisibility : uint {
  Partial,
  Full,
};

uniform RWStructuredBuffer<RenderInfo>.Handle RenderInfos;
uniform StructuredBuffer<uint>.Handle RenderInfoCount;
uniform uint MaterialVariant;

[shader("compute")]
[numthreads(64, 1, 1)]
void computeMain(uint invocation: SV_DispatchThreadID) {
  if (invocation >= RenderInfoCount[MaterialVariant]) {
    return;
  }

  uint prefixOffset = 0;
  uint previousIndex = invocation - 1;

  while (invocation != 0) {
    RenderInfo item = RenderInfos[previousIndex];

#ifdef __DEBUG
    if (item.ClusterCount == 0) {
      InterlockedOr(DebugOutput[0].ErrorCode, (uint)RenderError::Invalid_Item_To_Prefix_Sum);
    }
#endif

    prefixOffset += item.ClusterCount;

    // If the item has a prefix sum, we can skip future work
    if (item.PrefixOffset != 0) {
      prefixOffset += item.PrefixOffset;
      break;
    }

    // Done as well
    if (previousIndex == 0)
      break;

    previousIndex--;
  }

  RenderInfos[invocation].PrefixOffset = prefixOffset;
}
