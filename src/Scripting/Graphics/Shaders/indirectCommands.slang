struct VkDispatchIndirectCommand {
  uint32_t x;
  uint32_t y;
  uint32_t z;
};

// numthreads(x, y, z)
uniform uint3 WorkgroupSize;

// if you have a 1D dispatch on the x axis: (0, -1, -1);
// 2D dispatch: (0, 1, -1);
// you could flip stuff too, (1, -1, 0) would read idx 0 for the z size, and idx 1 for the x axis

// -1 defaults according to AxisDefaults;
uniform int3 AxisMapping;

// Default size if no axis mapping is set. Meaning you can still do a varying x 8 x 16 dispatch or whatever.
uniform uint3 AxisDefaults;

// Multiplier for the thread groups submitted per VARYING n, meaning defaults are NOT multiplied.
// This is BEFORE workgroup size division; 6 items, mul 4, group size 64 will still dispatch 1; 6 * 4 = 24, ceildiv(24, 64) = 1.
uniform uint3 AxisMultiplier;

// Index to write the command to.
uniform uint IndirectBufferIndex;

uniform StructuredBuffer<uint>.Handle Counts;
uniform RWStructuredBuffer<VkDispatchIndirectCommand>.Handle IndirectBuffer;

[shader("compute")]
[numthreads(1, 1, 1)]
void computeMain() {
  // OOB check
  if (any(AxisMapping >= 3) || any(AxisMapping < -1)) {
    IndirectBuffer[IndirectBufferIndex] = VkDispatchIndirectCommand(0, 0, 0);

    return;
  }

  // Don't dispatch then
  if (any(AxisMultiplier == 0)) {
    IndirectBuffer[IndirectBufferIndex] = VkDispatchIndirectCommand(0, 0, 0);
    return;
  }

  uint3 count = AxisDefaults;
  if (AxisMapping.x != -1) {
    count.x = Counts[AxisMapping.x] * AxisMultiplier.x;
  }

  if (AxisMapping.y != -1) {
    count.y = Counts[AxisMapping.y] * AxisMultiplier.y;
  }

  if (AxisMapping.z != -1) {
    count.z = Counts[AxisMapping.z] * AxisMultiplier.z;
  }

  count = ((count + WorkgroupSize) - 1) / WorkgroupSize;
  count = max(1, count);

  IndirectBuffer[IndirectBufferIndex] = VkDispatchIndirectCommand(count.x, count.y, count.z);
}
