-- The light at the end. It shines when all crystals are found.
local Goal = {}

function Goal:Create()
	self.IsOpen = false
	self.Beam = self.Entity:Find("Beam")
	self.Size = self.Beam.Transform.Scale
	self.Beam.Transform.Scale = Vec3(0.01)
	self.Lamp = self.Entity:Find("Goal Lamp")
	self.Power = self.Lamp.PointLight.Intensity
	self.Lamp.PointLight.Intensity = 0
end

function Goal:Open()
	self.IsOpen = true
	print("The light is on")
	Sound.Play("Sounds/Open.wav", { Group = "Effects" })
end

function Goal:Update()
	if self.IsOpen then
		self.Beam.Transform.Scale = self.Beam.Transform.Scale:Mix(self.Size, 0.05)
		self.Lamp.PointLight.Intensity = self.Power * (1 + 0.15 * math.sin(Game.Seconds() * 5))
	end
end

function Goal:OnTouch(touch)
	if self.IsOpen and not Shared.HasWon and touch.Other and touch.Other.Name == "Player" then
		World.Find("Rules"):Script("Rules"):Win()
	end
end

return Goal
