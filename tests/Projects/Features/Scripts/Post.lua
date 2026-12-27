-- A jointed post with an Animation Graph, and a lamp that hangs on its upper joint.
local Check = require("Scripts/Check")
local That = Check.That
local Post = {}
Post.Values = {
	{"Lamp", Kind = "Entity", Note = "Hangs on the upper joint"},
}

function Post:Create()
	self:Run(self.Try)
end

function Post:Try()
	local animator = self.Entity.Animator
	Wait()
	That(animator:State() == "Rest", "State")
	animator:Set("Speed", 1)
	WaitUntil(function() return self.Event end)
	That(self.Event.Name == "Turned" and self.Event.Motion == "Swing", "OnEvent")
	That(animator:State("Moves") == "Swing", "State of a machine by its name")
	Wait(0.25)
	That(animator:Progress("Swing") > 0.7 and animator:Progress("Rest") == nil, "Progress")
	That(math.abs(self.Lamp.WorldPosition.x - self.Entity.WorldPosition.x) > 0.1, "a JointAttachment follows")
	-- What does not lie below the character says whose joint it is. This one goes along without turning.
	local still = World.Create("Still", {JointAttachment = {Target = self.Entity, Joint = "Upper", SkipRotation = true}})
	Wait()
	local upper = self.Lamp.Parent
	That((still.WorldPosition - upper.WorldPosition):Length() < 0.1, "JointAttachment.Target")
	That(still.WorldRotation:ToDegrees():Length() < 0.1 and upper.WorldRotation:ToDegrees():Length() > 1, "SkipRotation")
	animator:Fire("Stop")
	WaitUntil(function() return animator:State() == "Rest" end)

	-- Without a graph its Motions count.
	animator.Graph = nil
	animator:Play("Swing")
	Wait(0.3)
	That(animator:Progress("Swing") > 0.2, "Play")
	self:FallOver(self.Entity.Ragdoll)
	Check.Done("Post")
end

function Post:FallOver(ragdoll)
	local before = ragdoll:PlaceOf("Upper")
	That(before.y > self.Entity.WorldPosition.y + 0.3, "PlaceOf while it stands")
	ragdoll.IsOn = true
	ragdoll:Push(Vec3(30, 0, 0))
	ragdoll:PushAt(Vec3(30, 0, 0), before)
	Wait()
	local from = (ragdoll:PlaceOf("Upper") + self.Lamp.WorldPosition) / 2 + Vec3(0, 0, 3)
	local hit = Physics.CastRay(from, Vec3(0, 0, -1), 5)
	That(hit and hit.Entity == self.Entity and hit.Joint == "Upper", "Hit.Joint")
	WaitUntil(function() return self.Touched end)
	That(self.Touched.Joint ~= "" and self.Touched.OtherJoint == "", "Touch.Joint")
	WaitUntil(function() return ragdoll.IsAsleep end)
	That(ragdoll:PlaceOf("Upper").y < before.y - 0.2, "it lies on the floor")
	That(self.Entity.WorldPosition.y == 0, "its entity stays where it is")
end

function Post:OnTouch(touch)
	self.Touched = touch
end

function Post:OnEvent(event)
	self.Event = event
end

return Post
