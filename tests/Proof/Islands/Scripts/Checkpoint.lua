-- Whoever has been here comes back here.
local Checkpoint = {}

function Checkpoint:OnTouch(touch)
	local player = touch.Other and touch.Other.Name == "Player" and touch.Other:Script("Player")
	if player then
		player.Home = self.Entity.WorldPosition
	end
end

return Checkpoint
