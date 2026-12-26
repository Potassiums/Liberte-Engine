-- The camera: runs a little ahead of the fox, stays inside the level, and moves what lies far behind more slowly.
local Eye = {}
Eye.Values = {
	{ "Target", Kind = "Entity" },
	{ "Left", 0, Unit = "m" },
	{ "Right", 100, Unit = "m" },
	{ "Low", 5.4, Unit = "m" },
}
local Shares = { Mountains = 0.08, Clouds = 0.14, Hills = 0.22, Wood = 0.42 }

function Eye:Create()
	self.Ahead = 0
	self.Layers = {}
	for name, share in pairs(Shares) do
		local layer = self.Entity:Find(name)
		table.insert(self.Layers, { Entity = layer, Share = share, Start = layer.Transform.Position })
	end
	self:Place(1)
end

function Eye:Update(seconds)
	self:Place(1 - 0.01 ^ seconds)
end

function Eye:Place(share)
	local target = self.Target.WorldPosition
	local picture = self.Target.SpriteRenderer
	self.Ahead = math.mix(self.Ahead, picture.IsFlippedX and -2 or 2, share * 0.4)
	local at = self.Entity.WorldPosition
	local x = math.clamp(math.mix(at.x, target.x + self.Ahead, share), self.Left + 9, self.Right - 9)
	local y = math.mix(at.y, math.max(self.Low, target.y + 0.5), share * 0.7)
	self.Entity.WorldPosition = Vec3(x, y, at.z)
	for _, layer in ipairs(self.Layers) do
		-- Each picture is 16 m wide and goes on without a seam.
		local shift = Vec3(-(x * layer.Share) % 16, (self.Low - y) * layer.Share, 0)
		layer.Entity.Transform.Position = layer.Start + shift
	end
end

return Eye
