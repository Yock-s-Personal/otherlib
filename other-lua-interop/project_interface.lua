local _Project = {}

local function _read()
  local read = __other_native.__driver.project_info
  if read == nil
  then
    return { Loaded = false, Name = "", File = "", Folder = "", StartingScene = "", Scenes = {}, LuaFiles = {} }
  end
  return read()
end

--- everything about the open project at once, as a copy: changing it changes nothing.
--- Loaded, Name, File, Folder, StartingScene, Scenes (a list of Name, SceneName, Path, Id,
--- Loaded, Active, Starting) and LuaFiles (a list of paths)
function _Project:Info() return _read() end

function _Project:IsLoaded() return _read().Loaded end
function _Project:Name() return _read().Name end
function _Project:File() return _read().File end
function _Project:Folder() return _read().Folder end
function _Project:StartingScene() return _read().StartingScene end
function _Project:Scenes() return _read().Scenes end
function _Project:LuaFiles() return _read().LuaFiles end

--- one of the project's scenes, by what the project calls it or by what the scene calls
--- itself. nil when the project has no scene of that name
function _Project:Scene(name)
  for _, scene in ipairs(_read().Scenes)
  do
    if scene.Name == name or scene.SceneName == name
    then
      return scene
    end
  end
  return nil
end

--- asks for the project at a path to be opened, as the console's 'project --load' does
function _Project:Load(path)
  if type(path) ~= "string" or path == ""
  then
    OtherLog.Error("Opening a project needs the path of its file or its folder.")
    return
  end
  _Meta:Driver().TriggerEvent("project.load", { project_name = nil, project_path = path })
end

return _Project
