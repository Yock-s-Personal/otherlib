local _Events = {}

--- handler is called with the event's data each time the event is raised: a number, a
--- yes or no, a text, a vector, a quaternion, a table of such values by their names, or
--- nil for an event that carries nothing Lua has a value for. in a table an object and an
--- asset are their ids. what comes back stops the listening, and is 0 when nothing listens
function _Events:On(event_name, handler)
  if type(event_name) ~= "string" or event_name == "" or type(handler) ~= "function"
  then
    OtherLog.Error("Listening to an event needs the event's name and a function to call.")
    return 0
  end

  local listen = __other_native.__events.listen
  if listen == nil
  then
    OtherLog.Error(string.format("The event '%s' is not listened to: there are no events to listen on here.", event_name))
    return 0
  end
  return listen(event_name, handler)
end

function _Events:Off(listener)
  local stop = __other_native.__events.stop
  if stop == nil or type(listener) ~= "number" or listener == 0
  then
    return false
  end
  return stop(listener)
end

--- raises an event. its data is nothing, a yes or no, a number, a text, a vector, a
--- quaternion, or a table of such values by name, which each listener is given as one
function _Events:Trigger(event_name, data)
  local trigger = __other_native.__events.trigger
  if trigger ~= nil
  then
    return trigger(event_name, data)
  end
  _Meta:Driver().TriggerEvent(event_name, data)
end

return _Events
