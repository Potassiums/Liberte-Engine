-- Burns when the fox has been here. Whoever falls after that comes back to it.
local Lantern = {}

function Lantern:OnTouch(touch)
	local fox = touch.Other and touch.Other:Script("Fox")
	if fox and not self.IsLit then
		self.IsLit = true
		self.Entity.SpriteRenderer.Frame = 1
		fox.Home = self.Entity.WorldPosition + Vec3(0, 0.1, 0)
		Sound.Play("Sounds/Lantern.wav", { Group = "Effects" })
	end
end

return Lantern
