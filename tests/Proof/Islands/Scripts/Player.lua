-- The figure that is steered: runs to where the camera looks, jumps, and comes back when it has fallen.
local Player = {}
Player.Values = {
	{ "Speed", 6, Min = 0, Max = 20, Unit = "m/s" },
	{ "Jump", 6, Min = 0, Max = 20, Unit = "m/s", Note = "How fast it goes up" },
	{ "Depth", -14, Unit = "m", Note = "Whoever is below this has fallen" },
}

function Player:Create()
	self.Home = self.Entity.WorldPosition
	self.Camera = World.Find("Camera")
	self.Look = self.Entity:Find("Look")
	self.Feet = { self.Entity:Find("Left Foot"), self.Entity:Find("Right Foot") }
	self.Rests = { self.Feet[1].Transform.Position, self.Feet[2].Transform.Position }
	self.Walked, self.Air, self.Wish, self.Stun = 0, 0, 0, 0
end

function Player:FixedUpdate(seconds)
	local character = self.Entity.Character
	local to = Input.Vector("Move")
	local ahead = self.Camera.Forward:With{ y = 0 }:Normalized()
	local side = self.Camera.Right:With{ y = 0 }:Normalized()
	local walk = (side * to.x + ahead * to.y) * self.Speed
	if Shared.HasWon then walk = Vec3() end
	-- Pressed a little too early, or a little after the edge, it is a jump as well.
	self.Air = character.IsOnGround and 0 or self.Air + seconds
	self.Wish = Input.WasPressed("Jump") and 0.12 or self.Wish - seconds
	local now = character.Velocity
	local up = now.y
	if self.Wish > 0 and self.Air < 0.1 and not Shared.HasWon then
		up, self.Wish, self.Air = self.Jump, 0, 1
		Sound.PlayAt("Sounds/Jump.wav", self.Entity.WorldPosition, { Group = "Effects" })
	elseif up > 3 and not Input.IsDown("Jump") and self.Stun <= 0 then
		up = 3 -- Let go early it is a small jump.
	end
	self.Stun = self.Stun - seconds
	local share = self.Stun > 0 and 0.03 or character.IsOnGround and 0.25 or 0.1
	character.Velocity = now:Mix(walk, share):With{ y = up }
	if walk:Length() > 0.5 then
		local transform = self.Entity.Transform
		transform.Rotation = transform.Rotation:Towards(Rotation.Look(walk), 720 * seconds)
	end
end

function Player:Update(seconds)
	if self.Entity.WorldPosition.y < self.Depth then
		self:Return()
	end
	-- Its feet follow how far it goes, so that they never slide.
	local character = self.Entity.Character
	local speed = character.Velocity:With{ y = 0 }:Length()
	local isWalking = character.IsOnGround and speed > 0.3
	self.Walked = self.Walked + speed * seconds
	for i, foot in ipairs(self.Feet) do
		local swing = self.Walked * 3.2 + (i - 1) * math.pi
		local step = isWalking and Vec3(0, math.max(0, math.sin(swing)) * 0.18, math.cos(swing) * 0.24) or Vec3()
		if not character.IsOnGround then step = Vec3(0, -0.06, i == 1 and -0.16 or 0.16) end
		foot.Transform.Position = foot.Transform.Position:Mix(self.Rests[i] + step, 0.4)
	end
	local lean = isWalking and -speed * 1.6 or 0
	local look = self.Look.Transform
	look.Rotation = look.Rotation:Mix(Rotation.Degrees(lean, 0, 0), 0.15)
	look.Position = Vec3(0, isWalking and math.abs(math.sin(self.Walked * 3.2)) * 0.05 or 0, 0)
end

function Player:OnTouch(touch)
	if touch.Other and touch.Other.Name == "Bar" and self.Stun <= 0 then
		local away = (self.Entity.WorldPosition - touch.Position):With{ y = 0 }:Normalized()
		self.Entity.Character.Velocity = away * 9 + Vec3(0, 5, 0)
		self.Stun = 0.5
		Sound.PlayAt("Sounds/Hit.wav", touch.Position, { Group = "Effects" })
	end
end

function Player:Return()
	print("Fell")
	Sound.Play("Sounds/Fall.wav", { Group = "Effects" })
	self.Entity.WorldPosition = self.Home + Vec3(0, 0.5, 0)
	self.Entity.Character.Velocity = Vec3()
end

return Player
