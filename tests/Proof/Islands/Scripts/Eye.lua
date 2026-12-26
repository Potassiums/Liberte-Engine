-- The camera: goes around the player with the mouse or the right stick, and comes closer when the ground or a tree is
-- in between.
local Eye = {}
Eye.Values = {
	{ "Target", Kind = "Entity" },
	{ "Distance", 8, Min = 1, Max = 30, Unit = "m" },
	{ "Height", 1.4, Unit = "m", Note = "Above the target: what it looks at" },
	{ "PerPixel", 0.12, Min = 0, Max = 2, Unit = "degrees", Note = "How far a pixel of the mouse turns it" },
}

function Eye:Create()
	self.Turn, self.Tilt = 0, -18
	self.At = self.Target.WorldPosition
	self:Place(1)
end

function Eye:Update(seconds)
	local mouse, stick = Input.Vector("Look"), Input.Vector("Look Stick")
	self.Turn = self.Turn - mouse.x * self.PerPixel - stick.x * 150 * seconds
	self.Tilt = math.clamp(self.Tilt + mouse.y * self.PerPixel + stick.y * 100 * seconds, -70, 15)
	self:Place(1 - 0.0001 ^ seconds)
end

function Eye:Place(share)
	self.At = self.At:Mix(self.Target.WorldPosition, share)
	local at = self.At + Vec3(0, self.Height, 0)
	local rotation = Rotation.Degrees(self.Tilt, self.Turn, 0)
	local back = rotation * Vec3(0, 0, 1)
	local hit = Physics.CastShape({ Shape = "Sphere", Radius = 0.25 }, at, back, self.Distance, { Layers = { "Ground" } })
	self.Entity.WorldPosition = at + back * (hit and math.max(hit.Distance, 1) or self.Distance)
	self.Entity.WorldRotation = rotation
end

return Eye
