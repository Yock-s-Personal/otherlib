--- every object Lua holds is one table of the same make, whether it was made here or
--- given back by a function of the scene (FindObject): its native_id, its Transform and
--- its Scripts, and the functions below
local _SceneObjectInterface = {}
_SceneObjectInterface.__index = _SceneObjectInterface

local function _object_of(native_id)
  return __other_native.__components.object(native_id)
end

function _SceneObjectInterface:new(name, position)
  local obj = _object_of(Other:Scene().CreateSceneObject(name, position))
  if name ~= nil
  then
    Other:Scene():SetObjectName(obj.native_id, name)
  end
  return obj
end

function _SceneObjectInterface:new_parented(name, position, parent_id)
  local obj = _object_of(Other:Scene().CreateParentedSceneObject(name, position, parent_id))
  if name ~= nil
  then
    Other:Scene():SetObjectName(obj.native_id, name)
  end
  return obj
end

function _SceneObjectInterface:AttachBehavior(behavior_type_name)
  Other:Scene():AttachDotNetBehaviorToObject(self.native_id, behavior_type_name)
end

--- this object's behaviour written in Lua, by its name: its own table, nil when it has none
function _SceneObjectInterface:GetBehavior(name)
  return Other._behaviors.of(self.native_id, name)
end
--- a behaviour of either language, by the name a scene's file has for it: "Spin",
--- "lua:Spin", "C#:Spin". false when the object is gone
function _SceneObjectInterface:AddBehavior(name)
  return Other._behaviors.add(self.native_id, name)
end
function _SceneObjectInterface:RemoveBehavior(name)
  return Other._behaviors.remove(self.native_id, name)
end

--- a component by the name the code has for it, with or without "_component": "physics".
--- any the engine describes. Get gives it where it is: a field read of what it gives is
--- read from the scene, and one given is written there. nil when the object has none
function _SceneObjectInterface:Get(component_name)
  return __other_native.__components.get(self, component_name)
end
function _SceneObjectInterface:GetComponent(component_name)
  return __other_native.__components.get(self, component_name)
end
function _SceneObjectInterface:Has(component_name)
  return __other_native.__components.has(self, component_name)
end
--- gives the component as Get does, nil when it could not be added
function _SceneObjectInterface:AddComponent(component_name)
  return __other_native.__components.add(self, component_name)
end
--- false when it stayed: the object has none, or another of its components needs it
function _SceneObjectInterface:RemoveComponent(component_name)
  return __other_native.__components.remove(self, component_name)
end


function _SceneObjectInterface:GetId()
  return self.native_id
end
function _SceneObjectInterface:Name()
  return Other:Scene():GetObjectName(self.native_id)
end
function _SceneObjectInterface:SetName(name)
  Other:Scene():SetObjectName(self.native_id, name)
end
function _SceneObjectInterface:AddTag(tag)
  Other:Scene():AddObjectTag(self.native_id, tag)
end
function _SceneObjectInterface:RemoveTag(tag)
  Other:Scene():RemoveObjectTag(self.native_id, tag)
end

function _SceneObjectInterface:AttachModel(model_path)
  return Other:Scene():AttachModelToObject(self.native_id, model_path)
end
function _SceneObjectInterface:AttachCamera()
  return Other:Scene():AttachCameraToObject(self.native_id)
end
function _SceneObjectInterface:AttachPointLight(pl)
  return Other:Scene():AttachPointLightToObject(self.native_id, pl)
end
function _SceneObjectInterface:AttachDirectionLight(dl)
  return Other:Scene():AttachDirectionLightToObject(self.native_id, dl)
end

return _SceneObjectInterface