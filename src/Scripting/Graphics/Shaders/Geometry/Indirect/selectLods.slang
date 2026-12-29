import drawlists;
import utils;
import constants;
import camera;
import material;
import Geometry.transform;

uniform StructuredBuffer<uint>.Handle NodeCount;
uniform StructuredBuffer<NodeInfo>.Handle NodeInfos;

uniform RWStructuredBuffer<uint>.Handle NextNodeCount;
uniform RWStructuredBuffer<NodeInfo>.Handle NextNodeInfos;

uniform RWStructuredBuffer<uint>.Handle RenderInfoCount;
uniform RWStructuredBuffer<RenderInfo>.Handle RenderInfos[6];

uniform RWStructuredBuffer<uint>.Handle ClusterCount;

uniform StructuredBuffer<Mesh>.Handle Meshes;
uniform float Threshold;

uint GetBufferIndex(AlphaMode alphaMode, CullMode cullMode) { return clamp(max(0, int(alphaMode) - 1) * 3 + cullMode, 0, 5); }

[shader("compute")]
[numthreads(64, 1, 1)]
[WaveSize(64)]
void computeMain(uint invocation: SV_DispatchThreadID) {
  if (invocation >= NodeCount[0]) {
    return;
  }

  NodeInfo itemData = NodeInfos[invocation];

  Mesh mesh = Meshes[itemData.MeshIndex];
  float4x4 transform = mesh.GetModelMatrix();

  var node = mesh.Nodes[itemData.NodeIndex];
  float3 worldPos = mul(float4(node.center, 1.0), transform).xyz;
  float projectionError =
      node.error / max(distance(worldPos, CameraData[0].Position) - node.radius, CameraData[0].Near) * abs(CameraData[0].ProjectionMatrix._m11 * 0.5f);

  // The current node's error is too large,
  // we should render any child clusters that are still detailed enough; cluster error <= threshold
  // and queue all child nodes
  if (projectionError > Threshold) {
    if (node.group == -1) {
      uint count = WaveActiveSum(node.childCount);
      uint idx = 0;

      if (WaveIsFirstLane()) {
        InterlockedAdd(NextNodeCount[0], count, idx);
      }

      uint sharedIdx = WaveReadLaneFirst(idx);
      uint localIdx = WavePrefixSum(node.childCount);

      for (uint i = 0; i < node.childCount; i++) {
        NextNodeInfos[sharedIdx + localIdx + i] = NodeInfo(itemData.MeshIndex, node.childOffset + i);
      }
    } else {
      Material material = mesh.GetMaterial();
      uint bufferIndex = GetBufferIndex(CameraData[0].ForceOpaque() ? AlphaMode.Opaque : material.alphaMode, material.cullMode);

      for (int i = 0; i < 6; i++) {
        if (i == bufferIndex) {
          uint2 range = mesh.ClusterRanges[node.group];
          if (range.y != 0) {
            uint count = WaveActiveCountBits(true);
            uint idx = 0;

            if (WaveIsFirstLane()) {
              InterlockedAdd(RenderInfoCount[bufferIndex], count, idx);
            }

            uint sharedIdx = WaveReadLaneFirst(idx);
            uint localIdx = WavePrefixCountBits(true);

            RenderInfos[bufferIndex][sharedIdx + localIdx] = RenderInfo(itemData.MeshIndex, node.group, range.y, 0);

            count = WaveActiveSum(range.y);
            if (WaveIsFirstLane()) {
              InterlockedAdd(ClusterCount[bufferIndex], count);
            }
          }
        }
      }
    }
  }
}
