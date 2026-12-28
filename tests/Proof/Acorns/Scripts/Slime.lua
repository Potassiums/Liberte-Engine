-- Walks to and fro on its piece of ground. Whoever falls onto it makes it flat.
local Slime = {}
Slime.Values = { { "Speed", 1.5, Min = 0, Max = 10, Unit = "m/s" } }

function Slime:Create()
	self.Way = -1
	self.IsFlat = false
end

function Slime:FixedUpdate()
	if self.IsFlat then
		return
	end
	local at = self.Entity.WorldPosition
	local ground = { Layers = { "Ground" } }
	local isAtWall = Physics.CastRay(at + Vec3(0, 0.4, 0), Vec3(self.Way, 0, 0), 0.6, ground)
	local hasGround = Physics.CastRay(at + Vec3(self.Way * 0.5, 0.3, 0), Vec3(0, -1, 0), 0.6, ground)
	if isAtWall or not hasGround then
		self.Way = -self.Way
	end
	self.Entity.SpriteRenderer.IsFlippedX = self.Way < 0
	self.Entity.RigidBody.Velocity = Vec3(self.Way * self.Speed, 0, 0)
end

function Slime:Squash()
	self.IsFlat = true
	print("Squashed")
	self.Entity.RigidBody.Velocity = Vec3()
	self.Entity.SpriteAnimator.Playing = "Flat"
	Sound.Play("Sounds/Squash.wav", { Group = "Effects" })
	self:After(0.45, function()
		World.Spawn("Prefabs/Puff.prefab", self.Entity.WorldPosition + Vec3(0, 0.4, 0))
		self.Entity:Destroy()
	end)
end

return Slime
