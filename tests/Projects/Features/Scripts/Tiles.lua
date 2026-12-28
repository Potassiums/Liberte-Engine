-- A tile map that is read and changed.
local Check = require("Scripts/Check")
local Tiles = {}

function Tiles:Create()
	local map = self.Entity.TileMap
	Check.That(map:Get(0, 0) == 1 and map:Get(0, 50) == nil, "Get")
	map:Put(2, 5, 3)
	local x, y = map:CellAt(self.Entity:ToWorld(Vec3(2.5, 5.5, 0)))
	Check.That(x == 2 and y == 5 and map:Get(x, y) == 3, "Put and CellAt")
	map:Put(2, 5)
	Check.That(map:Get(2, 5) == nil, "Put of nothing")
	-- What is dug out of an auto tile gets edges by itself.
	for column = 4, 6 do
		for row = 8, 10 do
			map:Put(column, row, "Rock")
		end
	end
	Check.That(map:Get(5, 9) == 9 and map:Get(4, 10) == 4 and map:GetAutoTile(5, 9) == "Rock", "Put of an auto tile")
	map:Put(6, 9)
	map:Put(6, 10)
	map:Put(6, 8)
	Check.That(map:Get(5, 9) == 10 and map:GetAutoTile(6, 9) == nil, "Edges after digging")
	for column = 4, 5 do
		for row = 8, 10 do
			map:Put(column, row)
		end
	end
	map.IsVisible = false
	Check.That(map:Get(0, 0) == 1, "A layer that is hidden still has its tiles")
	map.IsVisible = true
	Check.Done("Tiles")
end

return Tiles
