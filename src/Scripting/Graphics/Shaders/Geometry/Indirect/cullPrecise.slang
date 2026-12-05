import drawlists;
import utils;
import constants;
import camera;
import Geometry.transform;
import material;
import meshletPayload;

uniform StructuredBuffer<DrawItem>.Handle DrawItems;
uniform StructuredBuffer<uint>.Handle DrawItemCount;
uniform uint MaterialVariant;

uint SearchInvocation(uint target, out bool success) {
  uint count = DrawItemCount[MaterialVariant];

  if (count == 0) {
    success = false;
    return 0;
  }

  int low = 0;
  int high = count - 1;
  int iter = 0;

  const int MaxIterations = 24;

  while (low <= high && iter++ < MaxIterations) {
    int mid = ((high - low) / 2U) + low;
    uint currentItem = DrawItems[mid].PrefixOffset;
    uint nextItem = uint.maxValue;

    if (mid < high)
      nextItem = DrawItems[mid + 1].PrefixOffset;

#ifndef NDEBUG
    if (currentItem >= nextItem) {
      InterlockedOr(DebugOutput[0].ErrorCode, (uint)RenderError::Invalid_Prefix_Sum);
    }
#endif

    success = target >= currentItem && target < nextItem;
    if (success) {
      return mid;
    }

    // The value we seek is lower than the current value
    if (currentItem > target) {
      high = mid - 1;
    } else {
      low = mid + 1;
    }
  }

#ifndef NDEBUG
  if (iter >= MaxIterations) {
    InterlockedOr(DebugOutput[0].ErrorCode, (uint)RenderError::Invalid_Binary_Search_Iteration_Limit);
  } else {
    InterlockedOr(DebugOutput[0].ErrorCode, (uint)RenderError::Invalid_Binary_Search_Not_Found);
  }
#endif

  success = false;
  return 0;
}

groupshared TaskPayload output;

[shader("amplification")]
[outputtopology("triangle")]
[WaveSize(64)]
[numthreads(64, 1, 1)]
void amplificationMain(uint invocationID: SV_DispatchThreadID) {
  bool success = false;
  bool visible = false;

  uint invocation = SearchInvocation(invocationID, success);
  uint localMeshletIndex = 0;

#ifndef NDEBUG
  uint meshletsVisible = 0;
  uint meshletsCulled = 0;
#endif

  if (success) {
    DrawItem drawItem = DrawItems[invocation];

    localMeshletIndex = invocationID - drawItem.PrefixOffset;

    if (localMeshletIndex < drawItem.MeshletCount) {
      CullData data = drawItem.MeshletCullData[localMeshletIndex];
      MaterialData material = drawItem.GetMaterial();

      visible = IsVisible(data, drawItem.TransformIndex, material.cullMode);

#ifndef NDEBUG
      if (visible) {
        meshletsVisible = drawItem.MeshletCount;
      } else {
        meshletsCulled = drawItem.MeshletCount;
      }
#endif
    }
  }

  uint count = WaveActiveCountBits(visible);
  uint offset = WavePrefixCountBits(visible);

  if (visible) {
    output.MeshIndices[offset] = invocation;
    output.MeshletOffset[offset] = uint16_t(localMeshletIndex);
  }

#ifndef NDEBUG
  uint totalVisible = WaveActiveSum(meshletsVisible);
  uint totalCulled = WaveActiveSum(meshletsCulled);
#endif

  if (WaveIsFirstLane()) {
#ifdef __DEBUG

    InterlockedAdd(DebugOutput[0].MeshletCount, totalVisible);
    InterlockedAdd(DebugOutput[0].MeshletsCulled, totalCulled);
#endif

    output.MeshletCount = count;
    DispatchMesh(count, 1, 1, output);
  }
}
