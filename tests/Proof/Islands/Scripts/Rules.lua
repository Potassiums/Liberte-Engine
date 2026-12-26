-- What the game is about: find all crystals, then step into the light. Shared tells the others whether it is over.
local Rules = {}

function Rules:Create()
	Shared.HasWon = false
	self.Found, self.All, self.Seconds = 0, #World.FindAll("Crystal*"), 0
	self:Show()
	Sound.SetGroupVolume("Music", 0.35) -- The end of the game before has turned it down.
	print("Begins with " .. self.All .. " crystals")
end

function Rules:Update(seconds)
	if not Shared.HasWon then
		self.Seconds = self.Seconds + seconds
		World.Find("Time").Label.Text = self:TimeText()
	end
end

function Rules:TimeText()
	local tenths = self.Seconds * 10 // 1 -- Cut off and not rounded: there is no 0:60.0.
	return string.format("%d:%04.1f", tenths // 600, tenths % 600 / 10)
end

function Rules:Show()
	World.Find("Found").Label.Text = self.Found .. " / " .. self.All
end

function Rules:Collect()
	self.Found = self.Found + 1
	print("Crystal " .. self.Found)
	self:Show()
	if self.Found == self.All then
		World.Find("Goal"):Script("Goal"):Open()
	end
end

function Rules:Win()
	Shared.HasWon = true
	print("Won after " .. self:TimeText())
	Sound.Play("Sounds/Win.wav", { Group = "Effects" })
	Sound.SetGroupVolume("Music", 0.3, 1)
	World.Find("Won Time").Label.Text = self:TimeText()
	self:After(1.2, function() World.Find("Won").Canvas.IsShown = true end)
end

return Rules
