import drawlists;
import utils;
import constants;
import camera;
import Geometry.transform;
import material;
import meshletPayload;

uniform StructuredBuffer<DrawItem>.Handle DrawItems;
uniform StructuredBuffer<uint>.Handle DrawItemCount;

bool IsVisible(CullData cullData, uint transformIndex) {
  float4x4 worldMatrix = GetModelMatrix(transformIndex);
  float4 center = mul(float4(cullData.BoundingSpherePosition, 1), worldMatrix);
  float4 coneCenter = mul(float4(cullData.ConePosition, 1), worldMatrix);

  for (int i = 0; i < 6; ++i) {
    if (dot(center, CameraData[0].Frustum[i]) < -cullData.BoundingSphereRadius) {
      return false;
    }
  }

  float4 normalCone = cullData.GetCone();
  if (normalCone.w == 1.0) {
    return true;
  }

  float3 axis = normalize(mul(float4(normalCone.xyz, 0), worldMatrix)).xyz;
  float3 view = normalize(CameraData[0].Position - coneCenter.xyz);

  if (dot(view, -axis) > normalCone.w) {
    return false;
  }

  return true;
}

uint SearchInvocation(uint invocationID, out bool success) {
  bool found = false;

  int low = 0;
  int high = DrawItemCount[0];

  uint target = invocationID * 64; // Meshlet ID -> Vertex ID

  while (low <= high) {
    int mid = ((high - low) / 2U) + low;
    DrawItem currentItem = DrawItems[mid];

    // Prefix offset is stored as (if the increment was always 4) [0, 4, 8, ...].
    uint currentItemStartInclusive = currentItem.PrefixOffset;
    uint currentItemEndExclusive = currentItem.PrefixOffset + currentItem.MeshletCount;
    success = target >= currentItemStartInclusive && target < currentItemEndExclusive;
    if (success) {
      return mid;
    }

    // The value we seek is lower than the current value
    if (currentItemStartInclusive > target) {
      high = mid - 1;
    } else {
      low = mid + 1;
    }
  }

  success = false;
  return uint32_t.maxValue;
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
  uint localMeshletIndex;

  if (success) {
    DrawItem drawItem = DrawItems[invocation];

    localMeshletIndex = invocationID - drawItem.ArrayOffset;
    CullData data = drawItem.MeshletCullData[localMeshletIndex];

    visible = IsVisible(data, drawItem.TransformIndex) || true;
  }

  uint count = WaveActiveCountBits(visible);
  uint offset = WavePrefixCountBits(visible);

  if (visible) {
    output.MeshIndices[offset] = invocation;
    output.MeshletOffset[offset] = uint16_t(localMeshletIndex);
  }

  output.MeshletCount = count;
  DispatchMesh(count, 1, 1, output);
}
