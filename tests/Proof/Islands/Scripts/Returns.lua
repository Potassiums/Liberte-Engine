-- What is needed to go on comes back when it has been pushed over the edge.
local Returns = {}

function Returns:Create()
	self.Place, self.Turn = self.Entity.WorldPosition, self.Entity.WorldRotation
end

function Returns:FixedUpdate()
	if self.Entity.WorldPosition.y < -12 then
		self.Entity.WorldPosition, self.Entity.WorldRotation = self.Place + Vec3(0, 1, 0), self.Turn
		self.Entity.RigidBody.Velocity, self.Entity.RigidBody.AngularVelocity = Vec3(), Vec3()
	end
end

return Returns
