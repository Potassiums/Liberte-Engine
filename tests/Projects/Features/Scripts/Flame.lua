-- Pictures that follow each other.
local Check = require("Scripts/Check")
local Flame = {}

function Flame:Create()
	self:Run(self.Try)
end

function Flame:Try()
	local animator = self.Entity.SpriteAnimator
	animator:Play("Once")
	Wait(0.2)
	Check.That(animator.Seconds > 0.1 and not animator.HasEnded, "Seconds")
	WaitUntil(function() return animator.HasEnded end)
	Check.That(self.Entity.SpriteRenderer.Frame == 3, "the last frame stays")
	self.Flickers = 0
	animator:Play("Burn")
	WaitUntil(function() return self.Flickers == 2 end)
	Check.Done("Flame")
end

-- The frame 2 of the clip tells it.
function Flame:OnEvent(event)
	if event.Name == "Flicker" and event.Motion == "Burn" then
		self.Flickers = (self.Flickers or 0) + 1
	end
end

return Flame
