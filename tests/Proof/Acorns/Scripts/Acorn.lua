-- Floats until the fox takes it.
local Acorn = {}

function Acorn:Create()
	self.Start = self.Entity.Transform.Position
end

function Acorn:Update()
	self.Entity.Transform.Position = self.Start + Vec3(0, math.sin(Game.Seconds() * 3 + self.Start.x) * 0.12, 0)
end

function Acorn:OnTouch(touch)
	if touch.Other and touch.Other.Name == "Fox" and self.Entity:IsAlive() then
		Sound.Play("Sounds/Acorn.wav", { Group = "Effects" })
		World.Spawn("Prefabs/Puff.prefab", self.Entity.WorldPosition)
		World.Find("Rules"):Script("Rules"):Collect()
		self.Entity:Destroy()
	end
end

return Acorn
