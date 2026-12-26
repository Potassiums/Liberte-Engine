-- Is there only for as long as its pictures last.
local Puff = {}

function Puff:Update()
	if self.Entity.SpriteAnimator.HasEnded then
		self.Entity:Destroy()
	end
end

return Puff
