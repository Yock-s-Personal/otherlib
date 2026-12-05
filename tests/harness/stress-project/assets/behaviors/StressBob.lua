--- turns its object: a little work every frame, in Lua
local StressBob = Other.Behavior()

StressBob.turn_speed = 120.0

function StressBob:OnUpdate(delta)
  self.object:Turn(Vec3.new(0, 1, 0), self.turn_speed * delta)
end

return StressBob
