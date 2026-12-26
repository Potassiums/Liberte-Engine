-- The fox that is steered. What it touches says what happens to it.
local Fox = {}
Fox.Values = {
	{ "Speed", 6.5, Min = 0, Max = 30, Unit = "m/s" },
	{ "Jump", 15.8, Min = 0, Max = 40, Unit = "m/s", Note = "How fast it goes up" },
	{ "Depth", -4, Unit = "m", Note = "Whoever is below this has fallen" },
}

function Fox:Create()
	self.Home = self.Entity.WorldPosition
	self.Air, self.Wish, self.Hurt, self.Thorns = 0, 0, 0, 0
	self.WasInAir = false
end

function Fox:FixedUpdate(seconds)
	local character = self.Entity.Character
	local run = Shared.IsOver and 0 or Input.Value("Run")
	-- Pressed a little too early, or a little after the edge, it is a jump as well.
	self.Air = character.IsOnGround and 0 or self.Air + seconds
	self.Wish = Input.WasPressed("Jump") and 0.12 or self.Wish - seconds
	self.Hurt = math.max(0, self.Hurt - seconds)
	local now = character.Velocity
	local up = now.y
	if self.Wish > 0 and self.Air < 0.09 and not Shared.IsOver then
		up, self.Wish, self.Air = self.Jump, 0, 1
		self:Play("Jump")
	elseif up > 5 and not Input.IsDown("Jump") and self.Hurt <= 0 and not self.Bounces then
		up = 5 -- Let go early it is a small jump.
	end
	if up <= 5 then self.Bounces = false end
	local share = self.Hurt > 0.9 and 0.02 or character.IsOnGround and 0.3 or 0.15
	character.Velocity = Vec3(math.mix(now.x, run * self.Speed, share), up, 0)
	if self.Thorns > 0 then
		self:Suffer(self.Entity.WorldPosition.x)
	end
	if self.Entity.WorldPosition.y < self.Depth then
		self:Fall()
	end
end

function Fox:Update()
	local character, picture = self.Entity.Character, self.Entity.SpriteRenderer
	local speed = character.Velocity
	if math.abs(speed.x) > 0.3 and self.Hurt < 0.9 then
		picture.IsFlippedX = speed.x < 0
	end
	local onGround = character.IsOnGround
	self.Entity.SpriteAnimator.Playing = not onGround and (speed.y > 0 and "Jump" or "Fall")
		or math.abs(speed.x) > 0.6 and "Run" or "Stand"
	if onGround and self.WasInAir then
		self:Play("Land")
	end
	self.WasInAir = not onGround
	-- While nothing can hurt it, it flickers.
	picture.Color = Vec4(1, 1, 1, self.Hurt > 0 and math.floor(self.Hurt * 14) % 2 == 0 and 0.35 or 1)
end

function Fox:Play(sound)
	Sound.Play("Sounds/" .. sound .. ".wav", { Group = "Effects" })
end

function Fox:OnTouch(touch)
	local other = touch.Other
	if not other or Shared.IsOver then
		return
	end
	local slime = other:Script("Slime")
	if other.Name == "Thorns" then
		self.Thorns = self.Thorns + 1
	elseif slime and not slime.IsFlat then
		local character = self.Entity.Character
		if character.Velocity.y < -1 and self.Entity.WorldPosition.y > other.WorldPosition.y + 0.2 then
			slime:Squash()
			self.Bounces = true
			character.Velocity = character.Velocity:With{ y = 11 }
		else
			self:Suffer(other.WorldPosition.x)
		end
	end
end

function Fox:OnTouchEnd(touch)
	if touch.Other and touch.Other.Name == "Thorns" then
		self.Thorns = self.Thorns - 1
	end
end

-- `from`: where it came from, so that it is thrown the other way.
function Fox:Suffer(from)
	if self.Hurt > 0 or Shared.IsOver then
		return
	end
	self.Hurt = 1.3
	self:Play("Hurt")
	self.Bounces = true
	self.Entity.Character.Velocity = Vec3(self.Entity.WorldPosition.x < from and -7 or 7, 10, 0)
	World.Find("Rules"):Script("Rules"):Lose()
end

function Fox:Fall()
	self.Entity.WorldPosition = self.Home
	self.Entity.Character.Velocity = Vec3()
	self.Hurt = 0
	self:Suffer(self.Home.x + 1)
	self.Entity.Character.Velocity = Vec3()
end

return Fox
