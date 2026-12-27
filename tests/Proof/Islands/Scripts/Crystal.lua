-- Floats and turns until the player takes it.
local Crystal = {}

function Crystal:Create()
	self.Start = self.Entity.Transform.Position
	self.Shift = self.Start.x + self.Start.z -- So that they do not all move alike.
end

function Crystal:Update()
	local time = Game.Seconds() + self.Shift
	self.Entity.Transform.Position = self.Start + Vec3(0, math.sin(time * 2) * 0.12, 0)
	self.Entity.Transform.Rotation = Rotation.Degrees(0, time * 70, 0)
end

function Crystal:OnTouch(touch)
	if not touch.Other or touch.Other.Name ~= "Player" or not self.Entity:IsAlive() then
		return
	end
	local place = self.Entity.WorldPosition
	Sound.PlayAt("Sounds/Crystal.wav", place, { Group = "Effects", Far = 60 })
	World.Create("Shine", {
		Transform = { Position = place },
		ParticleSource = { Effect = "Effects/Shine.particles", IsPlaying = true, DestroyWhenFinished = true },
	})
	World.Find("Rules"):Script("Rules"):Collect()
	self.Entity:Destroy()
end

return Crystal
