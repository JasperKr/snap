import drawlists;

// These are flags, we can have a local and global sum, to make some stuff more efficient
enum class PrefixStatus : uint {
  None,
  Local,
  Global,
};

struct PrefixInfo {
  uint Status;
  uint32_t LocalSum;
  uint32_t GlobalSum;
  uint32_t Padding;
};

uniform RWStructuredBuffer<RenderInfo>.Handle RenderInfos;
uniform RWStructuredBuffer<PrefixInfo>.Handle PrefixInfos;

uniform StructuredBuffer<uint>.Handle RenderInfoCount;
uniform uint MaterialVariant;

#define ITEMS_PER_THREAD 4 // Change in indirect.slang too.

groupshared uint LocalSum;
groupshared uint GlobalSum;
groupshared uint Counts[64];

[shader("compute")]
[numthreads(64, 1, 1)]
void computeMain(uint invocation: SV_DispatchThreadID, uint group: SV_GroupID, uint localID: SV_GroupIndex) {

  uint globalID = invocation * ITEMS_PER_THREAD;
  uint renderInfoCount = RenderInfoCount[MaterialVariant];

  if (group * 64 * ITEMS_PER_THREAD >= renderInfoCount) {
    return;
  }

  if (localID == 0) {
    LocalSum = 0;
    GlobalSum = 0;
  }

  uint threadSum = 0;
  for (int i = 0; i < ITEMS_PER_THREAD; i++) {
    if (globalID + i >= renderInfoCount) {
      break;
    }

    threadSum += RenderInfos[globalID + i].ClusterCount;
  }
  Counts[localID] = threadSum;

  GroupMemoryBarrierWithGroupSync();

  InterlockedAdd(LocalSum, threadSum);

  GroupMemoryBarrierWithGroupSync();

  if (localID == 0) {
    PrefixInfos[group].LocalSum = LocalSum;
    InterlockedOr(PrefixInfos[group].Status, (uint)PrefixStatus.Local);

    uint previousIndex = group - 1;
    uint prefixOffset = 0;

    while (group != 0) {
      int waitCnt = 512;

      while (PrefixInfos[previousIndex].Status == PrefixStatus.None && waitCnt-- > 0) {
        DeviceMemoryBarrier();
      }

      if ((PrefixInfos[previousIndex].Status & PrefixStatus.Local) == 0) {
        uint previousGlobalIdx = previousIndex * 64 * ITEMS_PER_THREAD;
        uint localOffset = 0;

        for (int index = 0; index < 64 * ITEMS_PER_THREAD; index++) {
          localOffset += RenderInfos[previousGlobalIdx + index].ClusterCount;
        }

        PrefixInfos[previousIndex].LocalSum = localOffset;
        InterlockedOr(PrefixInfos[previousIndex].Status, (uint)PrefixStatus.Local);
        PrefixInfos[group].Padding++;
      }

      prefixOffset += PrefixInfos[previousIndex].LocalSum;

      if ((PrefixInfos[previousIndex].Status & PrefixStatus.Global) != 0) {
        prefixOffset += PrefixInfos[previousIndex].GlobalSum;
        break;
      }

      // Done as well
      if (previousIndex == 0)
        break;

      previousIndex--;
    }

    PrefixInfos[group].GlobalSum = prefixOffset;
    InterlockedOr(PrefixInfos[group].Status, (uint)PrefixStatus.Global);

    GlobalSum = prefixOffset;
  }

  if (localID == 63) { // Likely a different wave.
    uint runningSum = 0;

    for (uint i = 0; i < 64; i++) {
      uint value = Counts[i];
      Counts[i] = runningSum;
      runningSum += value;
    }
  }

  GroupMemoryBarrierWithGroupSync();
  uint itemSum = Counts[localID];

  for (int i = 0; i < ITEMS_PER_THREAD; i++) {
    if (globalID + i >= renderInfoCount) {
      break;
    }

    RenderInfos[globalID + i].PrefixOffset = GlobalSum + itemSum;
    itemSum += RenderInfos[globalID + i].ClusterCount;
  }
}
