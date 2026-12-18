function ImGui.ButtonRight(name, size)
  local style = ImGui.style
  local width = size and size.x or (ImGui.CalcTextSize(name).x + style.FramePadding.x * 2)
  local widthNeeded = width + style.ItemSpacing.x
  ImGui.SetCursorPosX(ImGui.GetCursorPos().x + ImGui.GetContentRegionAvail().x - widthNeeded)
  return ImGui.Button(name, size)
end

function ImGui.TextRight(name)
  local style = ImGui.style
  local width = ImGui.CalcTextSize(name).x + style.FramePadding.x * 2
  local widthNeeded = width + style.ItemSpacing.x
  ImGui.SetCursorPosX(ImGui.GetCursorPos().x + ImGui.GetContentRegionAvail().x - widthNeeded)
  return ImGui.Text(name)
end

function ImGui.TextCentered(name)
  local style = ImGui.style
  local width = ImGui.CalcTextSize(name).x + style.FramePadding.x * 2
  local widthNeeded = width + style.ItemSpacing.x
  ImGui.SetCursorPosX(ImGui.GetCursorPos().x + (ImGui.GetContentRegionAvail().x - widthNeeded) / 2)
  return ImGui.Text(name)
end

function snap.gui.InputFloat(name, value, step, stepFast, format, flags)
  value = snap.math.tempFloat1(value)
  local changed = ImGui.InputFloat(name, value, step, stepFast, format, flags)
  return value[0], changed
end

function snap.gui.InputInt(name, value, step, stepFast, flags)
  value = snap.math.tempInt1(value)
  local changed = ImGui.InputInt(name, value, step, stepFast, flags)
  return value[0], changed
end

function snap.gui.InputFloat2(name, value, step, stepFast)
  value = snap.math.tempFloat2(unpack(value))
  local changed = ImGui.InputFloat2(name, value, step, stepFast)
  return value[0], value[1], changed
end

function snap.gui.InputFloat3(name, value, step, stepFast)
  value = snap.math.tempFloat3(unpack(value))
  local changed = ImGui.InputFloat3(name, value, step, stepFast)
  return value[0], value[1], value[2], changed
end

function snap.gui.InputFloat4(name, value, step, stepFast)
  value = snap.math.tempFloat4(unpack(value))
  local changed = ImGui.InputFloat4(name, value, step, stepFast)
  return value[0], value[1], value[2], value[3], changed
end

function snap.gui.Checkbox(name, value)
  local temp = snap.math.tempBool1(value)
  local changed = ImGui.Checkbox(name, temp)
  return temp[0], changed
end

function snap.gui.DragFloat1(name, value, speed, min, max, format, flags)
  value = snap.math.tempFloat1(value)
  local changed = ImGui.DragFloat(name, value, speed, min, max, format, flags)
  return value[0], changed
end

function snap.gui.DragFloat2(name, value, speed, min, max, format, flags)
  value = snap.math.tempFloat2(unpack(value))
  local changed = ImGui.DragFloat2(name, value, speed, min, max, format, flags)
  return value[0], value[1], changed
end

function snap.gui.DragFloat3(name, value, speed, min, max, format, flags)
  value = snap.math.tempFloat3(unpack(value))
  local changed = ImGui.DragFloat3(name, value, speed, min, max, format, flags)
  return value[0], value[1], value[2], changed
end

function snap.gui.DragFloat4(name, value, speed, min, max, format, flags)
  value = snap.math.tempFloat4(unpack(value))
  local changed = ImGui.DragFloat4(name, value, speed, min, max, format, flags)
  return value[0], value[1], value[2], value[3], changed
end
