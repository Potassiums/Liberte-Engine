-- Light that bounces, in the whole room. What it looks like is for a picture.
local Check = require("Scripts/Check")
local That = Check.That
local Bounce = {}

function Bounce:Create()
	self:Run(self.Try)
end

function Bounce:Try()
	local light = self.Entity.GlobalIllumination
	That(light.Mode == "RealTime" and light.Spacing == 1 and light.Baked == nil, "a GlobalIllumination")
	light.Intensity = 0.5
	light:Change{ Spacing = 2, ["Size.y"] = 6 }
	Wait(0.1)
	That(light.Intensity == 0.5 and light.Size.y == 6, "Change of a GlobalIllumination")
	light:Change{ Intensity = 1, Spacing = 1, ["Size.y"] = 5 }
	Check.Done("Bounce")
end

return Bounce
