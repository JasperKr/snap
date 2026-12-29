import drawlists;
import utils;
import constants;
import camera;
import material;
import Geometry.transform;

uniform RWStructuredBuffer<uint>.Handle NodeCount;
uniform RWStructuredBuffer<NodeInfo>.Handle NodeInfos;

uniform StructuredBuffer<uint>.Handle MeshIndices;
uniform StructuredBuffer<Mesh>.Handle Meshes;
uniform uint MeshCount;

uint GetBufferIndex(AlphaMode alphaMode, CullMode cullMode) { return clamp(max(0, int(alphaMode) - 1) * 3 + cullMode, 0, 5); }

[shader("compute")]
[numthreads(64, 1, 1)]
[WaveSize(64)]
void computeMain(uint invocation: SV_DispatchThreadID) {
  if (invocation >= MeshCount) {
    return;
  }

  uint meshIndex = MeshIndices[invocation];
  Mesh mesh = Meshes[meshIndex];

#ifdef __DEBUG
  Material material = mesh.GetMaterial();
  uint bufferIdx = GetBufferIndex(CameraData[0].ForceOpaque() ? AlphaMode.Opaque : material.alphaMode, material.cullMode);
#endif
  float4x4 transform = mesh.GetModelMatrix();
  float3 viewPos = CameraData[0].WorldToView(mesh.Bounds.xyz);

  bool visible = mesh.CalculateScreenSpaceArea(viewPos) > 0.0f;

  if (visible) {
    uint count = WaveActiveSum(mesh.RootNodeCount);
    uint idx = 0;

    if (WaveIsFirstLane()) {
      InterlockedAdd(NodeCount[0], count, idx);
    }

    uint sharedIdx = WaveReadLaneFirst(idx);
    uint localIdx = WavePrefixSum(mesh.RootNodeCount);

    for (int i = 0; i < mesh.RootNodeCount; i++) {
      NodeInfos[sharedIdx + localIdx + i] = { meshIndex, i };
    }

#ifdef __DEBUG
    InterlockedAdd(DebugOutput[0].ModelCount, 1);
    InterlockedAdd(DebugOutput[0].DrawVariantCounts[bufferIdx], 1);
#endif
  } else {
#ifdef __DEBUG
    InterlockedAdd(DebugOutput[0].ModelsCulled, 1);
#endif
  }
}
