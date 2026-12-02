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

bool IsVisible(CullData cullData, uint transformIndex, CullMode cullmode) {
  float4x4 worldMatrix = GetModelMatrix(transformIndex);
  float4 center = mul(float4(cullData.BoundingSpherePosition, 1), worldMatrix);
  float4 coneCenter = mul(float4(cullData.ConePosition, 1), worldMatrix);

  for (int i = 0; i < 6; ++i) {
    if (dot(center, CameraData[0].Frustum[i]) < -cullData.BoundingSphereRadius) {
      return false;
    }
  }

  if (cullmode == CullMode.None) {
    return true;
  }

  float4 normalCone = cullData.GetCone();
  if (normalCone.w == 1.0) {
    return true;
  }

  float3 axis = normalize(mul(float4(normalCone.xyz, 0), worldMatrix)).xyz;
  float3 view = normalize(coneCenter.xyz - CameraData[0].Position);

  if (cullmode == CullMode.Back) {
    axis *= -1.0f;
  }

  if (dot(view, axis) >= normalCone.w) {
    return false;
  }

  return true;
}

uint SearchInvocation(uint target, out bool success) {
  uint count = DrawItemCount[MaterialVariant];

  if (count == 0) {
    success = false;
    return 0;
  }

  int low = 0;
  int high = DrawItemCount[MaterialVariant] - 1;
  int iter = 0;

  while (low <= high && iter++ < 64) {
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
  bool visible = true;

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

  uint count = WaveActiveCountBits(success && visible);
  uint offset = WavePrefixCountBits(success && visible);

  if (success && visible) {
    output.MeshIndices[offset] = invocation;
    output.MeshletOffset[offset] = uint16_t(localMeshletIndex);
  }

  if (localID == 0) {
    output.MeshletCount = count;
    DispatchMesh(count, 1, 1, output);
  }
}
