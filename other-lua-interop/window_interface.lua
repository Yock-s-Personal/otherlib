local _Windows = {}

function _Windows:Open(name) _Meta:Driver():OpenWindow(name) end
function _Windows:Close(name) _Meta:Driver():CloseWindow(name) end

function _Windows:IsOpen(name)
  local is_open = __other_native.__driver.is_window_open
  if is_open == nil or type(name) ~= "string"
  then
    return false
  end
  return is_open(name)
end

--- every window there is, as a list of Name and Open. empty where no UI is drawn
function _Windows:All()
  local read = __other_native.__driver.windows
  if read == nil
  then
    return {}
  end
  return read()
end

return _Windows
