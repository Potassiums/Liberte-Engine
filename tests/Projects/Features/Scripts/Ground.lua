-- The ground of a terrain, asked and dug. Its entity has a Terrain with a Ground of 64 m or more to each side and with
-- a Spacing of 1, is neither turned nor scaled, and has nothing near it. What the ground is like does not matter.
local Check = require("Scripts/Check")
local Ground = {}

function Ground:Create()
	local land = self.Entity
	local size = Terrain.Size(land)
	Check.That(size and size.x >= 64 and size.y >= 64, "a Terrain with a Ground of 64 m or more")
	local middle = land.WorldPosition
	local low = middle.y
	local function At(x, z) return middle + Vec3(x, 0, z) end

	local from, to = At(-20, -20), At(20, 20)
	Check.That(Terrain.SetHeights(from, to, 3, { low, low, low, low, low + 4, low, low, low, low }), "SetHeights")
	local heights = Terrain.Heights(from, to, 5, 3)
	Check.That(#heights == 15, "as many Heights as were asked for")
	Check.Near(heights[8], low + 4, "the height in the middle")
	Check.Near(Terrain.HeightAt(middle), low + 4, "HeightAt")
	Check.That(Terrain.HeightAt(At(size.x, 0), land) == nil, "no ground beside it")

	local pit = At(-10, 10)
	Check.That(Terrain.Flatten(pit, 6, low + 1, 1, land), "Flatten")
	Check.Near(Terrain.HeightAt(pit), low + 1, "what was made flat")
	Check.Near(Terrain.NormalAt(pit), Vec3(0, 1, 0), "NormalAt")
	Check.That(Terrain.Raise(pit, 1, -2), "Raise")
	Check.Near(Terrain.HeightAt(pit), low - 1, "what was dug")
	Check.That(Terrain.Smooth(pit, 6) and Terrain.HeightAt(pit) > low, "Smooth")

	Check.That(Terrain.Paint(pit, 4, 3) or Terrain.LayerAt(pit) == 3, "Paint")
	Check.That(Terrain.LayerAt(pit) == 3, "LayerAt")
	Check.Near(Terrain.SharesAt(pit)[3], 1, "SharesAt")
	Check.Done("Ground")
end

return Ground
