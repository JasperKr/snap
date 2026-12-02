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
uniform RWStructuredBuffer<PrefixVisibility>.Handle PrefixVisibilities[9];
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

  return WaveReadLaneFirst(idx) + WavePrefixSum(1U);
}

bool InsideFrustum(float3 bmin, float3 bmax) {
  for (int i = 0; i < 6; i++) {
    int out = 0;
    float4 plane = CameraData[0].Frustum[i];

    out += dot(plane.xyz, float3(bmin.x, bmin.y, bmin.z)) + plane.w < 0.0F ? 1 : 0;
    out += dot(plane.xyz, float3(bmax.x, bmin.y, bmin.z)) + plane.w < 0.0F ? 1 : 0;
    out += dot(plane.xyz, float3(bmin.x, bmax.y, bmin.z)) + plane.w < 0.0F ? 1 : 0;
    out += dot(plane.xyz, float3(bmax.x, bmax.y, bmin.z)) + plane.w < 0.0F ? 1 : 0;
    out += dot(plane.xyz, float3(bmin.x, bmin.y, bmax.z)) + plane.w < 0.0F ? 1 : 0;
    out += dot(plane.xyz, float3(bmax.x, bmin.y, bmax.z)) + plane.w < 0.0F ? 1 : 0;
    out += dot(plane.xyz, float3(bmin.x, bmax.y, bmax.z)) + plane.w < 0.0F ? 1 : 0;
    out += dot(plane.xyz, float3(bmax.x, bmax.y, bmax.z)) + plane.w < 0.0F ? 1 : 0;

    if (out == 8) {
      return false;
    }
  }

  return true;
}

[shader("compute")]
[numthreads(64, 1, 1)]
[WaveSize(64)]
void computeMain(uint invocation: SV_DispatchThreadID, uint group: SV_GroupID) {
  if (invocation >= MeshCount) {
    return;
  }

  Mesh mesh = Meshes[invocation];

  float4x4 transform = mesh.GetTransform();
  float3 boundsCenter = mesh.Bounds.xyz;

  float3 viewPos = CameraData[0].WorldToView(boundsCenter);

  int lodIndex = mesh.CalculateLODIndex(viewPos) * 0;

  if (lodIndex < 0) { // Culled
    return;
  }

  MaterialData material = mesh.GetMaterial();
  uint2 drawrange = mesh.LodMeshletRanges[lodIndex];

  if (drawrange.y == 0 || material.cullMode == CullMode.All) {
    return;
  }

  uint bufferIdx = GetBufferIndex(material.alphaMode, material.cullMode);
  uint index = 0;
  bool firstOfMaterialType = false;
  uint groupLocalPrefixOffset = 0;

  // This is cursed but should do what I want it to do.
  // We have 9 buffers, one for each material variant
  // we need each thread in the wave to do a wave active sum
  // so we make each thread only active when it matches the idx
  for (int i = 0; i < 9; i++) {
    if (bufferIdx == i) {
      index = SubgroupAtomicIndex(bufferIdx);
      firstOfMaterialType = WaveIsFirstLane();
      groupLocalPrefixOffset = WavePrefixSum(drawrange.y);
      uint meshletCount = WaveActiveSum(drawrange.y);

      if (firstOfMaterialType) {
        InterlockedAdd(MeshletCount[bufferIdx], meshletCount);
      }
    }
  }

  var drawItemsForMaterial = DrawItems[bufferIdx];
  var visibilities = PrefixVisibilities[bufferIdx];

  drawItemsForMaterial[index] = DrawItem(mesh.Vertices, mesh.Meshlets, mesh.MeshletCullData, mesh.MeshletVertices, mesh.MeshletTriangles, mesh.MaterialIndex,
                                         mesh.TransformIndex, drawrange.x, drawrange.y, groupLocalPrefixOffset);

  if (index == 0) {
    visibilities[index] = PrefixVisibility.Full;
  } else {
    visibilities[index] = PrefixVisibility.Partial;
  }

  uint prefixOffset = 0; // Up to 9 different offsets available here
  uint previousIndex = index - 1;
  uint maxIterations = 64;

  // Only one thread does the memory barrier stuff
  // Idk if this helps at all.
  while (firstOfMaterialType && index != 0) {
    PrefixVisibility visibility = visibilities[previousIndex];

    while (visibility == PrefixVisibility.None) {
      DeviceMemoryBarrier();
      visibility = visibilities[previousIndex];
    }

    if (previousIndex == 0) {
      while (visibility != PrefixVisibility.Full) {
        DeviceMemoryBarrier();
        visibility = visibilities[previousIndex];
      }
    }

    DrawItem item = drawItemsForMaterial[previousIndex];

    // If the item has a full prefix sum, we're done
    if (visibility == PrefixVisibility.Full) {
      prefixOffset += item.PrefixOffset;
      break;
    } else if (visibility == PrefixVisibility.Partial) {
      prefixOffset += item.MeshletCount;
    }

    // Wait for new memory to be available, previous item did not have a count nor a global sum available
    DeviceMemoryBarrier();

    previousIndex--;
    maxIterations--;

    if (maxIterations == 0) {
      break; // Temporary failsafe
    }
  }

  for (int i = 0; i < 9; i++) {
    if (bufferIdx == i) {
      drawItemsForMaterial[index].PrefixOffset += WaveReadLaneFirst(prefixOffset);
      visibilities[index] = PrefixVisibility.Full;
    }
  }
}
