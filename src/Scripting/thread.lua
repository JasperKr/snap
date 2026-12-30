require("init")

local commandBufferChannel, canStartChannel, scene, events, threadToMainEvents = ...

function ToggleFullscreen()
  snap.internal.fullscreen = not snap.internal.fullscreen

  threadToMainEvents:push({ "window", "setFullscreen", snap.internal.fullscreen })
end

function DisableFullscreen()
  snap.internal.fullscreen = false

  threadToMainEvents:push({ "window", "setFullscreen", snap.internal.fullscreen })
end

local ffi = require("ffi")
local buffer = require("string.buffer")

local lastDrawTime = 0
local lastImDrawTime = 0
local lastShownImDrawTime = 0
local count = 0
local viewport = { offset = vec2(), size = vec2() }
snap.internal = {
  fullscreen = false,
  mouseOverViewport = false,
  openAddEntityPopup = false,
}

function snap.editor.openAddEntityMenu()
  snap.internal.openAddEntityPopup = true
end

require("registerBindings");

-- scene:newCamera(name, verticalFOV, width, height, near, far)
local camera = scene:newCamera("main camera", 90, 1, 1, 0.01, 1000, { postprocessing = true, primitives = true })
camera:setPersistentTextureSettings({
  PostProcessed = true,
})

SnapEngine.editor = {
  camera = camera,
  cameraSpeed = 10,
}

snap.editor.initialize();
snap.editor.setCamera(camera)

local probe = scene:newLightProbe("Light probe", 100, 100)
probe:setPosition(0, 2, 0)

local snapshot

local function draw(delta)
  snap.graphics.setCullMode("none")
  snap.graphics.setDepthMode("greater", true)

  snap.gui.newFrame(delta)

  Editor.drawGUI()
  scene:drawUIElement();

  camera:render(scene)
  snap.editor.overlaySelectedObjectsOutline(scene);
  snap.graphics.setShader()

  if ImGui.Begin("Debug Info") then
    ImGui.Text(string.format("Frame time: %.3f ms", snap.timer.getDelta() * 1000))
    ImGui.Text(string.format("FPS: %.1f", snap.timer.getFPS()))
    ImGui.Text(string.format("ImGui draw time: %.3f ms", lastShownImDrawTime * 1000))

    local stats = snap.graphics.getStats()

    ImGui.Text(string.format("Draw calls: %d", stats.drawcalls))
    ImGui.Text(string.format("Dispatches: %d", stats.dispatches))
    ImGui.Text(string.format("Triangles: %d", stats.triangles))
    ImGui.Text(string.format("Instances: %d", stats.instances))
    ImGui.Text(string.format("Context switches: %d", stats.contextswitches))
    ImGui.Text(string.format("Texture memory: %.2f MiB", stats.texturememory / (1024 * 1024)))
    ImGui.Text(string.format("Buffer memory: %.2f MiB", stats.buffermemory / (1024 * 1024)))
    ImGui.Text(string.format("BLAS memory: %.2f MiB", stats.blasmemory / (1024 * 1024)))
    ImGui.Text(string.format("TLAS memory: %.2f MiB", stats.tlasmemory / (1024 * 1024)))
  end
  ImGui.End()

  ImGui.SetNextWindowDockID(Editor.dockId, ImGui.ImGuiCond_FirstUseEver)

  local flags = bit.bor(ImGui.ImGuiWindowFlags_NoScrollbar, ImGui.ImGuiWindowFlags_NoScrollWithMouse)

  if ImGui.Begin("Viewport", nil, flags) then
    local windowSize = ImGui.GetWindowSize()
    ImGui.SetCursorPos(ffi.new("ImVec2", 0, 0))
    local rt = camera:getRendertarget("PostProcessed")
    ImGui.Image(rt, windowSize)
    rt:release()

    snap.internal.mouseOverViewport = ImGui.IsWindowHovered()

    camera:setDimensions(windowSize.x, windowSize.y)

    viewport.offset.x = ImGui.GetWindowPos().x
    viewport.offset.y = ImGui.GetWindowPos().y
    viewport.size.x = windowSize.x
    viewport.size.y = windowSize.y
  end
  ImGui.End()

  if snap.internal.openAddEntityPopup then
    ImGui.OpenPopup_Str("Add entity");
    snap.internal.openAddEntityPopup = false;
  end

  if ImGui.BeginPopup("Add entity") then
    if ImGui.BeginMenu("Volume##selectVolumeAddType") then
      if ImGui.MenuItem_Bool("Box") then
        local data = scene:newVolume("Volume")
        snap.editor:selectObjects(data)

        ImGui.CloseCurrentPopup()
      end
      ImGui.EndMenu()
    end

    if ImGui.BeginMenu("SDF##create") then
      if ImGui.MenuItem_Bool("Sphere") then
        local data = scene:newSphereSDF("Sphere SDF", 1)
        snap.editor:selectObjects(data)

        ImGui.CloseCurrentPopup()
      end
      if ImGui.MenuItem_Bool("Box") then
        local data = scene:newBoxSDF("Box SDF", 1, 1, 1)
        snap.editor:selectObjects(data)

        ImGui.CloseCurrentPopup()
      end
      if ImGui.MenuItem_Bool("Capsule") then
        local data = scene:newCapsuleSDF("Capsule SDF", 0.25, 1)
        snap.editor:selectObjects(data)

        ImGui.CloseCurrentPopup()
      end
      if ImGui.MenuItem_Bool("Cylinder") then
        local data = scene:newCylinderSDF("Cylinder SDF", 0.25, 1)
        snap.editor:selectObjects(data)

        ImGui.CloseCurrentPopup()
      end
      if ImGui.MenuItem_Bool("Cone") then
        local data = scene:newConeSDF("Cone SDF", math.pi / 2.0, 1)
        snap.editor:selectObjects(data)

        ImGui.CloseCurrentPopup()
      end
      if ImGui.MenuItem_Bool("Visualiser") then
        local data = scene:newSDFVisualiser("Visualiser")
        snap.editor:selectObjects(data)

        ImGui.CloseCurrentPopup()
      end
      ImGui.EndMenu()
    end

    ImGui.EndPopup();
  end

  flags = bit.bor(ImGui.ImGuiWindowFlags_NoScrollbar, ImGui.ImGuiWindowFlags_NoScrollWithMouse,
    ImGui.ImGuiWindowFlags_NoTitleBar)

  if ImGui.BeginMainMenuBar() then
    if (ImGui.BeginMenu("File")) then
      if (ImGui.MenuItem_Bool("Create")) then
      end
      if (ImGui.MenuItem_Bool("Open", "Ctrl+O")) then
      end
      if (ImGui.MenuItem_Bool("Save", "Ctrl+S")) then
      end
      if (ImGui.MenuItem_Bool("Save as..")) then
      end
      ImGui.EndMenu();
    end
    if (ImGui.BeginMenu("Edit")) then
      if (ImGui.MenuItem_Bool("...")) then
      end
      ImGui.EndMenu();
    end
  end
  ImGui.EndMainMenuBar()

  local startTime = snap.timer.getTime()

  if snapshot then
    snapshot:draw()
  end

  snap.gui.endFrame()
  local imStartTime = snap.timer.getTime()

  ---@type snap.DetailedBlendMode
  local imguiBlendState = {
    srccolor = "srcalpha",
    dstcolor = "oneminussrcalpha",
    colorop = "add",
    srcalpha = "one",
    dstalpha = "oneminussrcalpha",
    alphaop = "add",
  }

  snap.graphics.setRenderTarget({ loadas = "clear", blendmode = imguiBlendState })
  snap.gui.draw()
  snap.graphics.setScissor();
  lastImDrawTime = lastImDrawTime + snap.timer.getTime() - imStartTime

  lastDrawTime = lastDrawTime + snap.timer.getTime() - startTime
  count = count + 1
  if (count >= 50) then
    lastShownImDrawTime = lastImDrawTime / count
    count = 0
    lastDrawTime = 0
    lastImDrawTime = 0
  end
end

local createSnapshot = false

function CreateSnapshot()
  createSnapshot = true
end

---@return number x
---@return number y
function GetViewportRelativeMousePosition()
  local mx, my = snap.mouse.getPosition()
  mx = mx - viewport.offset.x
  my = my - viewport.offset.y
  mx = mx / viewport.size.x
  my = my / viewport.size.y

  return mx, my
end

local function GetWantCaptureMouse()
  return ImGui.GetIO().WantCaptureMouse
end

local function GetWantCaptureKeyboard()
  return ImGui.GetIO().WantCaptureKeyboard
end

local isDown = {}
function snap.mousepressed(x, y, button)
  isDown[button] = true

  SnapEngine.keybindings.pressed(button)
end

function snap.mousereleased(x, y, button)
  isDown[button] = false

  SnapEngine.keybindings.released(button)
end

function snap.keypressed(key, scancode, isrepeat)
  isDown[key] = true
  if isrepeat then return end

  SnapEngine.keybindings.pressed(key)
end

function snap.keyreleased(key)
  isDown[key] = false

  SnapEngine.keybindings.released(key)
end

function snap.mousemoved(x, y, dx, dy)
  if not isDown[3] then
    return
  end

  if snap.internal.mouseOverViewport or snap.internal.fullscreen then
    local userdata = camera:getUserdata()

    if not userdata then
      userdata = camera:setUserdata({
        rotation = vec3()
      })
    end

    local rotation = userdata.rotation

    rotation.y = rotation.y - dx * 0.0015
    rotation.x = rotation.x - dy * 0.0015

    rotation.x = math.max(math.min(rotation.x, math.pi / 2), -math.pi / 2)
    camera:setRotation(snap.math.eulerToQuaternion(rotation:get()))
  end
end

local deltaTimestamp = snap.timer.getTime()
local startupSequence = {
  function()
    snap.graphics.setDefaultFilter("linear", "linear", 16)

    texture = snap.graphics.newTexture("src/Assets/skybox.hdr", { sampler = true, mipmaps = "init" })
    texture:setFilter("linear", "linear", "linear")
    texture:setWrap("repeat", "repeat", "repeat")

    local env = scene:newEnvironment("Test environment", texture)
    scene:setEnvironment(env)
  end,
  function()
    snap.scene.loadModel(scene, "Assets/Terrain/Bistro/bistro.gltf")
    -- snap.scene.loadModel(scene, "Assets/Terrain/sponza.glb")
    -- snap.scene.loadModel(scene, "Assets/Terrain/Test.glb")
    -- snap.scene.loadModel(scene, "Assets/Objects/rock.glb")
    -- scene:newVolume("Test volume 1"):setPosition(0, 0, 0);
  end,
}

local frameIndex = 0

while true do
  if not (canStartChannel:demand(10)) then
    print("Render thread received stop signal")
    break
  end

  frameIndex = frameIndex + 1

  local delta = snap.timer.getTime() - deltaTimestamp
  deltaTimestamp = snap.timer.getTime()
  delta = math.max(math.min(delta, 0.1), 0.0001)

  if createSnapshot then
    print("Requesting snapshot creation")
  end

  snap.graphics.acquireCommandContext("Graphics", createSnapshot)

  createSnapshot = false

  local data = events:pop()
  while data do
    local event = buffer.decode(data)
    if snap[event[1]] then
      snap[event[1]](unpack(event, 2, 8))
    end

    data = events:pop()
  end

  snap.editor.setRelativeMousePosition(GetViewportRelativeMousePosition())
  SnapEngine.keybindings.runCallbacks();

  snap.graphics.setWindingOrder("cw")

  scene:updateDrawState();

  local computeCommands = snap.graphics.submitCommands()
  snap.graphics.acquireCommandContext("Graphics", createSnapshot)

  if startupSequence[frameIndex] then
    startupSequence[frameIndex]()
  end

  -- probe:render()
  if snap.internal.fullscreen then
    camera:setDimensions(snap.graphics.getDimensions())

    camera:render(scene)
    snap.graphics.setShader()

    snap.graphics.setCullMode("none")
    snap.graphics.setDepthMode("always", false)
    snap.graphics.setRenderTarget()
    local rt = camera:getRendertarget("PostProcessed")
    snap.graphics.draw(rt)
    rt:release()
  else
    draw(delta)
  end

  snap.graphics.setRenderTarget()

  local commands, newSnapshot = snap.graphics.submitCommands()
  if newSnapshot then
    snapshot = newSnapshot
  end

  commandBufferChannel:push({ commands, computeCommands })
end

collectgarbage("collect")
collectgarbage("collect")
