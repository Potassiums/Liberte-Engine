-- A plate in the ground: while something lies on it the bridge is there.
local Plate = {}
Plate.Values = {
	{ "Bridge", Kind = "Entity" },
	{ "Away", Vec3(0, -9, 0), Unit = "m", Note = "Where the bridge waits, from its place" },
}

function Plate:Create()
	self.Count, self.Share = 0, 0
	self.Place = self.Bridge.WorldPosition
	self.Bridge.WorldPosition = self.Place + self.Away
	self.Top = self.Entity:Find("Top")
	self.Rest = self.Top.Transform.Position
end

function Plate:OnTouch()
	self.Count = self.Count + 1
	if self.Count == 1 then
		print("The bridge rises")
		Sound.PlayAt("Sounds/Plate.wav", self.Entity.WorldPosition, { Group = "Effects", Far = 80 })
	end
end

function Plate:OnTouchEnd()
	self.Count = self.Count - 1
end

function Plate:FixedUpdate(seconds)
	local before = self.Share
	self.Share = math.towards(self.Share, self.Count > 0 and 1 or 0, seconds / 1.5)
	local ease = self.Share * self.Share * (3 - 2 * self.Share)
	-- By its velocity, so that whoever stands on it is carried.
	local to = self.Place + self.Away * (1 - ease)
	self.Bridge.RigidBody.Velocity = (to - self.Bridge.WorldPosition) / seconds
	if before ~= self.Share then
		self.Top.Transform.Position = self.Rest - Vec3(0, 0.08 * ease, 0)
		self.Top.MeshRenderer.Materials[1] = self.Count > 0 and "Materials/Plate On.material" or "Materials/Plate.material"
	end
end

return Plate
