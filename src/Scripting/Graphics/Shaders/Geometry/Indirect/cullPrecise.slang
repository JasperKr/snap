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

  while (low <= high && iter++ < 24) {
    int mid = ((high - low) / 2U) + low;
    DrawItem currentItem = DrawItems[mid];

    success = target >= currentItem.PrefixOffset && target < currentItem.PrefixOffset + currentItem.MeshletCount;
    if (success) {
      return mid;
    }

    // The value we seek is lower than the current value
    if (currentItem.PrefixOffset > target) {
      high = mid - 1;
    } else {
      low = mid + 1;
    }
  }

  success = false;
  return 0;
}

groupshared TaskPayload output;
// groupshared Atomic<uint32_t> visibleMeshCount;

[shader("amplification")]
[outputtopology("triangle")]
[WaveSize(64)]
[numthreads(64, 1, 1)]
void amplificationMain(uint invocationID: SV_DispatchThreadID, uint localID: SV_GroupThreadID) {
  bool success = false;
  bool visible = false;

  uint invocation = SearchInvocation(invocationID, success);
  uint localMeshletIndex = 0;

  if (success) {
    DrawItem drawItem = DrawItems[invocation];

    localMeshletIndex = invocationID - drawItem.PrefixOffset;

    if (localMeshletIndex < drawItem.MeshletCount) {
      CullData data = drawItem.MeshletCullData[localMeshletIndex];
      MaterialData material = drawItem.GetMaterial();

      visible = IsVisible(data, drawItem.TransformIndex, material.cullMode);
    }
  }

  uint count = WaveActiveCountBits(visible);
  uint offset = WavePrefixCountBits(visible);

  if (visible) {
    output.MeshIndices[offset] = invocation;
    output.MeshletOffset[offset] = uint16_t(localMeshletIndex);
  }

  if (WaveIsFirstLane()) {
    output.MeshletCount = count;
    DispatchMesh(count, 1, 1, output);
  }
}
