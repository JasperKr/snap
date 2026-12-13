import drawlists;
import utils;
import constants;
import camera;
import Geometry.transform;
import material;
import meshletPayload;

uniform StructuredBuffer<RenderInfo>.Handle RenderInfos;
uniform StructuredBuffer<uint>.Handle RenderInfoCount;
uniform StructuredBuffer<Mesh>.Handle Meshes;
uniform uint MaterialVariant;
uniform float Threshold;

uint SearchInvocation(uint target, out bool success) {
  uint count = RenderInfoCount[MaterialVariant];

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
    uint currentItem = RenderInfos[mid].PrefixOffset;
    uint nextItem = uint.maxValue;

    if (mid < high)
      nextItem = RenderInfos[mid + 1].PrefixOffset;

#ifdef __DEBUG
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

#ifdef __DEBUG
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
  uint localClusterIndex = 0;

#ifdef __DEBUG
  uint meshletsVisible = 0;
  uint meshletsCulled = 0;
#endif

  if (success) {
    RenderInfo renderInfo = RenderInfos[invocation];

    if (renderInfo.GroupIndex == -1) {
      return;
    }

    Mesh mesh = Meshes[renderInfo.MeshIndex];
    uint2 range = __unpackUint2x16ToUint32(mesh.ClusterRanges[renderInfo.GroupIndex]);

    localClusterIndex = invocationID - renderInfo.PrefixOffset;

    CullData data = mesh.ClusterCullData[localClusterIndex + range.x];
    Material material = mesh.GetMaterial();

    float4x4 transform = mesh.GetTransform();

    var group = mesh.Groups[renderInfo.GroupIndex];
    float3 worldPos = mul(float4(group.center, 1.0), transform).xyz;
    float projectionError =
        group.error / max(distance(worldPos, CameraData[0].Position) - group.radius, CameraData[0].Near) * abs(CameraData[0].ProjectionMatrix._m11 * 0.5f);

    bool doRender = projectionError > Threshold;
    Cluster cluster = mesh.Clusters[localClusterIndex + range.x];
    if (cluster.refined != -1) {
      var nextGroup = mesh.Groups[cluster.refined];

      worldPos = mul(float4(nextGroup.center, 1.0), transform).xyz;
      float nextProjectionError = nextGroup.error / max(distance(worldPos, CameraData[0].Position) - nextGroup.radius, CameraData[0].Near) *
                                  abs(CameraData[0].ProjectionMatrix._m11 * 0.5f);
      doRender = doRender && nextProjectionError <= Threshold;
    }

    if (doRender || true)
      visible = IsVisible(data, mesh.TransformIndex, material.cullMode);

#ifdef __DEBUG
    if (visible) {
      meshletsVisible = 1;
    } else {
      meshletsCulled = 1;
    }
#endif
  }

  uint count = WaveActiveCountBits(visible);
  uint offset = WavePrefixCountBits(visible);

  if (visible) {
    output.RenderInfoIndices[offset] = invocation;
    output.ClusterOffset[offset] = uint16_t(localClusterIndex);
  }

#ifdef __DEBUG
  uint totalVisible = WaveActiveSum(meshletsVisible);
  uint totalCulled = WaveActiveSum(meshletsCulled);
#endif

  if (WaveIsFirstLane()) {
#ifdef __DEBUG
    InterlockedAdd(DebugOutput[0].ClusterCount, totalVisible);
    InterlockedAdd(DebugOutput[0].ClustersCulled, totalCulled);
#endif

    output.ClusterCount = count;
    DispatchMesh(count, 1, 1, output);
  }
}
