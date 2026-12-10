import drawlists;
import utils;
import constants;
import camera;
import material;
import Geometry.transform;

public enum PrefixVisibility : uint {
  None,
  Partial,
  Full,
};

uniform RWStructuredBuffer<DrawItem>.Handle DrawItems[9];
uniform RWStructuredBuffer<uint>.Handle DrawItemCount;
uniform RWStructuredBuffer<uint>.Handle MeshletCount;
uniform StructuredBuffer<Mesh>.Handle Meshes;
uniform uint MeshCount;

uint GetBufferIndex(AlphaMode alphaMode, CullMode cullMode) { return alphaMode * 3 + cullMode; }

uint SubgroupAtomicIndex(uint bufferIdx) {
  uint count = WaveActiveSum(1U);
  uint idx = 0;

  if (WaveIsFirstLane()) {
    InterlockedAdd(DrawItemCount[bufferIdx], count, idx);
  }

  uint sharedIdx = WaveReadLaneFirst(idx);
  uint localIdx = WavePrefixSum(1U);

  return sharedIdx + localIdx;
}

[shader("compute")]
[numthreads(64, 1, 1)]
[WaveSize(64)]
void computeMain(uint invocation: SV_DispatchThreadID) {
  if (invocation >= MeshCount) {
    return;
  }

  Mesh mesh = Meshes[invocation];
  float4x4 transform = mesh.GetTransform();
  float3 viewPos = CameraData[0].WorldToView(mesh.Bounds.xyz);

  int lodIndex = mesh.CalculateLODIndex(viewPos);

  bool visible = lodIndex >= 0;
  uint index = 0;

  uint bufferIdx = 0;
  uint2 drawrange = uint2(0, 0);

  if (visible) {
    MaterialData material = mesh.GetMaterial();
    bufferIdx = GetBufferIndex(material.alphaMode, material.cullMode);

    uint rangedata = mesh.ClusterRanges[0];
    drawrange = uint2(rangedata & 0xFFFFU, rangedata >> 16U);

    if (drawrange.y == 0 || material.cullMode == CullMode.All || material.alphaMode > 2 || material.cullMode > 2) {
      visible = false;
    }
  }

  if (visible) {
    // This is cursed but should do what I want it to do.
    // We have 9 buffers, one for each material variant
    // we need each thread in the wave to do a wave active sum
    // so we make each thread only active when it matches the idx
    for (int i = 0; i < 9; i++) {
      if (bufferIdx == i) {
        index = SubgroupAtomicIndex(bufferIdx);
        uint meshletCount = WaveActiveSum(drawrange.y - drawrange.x);

        if (WaveIsFirstLane()) {
          InterlockedAdd(MeshletCount[bufferIdx], meshletCount);
        }

        break;
      }
    }

    DrawItems[bufferIdx][index] = DrawItem(mesh.Vertices, mesh.ClusterCullData, mesh.Clusters, mesh.ClusterVertices, mesh.ClusterTriangles, mesh.Groups,
                                           mesh.ClusterRanges, mesh.MaterialIndex, mesh.TransformIndex, drawrange.x, drawrange.y - drawrange.x, 0);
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
