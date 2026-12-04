--- waiting, as Other's own functions: Other:After(2, f), Other:Start(f) and, inside what
--- Start began, Other:Wait(2). the scene's time is what is counted, so a paused scene
--- holds its waits; the forms named Unscaled count the real time. the play's end takes
--- every wait a play began, and the state's end takes the rest
local _Waits = {}

--- the engine's end of it, or an error for whoever called: user is how far up they are
local function _native(name, user)
  local waits = __other_native.__waits
  if waits == nil
  then
    error(string.format("Other:%s does nothing here: there is nothing to wait on outside a project's Lua", name), user + 1)
  end
  return waits
end

local function _running(name, user)
  local running, is_main = coroutine.running()
  if running == nil or is_main
  then
    error(string.format("Other:%s was called outside a coroutine; begin one with Other:Start(function)", name), user + 1)
  end
  return running
end

local function _step(running, ...)
  local went, problem = coroutine.resume(running, ...)
  if not went
  then
    OtherLog.Error(debug.traceback(running, string.format("A coroutine begun with Other:Start failed: %s", tostring(problem))))
  end
end

--- stops the coroutine that calls it until the wait is due
local function _sleep(name, seconds, unscaled)
  local running = _running(name, 3)
  if type(seconds) ~= "number"
  then
    error(string.format("Other:%s takes a number of seconds", name), 3)
  end
  local wait = _native(name, 3).after(seconds, false, unscaled, function() _step(running) end)
  if wait == 0
  then
    error(string.format("Other:%s was given %s seconds, which is no time to wait", name, tostring(seconds)), 3)
  end
  coroutine.yield()
end

local function _timer(name, seconds, repeats, unscaled, called)
  if type(seconds) ~= "number" or type(called) ~= "function"
  then
    error(string.format("Other:%s takes a number of seconds and a function to call", name), 3)
  end
  local wait = _native(name, 3).after(seconds, repeats, unscaled, called)
  if wait == 0
  then
    error(string.format("Other:%s was given %s seconds, which is no time to wait", name, tostring(seconds)), 3)
  end
  return wait
end

--- runs body as a coroutine, as far as its first wait, and gives the coroutine. what
--- follows body is handed to it
function _Waits:Start(body, ...)
  if type(body) ~= "function"
  then
    error("Other:Start takes a function to run", 2)
  end
  local running = coroutine.create(body)
  _step(running, ...)
  return running
end

--- inside what Start began: goes on after that many seconds of the scene's time
function _Waits:Wait(seconds)
  _sleep("Wait", seconds, false)
end

--- the same by the real time, whatever the scene's does
function _Waits:WaitUnscaled(seconds)
  _sleep("WaitUnscaled", seconds, true)
end

function _Waits:NextFrame()
  _sleep("NextFrame", 0, true)
end

--- goes on once the asset is loaded or has failed, and says which: true when loaded
function _Waits:WaitFor(asset)
  _running("WaitFor", 2)
  local assets = _Meta:Assets()
  while not assets:Loaded(asset) and not assets:Failed(asset)
  do
    _sleep("WaitFor", 0, true)
  end
  return assets:Loaded(asset)
end

--- calls a function once, that many seconds from now. what comes back cancels it
function _Waits:After(seconds, called)
  local wait = _timer("After", seconds, false, false, called)
  return wait
end

--- calls a function each time that many seconds pass, at most once a frame
function _Waits:Every(seconds, called)
  local wait = _timer("Every", seconds, true, false, called)
  return wait
end

function _Waits:AfterUnscaled(seconds, called)
  local wait = _timer("AfterUnscaled", seconds, false, true, called)
  return wait
end

function _Waits:EveryUnscaled(seconds, called)
  local wait = _timer("EveryUnscaled", seconds, true, true, called)
  return wait
end

--- calls a function each frame a scene plays, with the scene's delta. any number of them
function _Waits:OnUpdate(called)
  if type(called) ~= "function"
  then
    error("Other:OnUpdate takes a function to call each frame", 2)
  end
  local wait = _native("OnUpdate", 2).each_frame(called)
  return wait
end

--- ends what After, Every or OnUpdate began. false when it was over already
function _Waits:Cancel(wait)
  local waits = __other_native.__waits
  if waits == nil or type(wait) ~= "number" or wait == 0
  then
    return false
  end
  return waits.cancel(wait)
end

return _Waits
