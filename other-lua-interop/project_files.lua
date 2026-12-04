--- how a project's Lua files are run, and how one of them uses another. run in a
--- project's own Lua state and no other
local _native = __other_native.__project

--- what each file returned, by its path: a file runs once for a state however it is reached
local _results = {}
local _running = {}

local function _read(path, shown)
  local file, problem = io.open(path, "rb")
  if file == nil
  then
    return nil, string.format("'%s' cannot be opened: %s", shown, tostring(problem))
  end

  local text = file:read("a")
  file:close()
  --- a byte order mark is not Lua
  if text:sub(1, 3) == "\xEF\xBB\xBF"
  then
    text = text:sub(4)
  end
  return load(text, "@" .. shown)
end

local function _run(path, shown, ...)
  if _results[path] ~= nil
  then
    return _results[path]
  end
  if _running[path]
  then
    error(string.format("'%s' is asked for while it is still running: two files ask for each other", shown), 0)
  end

  local chunk, problem = _read(path, shown)
  if chunk == nil
  then
    error(problem, 0)
  end

  _running[path] = true
  local result = chunk(...)
  _running[path] = nil
  if result == nil
  then
    result = true
  end
  _results[path] = result
  return result
end

--- the engine's own files were loaded by the bridge under their names. they are found
--- last, so a file of the project that has one of those names is the project's
local _engine = {}
for name, module in pairs(package.loaded)
do
  if _native.find_engine_module(name) ~= nil
  then
    _engine[name] = module
  end
end
for name, _ in pairs(_engine)
do
  package.loaded[name] = nil
end

local function _search_project(name)
  local path, shown = _native.find_module(name)
  if path == nil
  then
    return shown
  end
  return function(...) return _run(path, shown, ...) end, path
end

local function _search_engine(name)
  if _engine[name] ~= nil
  then
    return function() return _engine[name] end, name
  end

  local path = _native.find_engine_module(name)
  if path == nil
  then
    return string.format("\n\tno file '%s.lua' in the engine's Lua folder", name)
  end
  return function(...) return _run(path, name .. ".lua", ...) end, path
end

--- nowhere else: not the working directory and not the machine's own Lua folders
package.path = ""
package.cpath = ""
package.searchers = { package.searchers[1], _search_project, _search_engine }

--- a file of a behaviours folder: run as any file of the project is, and what it gave
--- back is the behaviour, named as its file is where its call said no name
function __run_behavior_file(path, shown, name)
  local ran, result = pcall(_run, path, shown)
  if not ran
  then
    return false, tostring(result)
  end
  return Other._behaviors.register(result, name, shown)
end

function __run_project_file(path, shown)
  local ran, problem = pcall(_run, path, shown)
  if ran
  then
    return true, ""
  end
  return false, tostring(problem)
end
