local function _get_active_scene()
  if __other_native.__native_scene == nil
  then
    return nil
  end

  return __other_native.__native_scene
end

local function _get_scene_clear_color(scene_handle)
  return __other_native.__scene_interface.get_scene_clear_color(scene_handle)
end
local function _set_scene_clear_color(scene_handle, r, g, b, a)
  __other_native.__scene_interface.set_scene_clear_color(scene_handle, r, g, b, a)
end
local function _set_scene_clear_color_vec4(scene_handle, color4)
  _set_scene_clear_color(scene_handle, color4.x, color4.y, color4.z, color4.w)
end
local function _set_scene_clear_color_vec3(scene_handle, color3)
  _set_scene_clear_color(scene_handle, color3.x, color3.y, color3.z, 1.0)
end
local function _set_scene_clear_color_gray(scene_handle, gray)
  _set_scene_clear_color(scene_handle, gray, gray, gray, 1.0)
end
local function _get_scene_clear_color(scene_handle)
  return __other_native.__scene_interface.get_scene_clear_color(scene_handle)
end

local function _get_object_name(scene_handle, native_id)
  return __other_native.__scene_interface.get_object_name(scene_handle, native_id)
end
local function _set_object_name(scene_handle, native_id, name)
  __other_native.__scene_interface.set_object_name(scene_handle, native_id, name)
end

local function _add_tag_to_object(scene_handle, native_id, tag)
  return __other_native.__scene_interface.add_tag_to_object(scene_handle, native_id, tag)
end
local function _remove_tag_from_object(scene_handle, native_id, tag)
  return __other_native.__scene_interface.remove_tag_from_object(scene_handle, native_id, tag)
end

local function _add_component_to_object(scene_handle, native_id, component_name)
  return __other_native.__scene_interface.add_component_to_object(scene_handle, native_id, component_name)
end
local function _remove_component_from_object(scene_handle, native_id, component_name)
  return __other_native.__scene_interface.remove_component_from_object(scene_handle, native_id, component_name)
end
local function _check_if_object_has_component(scene_handle, native_id, component_name)
  return __other_native.__scene_interface.check_if_object_has_component(scene_handle, native_id, component_name)
end

local function _attach_dotnet_behavior_to_object(scene_handle, native_id, behavior_type_name)
  return __other_native.__scene_interface.attach_dotnet_behavior_to_object(scene_handle, native_id, behavior_type_name)
end

local function _resolve_in_scene(target)
  --- scene overlay unless the caller explicitly asks for the debug overlay
  return target ~= DrawTarget.Debug
end

local function _attach_model_to_object(scene_handle, native_id, model_path)
  return __other_native.__scene_interface.attach_model_to_object(scene_handle, native_id, model_path)
end
local function _attach_camera_to_object(scene_handle, native_id)
  return __other_native.__scene_interface.attach_camera_to_object(scene_handle, native_id)
end
local function _attach_point_light_to_object(scene_handle, native_id, light)
  return __other_native.__scene_interface.attach_point_light_to_object(scene_handle, native_id, light)
end
local function _attach_direction_light_to_object(scene_handle, native_id, light)
  return __other_native.__scene_interface.attach_direction_light_to_object(scene_handle, native_id, light)
end

local _SceneInterface = {}
function _SceneInterface.GetActiveScene()
  return _get_active_scene()
end

function _SceneInterface.CreateSceneObject(name, position)
  if name == nil
  then
    error("Scene object name cannot be nil")
    return nil
  end

  local scene = _get_active_scene()
  if scene == nil
  then
    error("No active scene available to create scene object in")
    return nil
  end

  if position == nil
  then
    return scene.create_scene_object(name)
  else
    return scene.create_scene_object(name, position)
  end
end

function _SceneInterface.CreateParentedSceneObject(name, position, parent_id)
  if name == nil
  then
    error("Scene object name cannot be nil")
    return nil
  end

  local scene = _get_active_scene()
  if scene == nil
  then
    error("No active scene available to create scene object in")
    return nil
  end

  if parent_id == nil
  then
    return _SceneInterface.CreateSceneObject(name, position)
  else
    return scene.create_scene_object(name, position, parent_id)
  end
end

function _SceneInterface:new()
  local obj = {}
  setmetatable(obj, self)
  self.__index = self
  return obj
end

--- the scene that is the active one, wherever it is asked from: its Id, its Name and
--- whether it is Playing, as a copy. nil when no scene is the active one
function _SceneInterface:Active()
  local read = __other_native.__driver.active_scene
  if read == nil
  then
    return nil
  end
  return read()
end

--- 0, "" and false when no scene is the active one
function _SceneInterface:Id()
  local active = self:Active()
  return active ~= nil and active.Id or 0
end
function _SceneInterface:Name()
  local active = self:Active()
  return active ~= nil and active.Name or ""
end
function _SceneInterface:IsPlaying()
  local active = self:Active()
  return active ~= nil and active.Playing
end

--- the id of the project's scene that calls itself that (a scene's SceneName in
--- Other:Project():Scenes()), 0 when none does
function _SceneInterface:IdOf(name)
  local read = __other_native.__driver.scene_id
  if read == nil or type(name) ~= "string"
  then
    return 0
  end
  return read(name)
end

--- asks for the project's scene of that name (what the project calls it) to become the
--- active one. false when it was refused, and the log says why: there is no way there
--- from the scene that is active, there is no such scene, or a change is already waiting.
--- one that is taken happens after the frame, with the functions on the way out and in
function _SceneInterface:Change(name)
  local change = __other_native.__driver.change_scene
  if change == nil or type(name) ~= "string"
  then
    return false
  end
  return change(name)
end

--- asks for a scene an edge leads to from the active scene to be loaded, which an edge
--- that loads only when asked needs. false when it was refused, and the log says why: the
--- project has no such scene, or no edge leads to it
function _SceneInterface:Load(name)
  local load = __other_native.__driver.load_scene_named
  if load == nil or type(name) ~= "string"
  then
    return false
  end
  return load(name)
end

--- where the project's scene of that name is: "not-loaded", "loading", "loaded",
--- "unloading", "failed", or "unknown" when the project has no scene of that name
function _SceneInterface:StateOf(name)
  local state = __other_native.__driver.scene_state
  if state == nil or type(name) ~= "string"
  then
    return "unknown"
  end
  return state(name)
end

function _SceneInterface:GetNativeScenePointer()
  local scene_handle = _get_active_scene()
  if scene_handle == nil
  then
    error("No active scene available to get native pointer from")
    return nil
  end
  return scene_handle.__native_pointer
end

function _SceneInterface:CallInterfaceFunction(func, ...)
  local native_pointer = self:GetNativeScenePointer()
  if native_pointer == nil
  then
    error("No valid native scene handle available to call interface function")
    return nil
  end

  return func(native_pointer, ...)
end

function _SceneInterface:GetClearColor()
  return self:CallInterfaceFunction(_get_scene_clear_color)
end
function _SceneInterface:SetClearColor(r, g, b, a)
  self:CallInterfaceFunction(_set_scene_clear_color, r, g, b, a)
end
function _SceneInterface:SetClearColorVec4(color4)
  self:CallInterfaceFunction(_set_scene_clear_color_vec4, color4)
end
function _SceneInterface:SetClearColorVec3(color3)
  self:CallInterfaceFunction(_set_scene_clear_color_vec3, color3)
end
function _SceneInterface:SetClearColorGray(gray)
  self:CallInterfaceFunction(_set_scene_clear_color_gray, gray)
end


function _SceneInterface:GetObjectName(native_id)
  return self:CallInterfaceFunction(_get_object_name, native_id)
end
function _SceneInterface:SetObjectName(native_id, name)
  self:CallInterfaceFunction(_set_object_name, native_id, name)
end

function _SceneInterface:AddObjectTag(native_id, tag)
  return self:CallInterfaceFunction(_add_tag_to_object, native_id, tag)
end
function _SceneInterface:RemoveObjectTag(native_id, tag)
  return self:CallInterfaceFunction(_remove_tag_from_object, native_id, tag)
end

function _SceneInterface:AddComponentToObject(native_id, component_name)
  return self:CallInterfaceFunction(_add_component_to_object, native_id, component_name)
end
function _SceneInterface:RemoveComponentFromObject(native_id, component_name)
  return self:CallInterfaceFunction(_remove_component_from_object, native_id, component_name)
end
function _SceneInterface:CheckIfObjectHasComponent(native_id, component_name)
  return self:CallInterfaceFunction(_check_if_object_has_component, native_id, component_name)
end

function _SceneInterface:AttachModelToObject(native_id, model_path)
  return self:CallInterfaceFunction(_attach_model_to_object, native_id, model_path)
end
function _SceneInterface:AttachCameraToObject(native_id)
  return self:CallInterfaceFunction(_attach_camera_to_object, native_id)
end
function _SceneInterface:AttachPointLightToObject(native_id, light)
  return self:CallInterfaceFunction(_attach_point_light_to_object, native_id, light)
end
function _SceneInterface:AttachDirectionLightToObject(native_id, light)
  return self:CallInterfaceFunction(_attach_direction_light_to_object, native_id, light)
end

function _SceneInterface:AttachDotNetBehaviorToObject(native_id, behavior_type_name)
  return self:CallInterfaceFunction(_attach_dotnet_behavior_to_object, native_id, behavior_type_name)
end

--- immediate-mode draws: submit every frame the shape should be visible (e.g. from
--- OnSceneRender, which runs whether or not the scene is playing); target defaults to Scene
function _SceneInterface:DrawLine(a, b, color, target)
  __other_native.__scene_interface.draw_line(a, b, color, _resolve_in_scene(target))
end
function _SceneInterface:DrawTriangle(a, b, c, color, target)
  __other_native.__scene_interface.draw_triangle(a, b, c, color, _resolve_in_scene(target))
end
function _SceneInterface:DrawPoint(p, color, target)
  __other_native.__scene_interface.draw_point(p, color, _resolve_in_scene(target))
end

local _Scene = _SceneInterface:new()
return _Scene