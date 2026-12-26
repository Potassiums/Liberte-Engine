-- Hearts, acorns, and how it ends. Shared outlives the scene, so that whoever plays again does not see the title again.
local Rules = {}
Rules.Values = { { "Hearts", 3, Min = 1, Max = 3, Whole = true } }

function Rules:Create()
	Shared.IsOver = not Shared.HasBegun
	World.Find("Title").Canvas.IsShown = not Shared.HasBegun
	self.Found, self.All, self.Seconds = 0, #World.FindAll("Acorn*"), 0
	self:Show()
	Sound.SetGroupVolume("Music", 0.4) -- The end of the game before has turned it down.
	print("Begins with " .. self.All .. " acorns")
end

function Rules:Begin()
	Shared.HasBegun, Shared.IsOver = true, false
end

function Rules:Update(seconds)
	if not Shared.IsOver then
		self.Seconds = self.Seconds + seconds
		World.Find("Time").Label.Text = self:TimeText()
	end
end

function Rules:TimeText()
	return string.format("%d:%02d", self.Seconds // 60, self.Seconds % 60 // 1)
end

function Rules:Show()
	World.Find("Found").Label.Text = self.Found .. " / " .. self.All
	for i = 1, 3 do
		World.Find("Heart " .. i).Picture.Texture = i <= self.Hearts and "Pictures/Heart.png" or "Pictures/Lost.png"
	end
end

function Rules:Collect()
	self.Found = self.Found + 1
	print("Acorn " .. self.Found)
	self:Show()
end

function Rules:Lose()
	self.Hearts = self.Hearts - 1
	print("Hearts: " .. self.Hearts)
	self:Show()
	if self.Hearts == 0 then
		self:Finish("Over", "Over")
	end
end

function Rules:Win()
	print("Home with " .. self.Found .. " acorns after " .. self:TimeText())
	World.Find("Won Found").Label.Text = self.Found .. " of " .. self.All .. " acorns"
	World.Find("Won Time").Label.Text = self:TimeText()
	self:Finish("Won", "Won")
end

function Rules:Finish(canvas, sound)
	Shared.IsOver = true
	Sound.SetGroupVolume("Music", 0.3, 0.5)
	Sound.Play("Sounds/" .. sound .. ".wav", { Group = "Effects" })
	self:After(0.9, function() World.Find(canvas).Canvas.IsShown = true end)
end

return Rules
