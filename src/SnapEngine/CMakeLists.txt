# MikkTSpace

set(MikkTSpace_INCLUDE_DIR ${PROJECT_SOURCE_DIR}/external/MikkTSpace)

message(STATUS "SnapEngine include: ${PROJECT_SOURCE_DIR}/src/Snap")

add_library(SnapEngine
  clodImplementation.cpp
  material.cpp
  gltfLoader.cpp
  renderer.cpp
  sceneGeometry.cpp
  style.cpp
  defer.cpp
  physics.cpp
  identifier.cpp

  Editor/gui.cpp
  Editor/lineDrawer.cpp
  Editor/primitiveDrawer.cpp
  Editor/editor.cpp
  Editor/graphicsDebugTools.cpp

  Scene/scene.cpp
  Scene/project.cpp
  Scene/transform.cpp
  Scene/userdata.cpp
  Scene/frustum.cpp
  Scene/camera.cpp
  Scene/displayName.cpp
  Scene/environment.cpp
  Scene/volume.cpp

  Scene/Geometry/shape.cpp
  Scene/Geometry/boundingBox.cpp
  Scene/Geometry/boundingSphere.cpp
  Scene/Geometry/geometry.cpp
  Scene/Geometry/model.cpp
  Scene/Geometry/rigidbody.cpp

  Scene/Geometry/Shapes/boxShape.cpp
  Scene/Geometry/Shapes/cylinderShape.cpp
  Scene/Geometry/Shapes/planeShape.cpp
  Scene/Geometry/Shapes/taperedCylinderShape.cpp
  Scene/Geometry/Shapes/convexHullShape.cpp
  Scene/Geometry/Shapes/meshShape.cpp
  Scene/Geometry/Shapes/taperedCapsuleShape.cpp
  Scene/Geometry/Shapes/capsuleShape.cpp
  Scene/Geometry/Shapes/heightFieldShape.cpp
  Scene/Geometry/Shapes/sphereShape.cpp

  Scene/Geometry/Sdf/sdf.cpp
  Scene/Geometry/Sdf/sdfSphere.cpp
  Scene/Geometry/Sdf/sdfBox.cpp
  Scene/Geometry/Sdf/sdfCapsule.cpp
  Scene/Geometry/Sdf/sdfCylinder.cpp
  Scene/Geometry/Sdf/sdfCone.cpp
  Scene/Geometry/Sdf/sdfVisualiser.cpp
  Scene/Geometry/Sdf/dualContouring.cpp

  Scene/Lights/light.cpp
  Scene/Lights/directionalLight.cpp
  Scene/Lights/pointLight.cpp
  Scene/Lights/spotLight.cpp
  Scene/Lights/rectangleLight.cpp
  Scene/Lights/sphereLight.cpp

  # Renderer
  Renderer/rendertargetManager.cpp
  Renderer/lightProbe.cpp
  Renderer/prefilterManager.cpp
  Renderer/bloomManager.cpp
  Renderer/shaderManager.cpp
  Renderer/volumeManager.cpp
  Renderer/ddgiManager.cpp

  # Wrappers
  Wrap/wrap_scene.cpp
  Wrap/wrap_renderer.cpp
  Wrap/wrap_imgui.cpp
  Wrap/wrap_engine.cpp
  Wrap/wrap_editor.cpp

  # MikkTSpace
  ${MikkTSpace_INCLUDE_DIR}/mikktspace.c
)

target_include_directories(SnapEngine
  PUBLIC
    ${PROJECT_SOURCE_DIR}/src/Snap
    ${PROJECT_SOURCE_DIR}/src/SnapEngine
)

message(STATUS "SnapEngine include: ${PROJECT_SOURCE_DIR}/src/Snap")

add_subdirectory(
  ${CMAKE_SOURCE_DIR}/include/meshoptimizer EXCLUDE_FROM_ALL
  ${CMAKE_BINARY_DIR}/include/meshoptimizer
)

set(USE_AVX512 OFF)
set(DEBUG_RENDERER_IN_DEBUG_AND_RELEASE OFF)
set(JPH_USE_DX12 OFF)
set(JPH_USE_VK OFF)
set(JPH_USE_MTL OFF)

add_subdirectory(
  ${CMAKE_SOURCE_DIR}/include/jolt/Build
  ${CMAKE_BINARY_DIR}/include/jolt/Build
)

target_link_libraries(SnapEngine
  PUBLIC snap_core
  PRIVATE TBB::tbb
  OpenMP::OpenMP_CXX
  meshoptimizer
  Jolt
)