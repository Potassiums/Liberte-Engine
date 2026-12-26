-- The game: pieces of four blocks fall, full rows go away, and it is over when the next piece has no room.
local Board = {}

local Width, Height = 10, 20
local Rows = Height + 8        -- A piece can be turned upwards out of a pile that nearly reaches the top.
local Hold, Again = 0.17, 0.05 -- Seconds until a key that is held moves the piece again, and from then on.
local Rest = 0.5               -- So long a piece can still be moved when it lies on something.
local MostRests = 15           -- But not for ever: so many moves begin that time anew.
local Points = { 100, 300, 500, 800 }

-- Where the blocks of each piece are, and the point that it turns around.
local Pieces = {
	I = { { -1, 0 }, { 0, 0 }, { 1, 0 }, { 2, 0 }, Middle = { 0.5, -0.5 } },
	O = { { 0, 0 }, { 1, 0 }, { 0, 1 }, { 1, 1 }, Middle = { 0.5, 0.5 } },
	T = { { -1, 0 }, { 0, 0 }, { 1, 0 }, { 0, 1 }, Middle = { 0, 0 } },
	S = { { -1, 0 }, { 0, 0 }, { 0, 1 }, { 1, 1 }, Middle = { 0, 0 } },
	Z = { { 0, 0 }, { 1, 0 }, { -1, 1 }, { 0, 1 }, Middle = { 0, 0 } },
	J = { { -1, 0 }, { 0, 0 }, { 1, 0 }, { -1, 1 }, Middle = { 0, 0 } },
	L = { { -1, 0 }, { 0, 0 }, { 1, 0 }, { 1, 1 }, Middle = { 0, 0 } },
}
-- What is tried when there is no room to turn: a little to the side, or up.
local Kicks = { { 0, 0 }, { -1, 0 }, { 1, 0 }, { 0, 1 }, { -1, 1 }, { 1, 1 }, { -2, 0 }, { 2, 0 }, { 0, 2 } }

function Board:Create()
	self.Rows = {} -- self.Rows[y][x] is the block that lies there. Row 1 is the lowest.
	for y = 1, Rows do
		self.Rows[y] = {}
	end
	self.Bag, self.Score, self.Lines, self.Level = {}, 0, 0, 1
	self.Best = Shared.Best or 0
	Sound.SetGroupVolume("Music", 0.5) -- The end of the game before has taken it away.
	self.Ghost = {}
	for i = 1, 4 do
		self.Ghost[i] = World.Spawn("Prefabs/Ghost.prefab", nil, nil, self.Entity)
	end
	self.Next = self:Draw()
	self:ShowNumbers()
	World.Find("Title").Canvas.IsShown = not Shared.HasBegun
	if Shared.HasBegun then
		self:Begin()
	else
		self:ShowGhost()
	end
end

function Board:Begin()
	Shared.HasBegun = true
	print("Begins")
	self:Bring()
end

-- Each of the seven comes once before any comes again.
function Board:Draw()
	if #self.Bag == 0 then
		self.Bag = { "I", "O", "T", "S", "Z", "J", "L" }
	end
	return table.remove(self.Bag, math.random(#self.Bag))
end

function Board:PlaceOf(x, y)
	return Vec3(x - (Width + 1) / 2, y - 0.5, 0)
end

function Board:MakeBlocks(kind, parent, scale)
	local blocks = {}
	for i = 1, 4 do
		blocks[i] = World.Spawn("Prefabs/Block.prefab", nil, nil, parent)
		blocks[i].MeshRenderer.Materials[1] = "Materials/" .. kind .. ".material"
		blocks[i].Transform.Scale = Vec3(scale)
	end
	return blocks
end

function Board:Bring()
	local kind = self.Next
	self.Next = self:Draw()
	self:ShowNext()
	self.Piece = { Kind = kind, X = 5, Y = Height, Cells = Pieces[kind] }
	self.Falls, self.Rests, self.RestCount, self.Lowest = 0, 0, 0, Height
	if not self:Fits(self.Piece.X, self.Piece.Y, self.Piece.Cells) then
		self:End()
		return
	end
	self.Piece.Blocks = self:MakeBlocks(kind, self.Entity, 1)
	self:ShowPiece()
end

function Board:Fits(atX, atY, cells)
	for i = 1, 4 do
		local x, y = atX + cells[i][1], atY + cells[i][2]
		if x < 1 or x > Width or y < 1 or self.Rows[y] and self.Rows[y][x] then
			return false
		end
	end
	return true
end

function Board:Move(x, y)
	local piece = self.Piece
	if not self:Fits(piece.X + x, piece.Y + y, piece.Cells) then
		return false
	end
	piece.X, piece.Y = piece.X + x, piece.Y + y
	self:HasMoved()
	return true
end

-- 1: clockwise, -1: the other way.
function Board:Turn(way)
	local piece, turned = self.Piece, {}
	local middle = Pieces[piece.Kind].Middle
	for i = 1, 4 do
		local x, y = piece.Cells[i][1] - middle[1], piece.Cells[i][2] - middle[2]
		turned[i] = { math.round(middle[1] + y * way), math.round(middle[2] - x * way) }
	end
	for _, kick in ipairs(Kicks) do
		if self:Fits(piece.X + kick[1], piece.Y + kick[2], turned) then
			piece.X, piece.Y, piece.Cells = piece.X + kick[1], piece.Y + kick[2], turned
			self:HasMoved()
			Sound.Play("Sounds/Turn.wav", { Group = "Effects" })
			return
		end
	end
end

function Board:HasMoved()
	if self.Rests > 0 and self.RestCount < MostRests then
		self.Rests, self.RestCount = 0, self.RestCount + 1
	end
	self:ShowPiece()
end

function Board:LandingRow()
	local piece = self.Piece
	local y = piece.Y
	while self:Fits(piece.X, y - 1, piece.Cells) do
		y = y - 1
	end
	return y
end

function Board:Update(seconds)
	if not self.Piece then
		return
	end
	self:Steer(seconds)
	if self.Piece then
		self:Fall(seconds)
	end
end

function Board:Steer(seconds)
	if Input.WasPressed("Turn") then self:Turn(1) end
	if Input.WasPressed("Turn Back") then self:Turn(-1) end
	for name, way in pairs({ Left = -1, Right = 1 }) do
		if Input.WasPressed(name) then
			self.Held = -Hold
			if self:Move(way, 0) then
				Sound.Play("Sounds/Move.wav", { Group = "Effects" })
			end
		elseif Input.IsDown(name) and not Input.IsDown(way < 0 and "Right" or "Left") then
			self.Held = (self.Held or -Hold) + seconds
			while self.Held >= 0 do
				self.Held = self.Held - Again
				self:Move(way, 0)
			end
		end
	end
	if Input.WasPressed("Drop") then
		local rows = self.Piece.Y - self:LandingRow()
		self.Piece.Y = self.Piece.Y - rows
		self.Score = self.Score + 2 * rows
		self:ShowPiece()
		self:Lock()
	end
end

function Board:Fall(seconds)
	local wait = (0.8 - (self.Level - 1) * 0.007) ^ (self.Level - 1)
	local isSoft = Input.IsDown("Down") and wait > 0.05
	self.Falls = self.Falls + seconds / (isSoft and 0.05 or wait)
	while self.Falls >= 1 do
		if not self:Move(0, -1) then
			self.Falls = self.Falls % 1 -- In a high level it would be tried thousands of times.
			break
		end
		self.Falls = self.Falls - 1
		if isSoft then
			self.Score = self.Score + 1
			self:ShowNumbers()
		end
	end
	if self.Piece.Y < self.Lowest then
		self.Lowest, self.Rests, self.RestCount = self.Piece.Y, 0, 0
	end
	-- Turning can lift it, so being in the air alone does not begin the time anew.
	if not self:Fits(self.Piece.X, self.Piece.Y - 1, self.Piece.Cells) then
		self.Rests = self.Rests + seconds
		if self.Rests >= Rest then
			self:Lock()
		end
	end
end

function Board:Lock()
	local piece = self.Piece
	self.Piece = nil
	local isOver = true
	for i = 1, 4 do
		local x, y = piece.X + piece.Cells[i][1], piece.Y + piece.Cells[i][2]
		self.Rows[y][x] = piece.Blocks[i]
		isOver = isOver and y > Height
	end
	local full = {}
	for y = 1, Rows do
		local count = 0
		for _ in pairs(self.Rows[y]) do
			count = count + 1
		end
		if count == Width then
			full[#full + 1] = y
		end
	end
	if isOver and #full == 0 then
		self:End()
	elseif #full > 0 then
		self:Run(function() self:Clear(full) end)
	else
		Sound.Play("Sounds/Land.wav", { Group = "Effects" })
		self:ShowNumbers()
		self:Bring()
	end
end

function Board:Clear(full)
	self.Score = self.Score + Points[#full] * self.Level
	self.Lines = self.Lines + #full
	self.Level = 1 + self.Lines // 10
	print(string.format("%d at once: %d rows, %d points", #full, self.Lines, self.Score))
	Sound.Play(#full == 4 and "Sounds/Four.wav" or "Sounds/Row.wav", { Group = "Effects" })
	self:ShowNumbers()
	self:ShowGhost()
	for _, y in ipairs(full) do
		for _, block in pairs(self.Rows[y]) do
			block.MeshRenderer.Materials[1] = "Materials/Flash.material"
		end
	end
	-- They shrink from the middle outwards.
	for step = 1, 12 do
		Wait(1 / 60)
		for _, y in ipairs(full) do
			for x, block in pairs(self.Rows[y]) do
				local left = math.clamp(1.6 - step / 6 + math.abs(x - 5.5) / 8, 0.01, 1)
				block.Transform.Scale = Vec3(left)
			end
		end
	end
	for i = #full, 1, -1 do
		for _, block in pairs(self.Rows[full[i]]) do
			block:Destroy()
		end
		table.remove(self.Rows, full[i])
		self.Rows[#self.Rows + 1] = {}
	end
	for y, row in ipairs(self.Rows) do
		for x, block in pairs(row) do
			block.Transform.Position = self:PlaceOf(x, y)
		end
	end
	self:Bring()
end

function Board:End()
	self.Piece = nil
	self:ShowGhost()
	Shared.Best = math.max(self.Best, self.Score)
	print(string.format("Over with %d points", self.Score))
	Sound.Play("Sounds/Over.wav", { Group = "Effects" })
	Sound.SetGroupVolume("Music", 0, 1)
	World.Find("Final Score").Label.Text = tostring(self.Score)
	World.Find("Final Best").Label.Text = self.Score > self.Best and "A new best" or "Best " .. self.Best
	self:After(0.8, function() World.Find("Over").Canvas.IsShown = true end)
end

-- --- what is seen of it ---

function Board:ShowPiece()
	local piece = self.Piece
	for i = 1, 4 do
		local x, y = piece.X + piece.Cells[i][1], piece.Y + piece.Cells[i][2]
		piece.Blocks[i].Transform.Position = self:PlaceOf(x, y)
	end
	self:ShowGhost()
end

-- Where it would land.
function Board:ShowGhost()
	local piece = self.Piece
	local landing = piece and self:LandingRow()
	for i, ghost in ipairs(self.Ghost) do
		-- Out of sight, and not only as small as can be: it is nowhere now.
		ghost.Transform.Position = piece
			and self:PlaceOf(piece.X + piece.Cells[i][1], landing + piece.Cells[i][2]) or Vec3(0, -100, 0)
	end
end

function Board:ShowNext()
	for _, block in ipairs(self.NextBlocks or {}) do
		block:Destroy()
	end
	local middle = Pieces[self.Next].Middle
	local low = self.Next == "I" and 0 or self.Next == "O" and middle[2] or 0.5
	local side = (self.Next == "I" or self.Next == "O") and 0.5 or 0
	self.NextBlocks = self:MakeBlocks(self.Next, World.Find("Next Place"), 0.8)
	for i, block in ipairs(self.NextBlocks) do
		local cell = Pieces[self.Next][i]
		block.Transform.Position = Vec3(cell[1] - side, cell[2] - low, 0) * 0.8
	end
end

function Board:ShowNumbers()
	World.Find("Score").Label.Text = tostring(self.Score)
	World.Find("Rows").Label.Text = tostring(self.Lines)
	World.Find("Level").Label.Text = tostring(self.Level)
	Shared.Best = math.max(self.Best, self.Score) -- Now, because the menu can end the game at any time.
	World.Find("Best").Label.Text = tostring(Shared.Best)
end

return Board
