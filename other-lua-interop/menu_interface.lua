local _Menus = {}

--- path names the menu and any menus inside it, "File/Project"; they are made as they
--- are first named. what comes back takes the item out again, and is 0 when it was not added
function _Menus:Add(path, label, action)
  if type(path) ~= "string" or path == "" or type(label) ~= "string" or label == ""
  then
    OtherLog.Error("A menu item needs the path of its menu and a label.")
    return 0
  end
  if type(action) ~= "function"
  then
    OtherLog.Error(string.format("The menu item '%s/%s' was not added: its action is not a function.", path, label))
    return 0
  end

  local add = __other_native.__driver.add_menu_item
  if add == nil
  then
    return 0
  end
  return add(path, label, action)
end

function _Menus:Remove(item)
  local remove = __other_native.__driver.remove_menu_item
  if remove == nil or type(item) ~= "number" or item == 0
  then
    return false
  end
  return remove(item)
end

--- a menu written as a table: a list of items, each a Name with an Action, or a Name with
--- SubItems that are a list of the same. what comes back is every item that was added
function _Menus:AddMenu(path, items)
  local added = {}
  for _, item in ipairs(items)
  do
    if item.SubItems ~= nil
    then
      for _, inner in ipairs(self:AddMenu(path .. "/" .. item.Name, item.SubItems))
      do
        table.insert(added, inner)
      end
    elseif item.Action ~= nil
    then
      local id = self:Add(path, item.Name, item.Action)
      if id ~= 0
      then
        table.insert(added, id)
      end
    else
      OtherLog.Warn(string.format("The menu item '%s/%s' has neither an action nor items of its own.", path, tostring(item.Name)))
    end
  end
  return added
end

return _Menus
