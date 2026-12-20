local i = 0
snap.threaderror = print
print("Starting main thread")
require("init")

local commandsChannel = snap.thread.newChannel()
local startThreadChannel = snap.thread.newChannel()
local events = snap.thread.newChannel()
local threadToMainEvents = snap.thread.newChannel()
local scene = snap.scene.newScene("Main")

snap.graphics.acquireCommandContext("Graphics")
snap.renderer.initialize()

local thread = snap.thread.newThread("src/Scripting/thread.lua", "Render thread 1")

local qx, qy, qz, qw = snap.math.eulerToQuaternion(-math.pi / 1.5, 0.3, 0);
scene:newDirectionalLight("Test directional light", qx, qy, qz, qw, 1, 1, 1, 5)

print("Starting render thread")
thread:start(commandsChannel, startThreadChannel, scene, events, threadToMainEvents)

local buffer = require("string.buffer");

function snap.any(...)
  events:push(buffer.encode({ ... }))
end

function snap.update(dt)
  local event = threadToMainEvents:pop()

  while event do
    snap[event[1]][event[2]](unpack(event, 3));

    event = threadToMainEvents:pop();
  end

  i = i + 1

  scene:update(dt)
end

function snap.mousemoved(x, y, dx, dy)
  snap.gui.mouseMoved(x, y)
end

function snap.mousepressed(x, y, button, istouch, presses)
  snap.gui.mousePressed(x, y, button)
end

function snap.mousereleased(x, y, button, istouch, presses)
  snap.gui.mouseReleased(x, y, button)
end

function snap.keypressed(key, scancode, isrepeat)
  -- ctrl + alt + c = capture
  if (snap.keyboard.isDown("lctrl") and snap.keyboard.isDown("lalt") and key == "c") then
    snap.filesystem.write("capture", "")
    print(snap.filesystem.getSaveDirectory() .. "/capture created")
  end

  snap.gui.keyPressed(key)
end

function snap.keyreleased(key, scancode)
  snap.gui.keyReleased(key)
end

function snap.textinput(text)
  snap.gui.textInput(text)
end

function snap.wheelmoved(x, y)
  snap.gui.mouseWheelMoved(x, y)
end

function snap.quit()
  print("main thread received quit signal")

  startThreadChannel:push(false)
  startThreadChannel:push(false)

  thread:wait()
  snap.gui.shutdown()

  print("Stopping main thread.")
  return 1
end

snap.keyboard.setEnableTextInput(true)

local firstFrame = true
local commandBuffers = {}

function snap.draw()
  startThreadChannel:push(true)

  table.clear(commandBuffers)

  if firstFrame then
    table.insert(commandBuffers, snap.graphics.submitCommands())
    firstFrame = false
  end

  local gotBuffer = false
  local startTime = snap.timer.getTime()

  while not gotBuffer do
    if thread:getStatus() ~= "running" then
      print(thread:getError())
      snap.event.quit()
      return
    end
    if snap.timer.getTime() - startTime > 10 then
      error("Timeout")
    end

    local cmdBufferData = commandsChannel:demand(0.01)
    while cmdBufferData do
      for i, cmdBuffer in ipairs(cmdBufferData) do
        table.insert(commandBuffers, cmdBuffer)
      end
      cmdBufferData = commandsChannel:pop()
      gotBuffer = true
    end
  end

  return commandBuffers
end
