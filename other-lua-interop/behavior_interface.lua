--- a behaviour written in Lua: a file of a project's behaviours folder that gives back the
--- table Other.Behavior() gave it. its plain values are its saved fields, its functions
--- are its callbacks and what takes a message, and each object that has it has a table
--- of its own that looks things up in the file's. the engine reaches all of it through
--- the functions at the end, which are what its Lua runtime calls
local _Behaviors = {}

--- the same list in the same order as behavior_callback in script/behavior.hpp
local _callbacks = {
  "OnAwake", "OnEnable", "OnStart", "OnFixedUpdate", "OnUpdate", "OnLateUpdate", "OnRender",
  "OnCollisionEnter", "OnCollisionExit", "OnTriggerEnter", "OnTriggerExit", "OnJointBreak",
  "OnDisable", "OnDestroy",
}
local _first_contact = 7
local _last_contact = 10

local _types = {
  float = true, int = true, bool = true, text = true,
  vec2 = true, vec3 = true, vec4 = true, quat = true,
  object = true, asset = true, enum = true, list = true, struct = true,
}
--- what `fields` may call a value that Lua itself holds as something plainer
local _held_as = { int = "float", enum = "text", asset = "text" }

--- a behaviour by the table its file was given, and by its name once the file has run
local _info = setmetatable({}, { __mode = "k" })
local _modules = {}
local _names = {}
--- what each object's behaviour is: its table, its file's, the object, its timers
local _records = {}
local _ids = setmetatable({}, { __mode = "k" })
local _last_record = 0

local function _native()
  local native = __other_native.__behaviors
  if native == nil
  then
    error("Lua behaviours are a project's: there are none outside a project's Lua", 3)
  end
  return native
end

local function _object(id)
  if id == nil or id == 0 or __other_native.__components == nil
  then
    return nil
  end
  return __other_native.__components.object(id)
end

local function _copy(value)
  if type(value) ~= "table" or value.native_id ~= nil
  then
    return value
  end
  local copied = {}
  for key, inside in pairs(value)
  do
    copied[key] = _copy(inside)
  end
  return copied
end

local function _declare(info, name, value)
  if not info.declared[name]
  then
    info.declared[name] = true
    info.order[#info.order + 1] = name
  end
  rawset(info.store, name, value)
end

--- what every behaviour's table has under what its file wrote
local _Base = {}
_Base.__index = _Base

--- a field's value and what `fields` says of it in one line:
--- Spin:Field("target", nil, { type = "object" })
function _Base:Field(name, value, entry)
  local info = _info[self]
  if info == nil
  then
    error("Field is a function of the table Other.Behavior() gave, called as the file is read", 2)
  end
  if type(name) ~= "string" or name == ""
  then
    error("Field takes the field's name, its value, and what `fields` says of it", 2)
  end
  if entry ~= nil and type(entry) ~= "table"
  then
    error(string.format("what `fields` says of '%s' is a table: { type = \"object\" }", name), 2)
  end

  _declare(info, name, value)
  if entry ~= nil
  then
    local fields = rawget(info.store, "fields")
    if type(fields) ~= "table"
    then
      fields = {}
      rawset(info.store, "fields", fields)
    end
    fields[name] = entry
  end
end

local function _record_of(behavior, asked)
  local record = _records[_ids[behavior] or 0]
  if record == nil
  then
    error(string.format("%s is asked of an object's behaviour: self:%s(...)", asked, asked), 3)
  end
  return record
end

local function _cancel_timers(record)
  for id, _ in pairs(record.timers)
  do
    Other:Cancel(id)
  end
  record.timers = {}
end

function _Base:SetEnabled(on)
  local record = _record_of(self, "SetEnabled")
  _native().set_enabled(record.object_id, record.engine_name, on == true)
end

--- a call after some seconds of the scene's time, and one every so often, that end when
--- this behaviour is switched off or goes. the function is handed the behaviour
function _Base:After(seconds, called)
  local record = _record_of(self, "After")
  local id
  id = Other:After(seconds, function()
    record.timers[id] = nil
    called(self)
  end)
  record.timers[id] = true
  return id
end

function _Base:Every(seconds, called)
  local record = _record_of(self, "Every")
  local id = Other:Every(seconds, function() called(self) end)
  record.timers[id] = true
  return id
end

--- Other.Behavior() and Other.Behavior("Spin"); with a colon it is the same call
function _Behaviors.Behavior(first, second)
  local name = first
  if type(first) == "table"
  then
    name = second
  end
  if name ~= nil and (type(name) ~= "string" or name:match("^[%w_%-%.]+$") == nil)
  then
    error("Other.Behavior takes the behaviour's name, of letters, digits, '_', '-' and '.', or nothing for its file's name", 2)
  end

  local store = setmetatable({}, _Base)
  local info = { store = store, order = {}, declared = {}, name = name, instance_meta = { __index = store } }
  local behavior = setmetatable({}, {
    __index = store,
    --- every name set on it is seen, one set to nil too, in the order the file wrote them
    __newindex = function(_, key, value) _declare(info, key, value) end,
    __pairs = function() return next, store, nil end,
  })
  _info[behavior] = info
  return behavior
end

local function _kind_of(value)
  local held = type(value)
  if held == "number"
  then
    return "float"
  elseif held == "boolean"
  then
    return "bool"
  elseif held == "string"
  then
    return "text"
  elseif held == "userdata"
  then
    return _native().kind_of(value)
  elseif held == "table"
  then
    if value.native_id ~= nil
    then
      return "object"
    elseif next(value) == nil
    then
      return nil
    elseif #value > 0
    then
      return "list"
    end
    return "struct"
  end
  return nil
end

--- what one field is, for the engine: nil, with a line added to warnings, for one that
--- cannot be told. named is how a warning names it: a struct's field has its struct before it
local function _describe_one(name, named, value, entry, file, warnings)
  local function warn(text, ...)
    warnings[#warnings + 1] = string.format("%s: " .. text, file, ...)
  end

  if entry ~= nil and type(entry) ~= "table"
  then
    warn("what `fields` says of '%s' is not a table. Write `%s = { type = \"object\" }`.", named, name)
    entry = nil
  end
  entry = entry or {}

  local said = entry.type
  if said ~= nil and not _types[said]
  then
    warn("`fields` says '%s' is a '%s', which is none of: float, int, bool, text, vec2, vec3, vec4, quat, object, asset, enum, list, struct.", named, tostring(said))
    said = nil
  end

  local kind = _kind_of(value)
  if said == nil and kind == nil
  then
    if value == nil
    then
      warn("'%s' begins as nil and `fields` does not say what it is. Add `%s = { type = \"object\" }`.", named, name)
    elseif type(value) == "table"
    then
      warn("'%s' begins as an empty table and `fields` does not say what it holds. Add `%s = { type = \"list\", of = \"float\" }`.", named, name)
    else
      warn("'%s' begins as a %s, which is nothing a field can hold.", named, type(value))
    end
    return nil
  end
  if said ~= nil and kind ~= nil and said ~= kind and _held_as[said] ~= kind
  then
    warn("'%s' begins as a %s and `fields` says it is a '%s'. One of them is to change.", named, kind, said)
  end

  local described = {
    name = name,
    kind = said or kind,
    label = entry.label,
    tooltip = entry.tooltip,
    group = entry.group,
    min = entry.min,
    max = entry.max,
    read_only = entry.read_only == true,
  }
  if described.kind == "enum"
  then
    if type(entry.values) ~= "table" or #entry.values == 0
    then
      warn("'%s' is an enum and `fields` does not say its values. Add `values = { \"IDLE\", \"RUN\" }` to its entry.", named)
      return nil
    end
    described.values = {}
    for _, member in ipairs(entry.values)
    do
      described.values[#described.values + 1] = tostring(member)
    end
  elseif described.kind == "asset"
  then
    described.asset_kind = entry.kind
  elseif described.kind == "list"
  then
    local first = nil
    if type(value) == "table"
    then
      first = value[1]
    end
    local of = nil
    if entry.of ~= nil
    then
      of = { type = entry.of, kind = entry.kind, values = entry.values }
    end
    if of == nil and first == nil
    then
      warn("'%s' is a list and `fields` does not say of what. Add `of = \"object\"` to its entry.", named)
      return nil
    end
    described.element = _describe_one("", named .. "[]", first, of, file, warnings)
    if described.element == nil
    then
      return nil
    end
  elseif described.kind == "struct"
  then
    if type(value) ~= "table"
    then
      warn("'%s' is a struct and begins as no table. Write `%s = { ... }` with what it holds.", named, name)
      return nil
    end
    --- Lua keeps no order for a table's names: a struct's fields are in the alphabet's
    local inside = {}
    for key, held in pairs(value)
    do
      if type(key) == "string" and type(held) ~= "function"
      then
        inside[#inside + 1] = key
      end
    end
    table.sort(inside)
    described.fields = {}
    for _, key in ipairs(inside)
    do
      local of_field = nil
      if type(entry.fields) == "table"
      then
        of_field = entry.fields[key]
      end
      local one = _describe_one(key, named .. "." .. key, value[key], of_field, file, warnings)
      if one ~= nil
      then
        described.fields[#described.fields + 1] = one
      end
    end
  end
  return described
end

local function _describe(info)
  local file = info.shown:match("([^/\\]+)$") or info.shown
  local warnings = {}
  local described = {}
  local entries = rawget(info.store, "fields")
  if entries ~= nil and type(entries) ~= "table"
  then
    warnings[#warnings + 1] = string.format("%s: `fields` is a table of what each field is, by the field's name, and was given a %s.", file, type(entries))
    entries = nil
  end
  entries = entries or {}

  local is_field = {}
  for _, name in ipairs(info.order)
  do
    local value = rawget(info.store, name)
    if type(name) == "string" and name ~= "fields" and type(value) ~= "function"
    then
      is_field[name] = true
      local one = _describe_one(name, name, value, entries[name], file, warnings)
      if one ~= nil
      then
        described[#described + 1] = one
      end
    end
  end

  local stray = {}
  for name, _ in pairs(entries)
  do
    if not is_field[name]
    then
      stray[#stray + 1] = tostring(name)
    end
  end
  table.sort(stray)
  for _, name in ipairs(stray)
  do
    warnings[#warnings + 1] = string.format("%s: `fields` has an entry for '%s' and the behaviour has no field of that name. Give it a value, as `%s = nil`, or take the entry out.", file, name, name)
  end
  return described, warnings
end

--- what the engine calls, by id where it is one object's behaviour

--- a file of a behaviours folder has run: what it gave back is the behaviour, named as
--- its call said or as its file is. true, or false and why it is none
function _Behaviors.register(result, stem, shown)
  local info = _info[result]
  if info == nil
  then
    return false, string.format("'%s' is in a behaviours folder and gave back no behaviour: it ends with `return` and the table Other.Behavior() gave it", shown)
  end
  if info.shown ~= nil
  then
    return false, string.format("'%s' gave back the behaviour '%s' gave back: a behaviour is one file's", shown, info.shown)
  end

  local name = info.name or stem
  if _modules[name] ~= nil
  then
    return false, string.format("'%s' and '%s' are both the behaviour '%s': one of them says another name in Other.Behavior(\"...\")", _modules[name].shown, shown, name)
  end
  info.name = name
  info.shown = shown
  info.described, info.warnings = _describe(info)
  _modules[name] = info
  _names[#_names + 1] = name
  for _, warning in ipairs(info.warnings)
  do
    OtherLog.Warn("[PROJECT] Lua: " .. warning)
  end
  return true, ""
end

function _Behaviors.has(name)
  return _modules[name] ~= nil
end

function _Behaviors.names()
  return _names
end

function _Behaviors.warnings(name)
  local module = _modules[name]
  if module == nil
  then
    return {}
  end
  return module.warnings
end

--- 0 when there is no behaviour of that name
function _Behaviors.create(name)
  local module = _modules[name]
  if module == nil
  then
    return 0
  end

  local behavior = setmetatable({}, module.instance_meta)
  --- a table a field begins as is each object's own, and not the file's shared by all
  for _, field in ipairs(module.described)
  do
    if field.kind == "list" or field.kind == "struct"
    then
      behavior[field.name] = _copy(rawget(module.store, field.name))
    end
  end
  behavior.enabled = true

  _last_record = _last_record + 1
  _records[_last_record] = { behavior = behavior, module = module, timers = {}, object_id = 0, engine_name = name }
  _ids[behavior] = _last_record
  return _last_record
end

function _Behaviors.destroy(id)
  local record = _records[id]
  if record ~= nil
  then
    _cancel_timers(record)
    _ids[record.behavior] = nil
    _records[id] = nil
  end
end

--- a bit for each callback the file wrote, -1 when there is no such behaviour
function _Behaviors.attach(id, object_id, engine_name)
  local record = _records[id]
  if record == nil
  then
    return -1
  end
  record.object_id = object_id
  record.engine_name = engine_name
  record.behavior.object = _object(object_id)

  local written = 0
  for index, callback in ipairs(_callbacks)
  do
    if type(record.module.store[callback]) == "function"
    then
      written = written | (1 << (index - 1))
    end
  end
  return written
end

function _Behaviors.detach(id)
  local record = _records[id]
  if record ~= nil
  then
    _cancel_timers(record)
  end
end

function _Behaviors.set_enabled(id, enabled)
  local record = _records[id]
  if record ~= nil
  then
    record.behavior.enabled = enabled
    if not enabled
    then
      _cancel_timers(record)
    end
  end
end

--- the engine calls this protected, with Lua's traceback as what an error is said with:
--- the callback is called straight, and one that raises an error is told to `failed`
function _Behaviors.call(id, callback, first, second, third)
  local record = _records[id]
  if record == nil
  then
    return
  end
  local called = record.behavior[_callbacks[callback + 1]]
  if type(called) ~= "function"
  then
    return
  end
  if callback >= _first_contact and callback <= _last_contact
  then
    first = _object(first)
  end
  called(record.behavior, first, second, third)
end

--- a callback raised an error: it is said here, with the behaviour's name
function _Behaviors.failed(id, callback, problem)
  local record = _records[id]
  local name = "?"
  if record ~= nil
  then
    name = record.engine_name
  end
  OtherLog.Error(string.format("The Lua behavior '%s' failed in %s: %s", name, tostring(_callbacks[callback + 1]), tostring(problem)))
end

--- true when the file wrote a function of the message's name and it took it
function _Behaviors.message(id, name, value)
  local record = _records[id]
  if record == nil
  then
    return false
  end
  local taker = rawget(record.module.store, name)
  if type(taker) ~= "function"
  then
    return false
  end

  local went, problem = xpcall(taker, debug.traceback, record.behavior, value)
  if not went
  then
    OtherLog.Error(string.format("The Lua behavior '%s' failed taking the message '%s': %s", record.engine_name, name, tostring(problem)))
  end
  return went
end

--- the object's behaviour's own table, and what its fields are
function _Behaviors.behavior(id)
  local record = _records[id]
  if record == nil
  then
    return nil
  end
  return record.behavior
end

function _Behaviors.described(id)
  local record = _records[id]
  if record == nil
  then
    return nil
  end
  return record.module.described
end

--- for a script: the Lua behaviour of that name on an object, nil when it has none
function _Behaviors.of(object_id, name)
  if type(name) ~= "string"
  then
    error("GetBehavior takes the behaviour's name", 3)
  end
  local record = _records[_native().find(object_id, name)]
  if record == nil
  then
    return nil
  end
  return record.behavior
end

function _Behaviors.add(object_id, name)
  return _native().add(object_id, name)
end

function _Behaviors.remove(object_id, name)
  return _native().remove(object_id, name)
end

return _Behaviors
