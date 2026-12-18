local ffi = require("ffi")

Editor = {
  focussedCamera = nil,
  dockId = nil,
}

local function drawDockingWidget()
  ImGui.DockSpaceOverViewport(0, ImGui.GetMainViewport(), ImGui.ImGuiDockNodeFlags_PassthruCentralNode)

  Editor.dockId = ImGui.GetID_Str("DockSpace")
end

function Editor.drawGUI()
  drawDockingWidget()
end
