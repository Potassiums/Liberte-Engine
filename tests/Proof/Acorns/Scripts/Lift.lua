-- Goes to and fro, and waits a little at each end. Whoever stands on it is carried.
local Lift = {}
Lift.Values = {
	{ "Way", Vec3(6, 0, 0), Unit = "m" },
	{ "Seconds", 3.5, Min = 0.1, Unit = "s", Note = "For one way" },
	{ "Rest", 1, Min = 0, Unit = "s" },
}

function Lift:Create()
	self.Start = self.Entity.WorldPosition
	self.Time = 0
end

function Lift:FixedUpdate(seconds)
	self.Time = self.Time + seconds
	local half = self.Seconds + self.Rest
	local at = self.Time % (2 * half)
	local share = math.clamp((at % half) / self.Seconds, 0, 1)
	if at >= half then share = 1 - share end
	local to = self.Start + self.Way * (share * share * (3 - 2 * share))
	self.Entity.RigidBody.Velocity = (to - self.Entity.WorldPosition) / seconds
end

return Lift
