// What scripts can do: every group of functions, and what is said about mistakes.
#include "AutoTilePicture.h"
#include "Engine/Animation/Animator.h"
#include "Engine/Animation/SpriteAnimator.h"
#include "Engine/Assets/Texture.h"
#include "Engine/Core/Image.h"
#include "Engine/Render/Components.h"
#include "Engine/Render/SpriteComponents.h"
#include "Engine/Script/ScriptApi.h"
#include "Unit/ScriptFixture.h"

#include <format>

TEST_SUITE_BEGIN("ScriptApi");

namespace Engine
{

namespace
{

struct Asked : Scripted // A game with an entity "Thing", which is `entity` in the lines that are asked.
{
	Asked() { Thing = Put("Thing", {}); }
	Entity Thing = Entity::None;
	void Begin()
	{
		Play();
		Step();
	}
	Json Ask(const std::string& line) { return Run(line, Thing); }
	std::string Deny(const std::string& line) { return Refuse(line, Thing); }
	template <class T>
	const T& Its() const
	{
		const T* component = Game->Content().TryGet<T>(Playing(Thing));
		REQUIRE(component);
		return *component;
	}
};

#define CHECK_TRUE(line) CHECK_EQ(WriteJson(stage.Ask(line), JsonStyle::Compact), "true")

} // namespace

TEST_CASE("Vectors and rotations are calculated with like numbers")
{
	Asked stage;
	stage.Begin();
	CHECK_TRUE("Vec3(1, 2, 3) + Vec3(1, 1, 1) == Vec3(2, 3, 4)");
	CHECK_TRUE("Vec3(1, 2, 3) - Vec3(1) == Vec3(0, 1, 2)");
	CHECK_TRUE("Vec3(1, 2, 3) * 2 == Vec3(2, 4, 6)");
	CHECK_TRUE("2 * Vec2(1, 2) == Vec2(2, 4)");
	CHECK_TRUE("Vec2(4, 2) / Vec2(2, 1) == Vec2(2, 2)");
	CHECK_TRUE("-Vec3(1, 2, 3) == Vec3(-1, -2, -3)");
	CHECK_TRUE("Vec3() == Vec3(0, 0, 0)");
	CHECK_TRUE("Vec3(1) ~= Vec2(1)");
	CHECK_TRUE("Vec3(1, 2, 3).y == 2 and Color(1, 0.5, 0).g == 0.5 and Vec4(1, 2, 3, 4).w == 4");
	CHECK_TRUE("Vec3(1, 2, 3):With{ y = 0 } == Vec3(1, 0, 3)");
	CHECK_TRUE("Vec3(3, 4, 0):Length() == 5");
	CHECK_TRUE("Vec2(0, 5):Normalized() == Vec2(0, 1) and Vec3():Normalized() == Vec3()");
	CHECK_TRUE("Vec3(1, 0, 0):Distance(Vec3(4, 4, 0)) == 5");
	CHECK_TRUE("Vec3(1, 2, 3):Dot(Vec3(2)) == 12");
	CHECK_TRUE("Vec3(1, 0, 0):Cross(Vec3(0, 1, 0)) == Vec3(0, 0, 1)");
	CHECK_TRUE("Vec2(0, 0):Mix(Vec2(10, 20), 0.5) == Vec2(5, 10)");
	CHECK_TRUE("Vec2(0, 0):Towards(Vec2(10, 0), 3) == Vec2(3, 0) and Vec2(0, 0):Towards(Vec2(1, 0), 3) == Vec2(1, 0)");
	CHECK_TRUE("Vec2(6, 8):Limited(5) == Vec2(3, 4) and Vec2(1, 0):Limited(5) == Vec2(1, 0)");
	CHECK_TRUE("tostring(Vec3(1, 2.5, 3)) == '(1, 2.5, 3)' and 'at ' .. Vec2(1, 2) == 'at (1, 2)'");

	CHECK_TRUE("(Rotation.Degrees(0, 90, 0) * Vec3(0, 0, -1)):Distance(Vec3(-1, 0, 0)) < 1e-6");
	CHECK_TRUE("(Rotation.Around(Vec3(0, 2, 0), 90) * Vec3(0, 0, -1)):Distance(Vec3(-1, 0, 0)) < 1e-6");
	CHECK_TRUE("(Rotation.Look(Vec3(5, 0, 0)) * Vec3(0, 0, -1)):Distance(Vec3(1, 0, 0)) < 1e-6");
	CHECK_TRUE("Rotation.Degrees(10, 20, 30):ToDegrees():Distance(Vec3(10, 20, 30)) < 1e-3");
	CHECK_TRUE("math.abs(Rotation.Degrees(0, 30, 0):Angle(Rotation.Degrees(0, 75, 0)) - 45) < 1e-2");
	CHECK_TRUE(
		"(Rotation.Degrees(0, 90, 0) * Rotation.Degrees(0, 90, 0):Inverse()):Angle(Rotation.Degrees(0, 0, 0)) < 0.1");
	CHECK_TRUE("math.abs(Rotation.Degrees(0, 0, 0):Towards(Rotation.Degrees(0, 90, 0), 30):ToDegrees().y - 30) < 1e-2");
	CHECK_TRUE("math.abs(Rotation.Degrees(0, 0, 0):Mix(Rotation.Degrees(0, 90, 0), 0.5):ToDegrees().y - 45) < 1e-2");

	CHECK_TRUE("math.clamp(5, 0, 3) == 3 and math.mix(0, 10, 0.25) == 2.5 and math.sign(-3) == -1");
	CHECK_TRUE("math.round(2.5) == 3 and math.round(-2.2) == -2 and math.type(math.round(2.2)) == 'integer'");
	CHECK_TRUE("math.towards(0, 10, 4) == 4 and math.towards(0, -3, 4) == -3");

	CHECK_CONTAINS(stage.Deny("Vec3(1, 2)"), "Vec3: needs 3 numbers, or one for all of them");
	CHECK_CONTAINS(stage.Deny("Vec3('1', 2, 3)"), "Vec3: x has to be a number, not the text \"1\"");
	CHECK_CONTAINS(stage.Deny("Vec3(1, 2, 3).w"), "has no 'w'");
	CHECK_CONTAINS(stage.Deny("Vec3(1, 2, 3) + 1"), "the number 1 cannot be added to a Vec3");
	CHECK_CONTAINS(stage.Deny("Vec3(1, 2, 3) - Vec2(1, 2)"), "a Vec2 cannot be subtracted from a Vec3");
	CHECK_CONTAINS(stage.Deny("Vec3(1, 2, 3).Lenght()"), "Did you mean 'Length'?");
	CHECK_CONTAINS(stage.Deny("Vec3(1, 2, 3).Length()"), "has to be called with a colon");
	CHECK_CONTAINS(stage.Deny("Vec3(1, 2, 3):With{ w = 3 }"), "a Vec3 has no w");
	CHECK_CONTAINS(stage.Deny("Rotation.Degrees(1, 2)"), "Rotation.Degrees: z has to be a number, not nil");
	CHECK_CONTAINS(stage.Deny("local v = Vec3(1) v.x = 2"), "position:With{ y = 3 }");
}

TEST_CASE("Components are read and changed by the names of their fields")
{
	Asked stage;
	stage.Scene.Add(stage.Thing, RigidBody{.Mass = 2, .GravityScale = 0});
	stage.Scene.Add(stage.Thing, Joint{.Kind = JointKind::Distance, .HasLimits = true, .Min = 1, .Max = 2});
	stage.Scene.Add(stage.Thing, PointLight{.Range = 0.01f});
	stage.Begin();
	CHECK_EQ(stage.Ask("entity.RigidBody.Mass"), Json(2));
	stage.Ask("entity.RigidBody.Mass = 5 entity.Transform.Position = Vec3(1, 2, 3)");
	CHECK_EQ(stage.Its<RigidBody>().Mass, 5);
	CHECK_EQ(stage.Its<Transform>().Position, vec3(1, 2, 3));
	CHECK_TRUE("entity.Camera == nil and entity.RigidBody ~= nil");
	CHECK_EQ(stage.Ask("entity.RigidBody:ToTable().Mass"), Json(5));
	CHECK_TRUE("local n = 0 for name, value in pairs(entity.Transform) do n = n + 1 end return n == 3");
	CHECK_CONTAINS(stage.Ask("tostring(entity.RigidBody)").AsString(), "\"Mass\":5");

	// The least there is, which is a little less as a float than as a double.
	CHECK_EQ(stage.Its<PointLight>().Range, 0.01f);
	stage.Ask("entity.PointLight.Range = entity.PointLight.Range");
	stage.Ask("entity.PointLight.Range = 5 entity.PointLight.Range = 0.01");
	CHECK_EQ(stage.Its<PointLight>().Range, 0.01f);
	CHECK_CONTAINS(stage.Deny("entity.PointLight.Range = 0.0099"), "PointLight.Range");

	CHECK_CONTAINS(stage.Deny("entity.RigidBody.Mass = -5"), "RigidBody.Mass");
	CHECK_CONTAINS(stage.Deny("entity.RigidBody.Mass = 'much'"),
		"RigidBody.Mass has to be a number from 0.001 to 1e+06 (kg), not the text \"much\"");
	CHECK_CONTAINS(stage.Deny("entity.RigidBody.Mas = 5"), "RigidBody has no 'Mas'. Did you mean 'Mass'?");
	CHECK_CONTAINS(stage.Deny("entity.RigidBodi"), "Did you mean 'RigidBody'?");
	CHECK_CONTAINS(stage.Deny("entity.RigidBody = 5"), "entity:Add(\"RigidBody\")");
	CHECK_CONTAINS(stage.Deny("entity.Speed = 5"), "Store the script's own data in self");
	CHECK_CONTAINS(stage.Deny("entity.transform"), "Did you mean 'Transform'?");
	CHECK_CONTAINS(
		stage.Deny("entity.RigidBody:Push(5)"), "RigidBody.Push: impulse has to be a Vec3, not the number 5");
	CHECK_CONTAINS(stage.Deny("entity.RigidBody.Push(Vec3(1))"), "colon");
	CHECK_CONTAINS(stage.Deny("entity.RigidBody.IsAsleep = true"), "cannot be set");
	CHECK_EQ(stage.Its<RigidBody>().Mass, 5);

	// Two that have to fit are set together.
	CHECK_CONTAINS(stage.Deny("entity.Joint.Min = 20"), "Change{");
	CHECK_EQ(stage.Its<Joint>().Min, 1);
	stage.Ask("entity.Joint:Change{ Min = 20, Max = 30, ['Position.x'] = 4 }");
	CHECK_EQ(stage.Its<Joint>().Min, 20);
	CHECK_EQ(stage.Its<Joint>().Position.x, 4);
	CHECK_CONTAINS(stage.Deny("entity.Joint:Change{ Min = 40 }"), "Joint: the Min distance is larger than the Max");
	CHECK_EQ(stage.Its<Joint>().Min, 20);
}

TEST_CASE("Components come and go")
{
	Asked stage;
	stage.Begin();
	CHECK_TRUE(
		"not entity:Has('RigidBody') and entity:Add('RigidBody', { Mass = 3 }).Mass == 3 and entity:Has('RigidBody')");
	CHECK_EQ(stage.Its<RigidBody>().Mass, 3);
	CHECK_CONTAINS(stage.Deny("entity:Add('RigidBody')"), "already has the component RigidBody: entity.RigidBody");
	CHECK_CONTAINS(stage.Deny("entity:Add('Colider')"), "Did you mean 'Collider'?");
	CHECK_CONTAINS(stage.Deny("entity:Add('Collider', { Radios = 3 })"), "Radios");
	CHECK_TRUE("entity.Collider == nil");
	CHECK_TRUE("local body = entity.RigidBody return entity:Remove('RigidBody') and not entity:Remove('RigidBody')");
	CHECK_CONTAINS(
		stage.Deny("entity:Add('RigidBody') local body = entity.RigidBody entity:Remove('RigidBody') return body.Mass"),
		"RigidBody");
}

TEST_CASE("Lists in components")
{
	Asked stage;
	stage.Scene.Add(stage.Thing, Animator{.Motions = {{.Name = "Walk"}, {.Name = "Run", .Speed = 2}}});
	stage.Begin();
	CHECK_TRUE("#entity.Animator.Motions == 2 and entity.Animator.Motions[2].Speed == 2");
	CHECK_TRUE("entity.Animator.Motions[3] == nil");
	stage.Ask("entity.Animator.Motions[1].Speed = 3");
	stage.Ask("entity.Animator.Motions:Add{ Name = 'Jump' }");
	stage.Ask("entity.Animator.Motions:Insert(1, { Name = 'Idle' })");
	stage.Ask("local all = entity.Animator.Motions all[#all + 1] = { Name = 'Fall' }");
	const auto names = [&]
	{
		std::string all;
		for (const Motion& motion : stage.Its<Animator>().Motions)
			all += motion.Name + " ";
		return all;
	};
	CHECK_EQ(names(), "Idle Walk Run Jump Fall ");
	CHECK_EQ(stage.Its<Animator>().Motions[1].Speed, 3);
	stage.Ask("entity.Animator.Motions:Remove(2) entity.Animator.Motions:Remove()");
	CHECK_EQ(names(), "Idle Run Jump ");
	CHECK_TRUE("local n = '' for i, each in ipairs(entity.Animator.Motions) do n = n .. i .. each.Name end return n == "
			   "'1Idle2Run3Jump'");
	CHECK_TRUE("local n = '' for i, each in pairs(entity.Animator.Motions) do n = n .. i .. each.Name end return n == "
			   "'1Idle2Run3Jump'");
	CHECK_TRUE("entity.Animator.Motions:ToTable()[2].Name == 'Run'");
	CHECK_CONTAINS(stage.Deny("entity.Animator.Motions[7] = { Name = 'Far' }"), "only 1 to 4 can be set");
	CHECK_CONTAINS(stage.Deny("entity.Animator.Motions[4] = { Nam = 'Far' }"), "Nam");
	CHECK_EQ(names(), "Idle Run Jump ");
	CHECK_CONTAINS(stage.Deny("entity.Animator.Motions:Insert(9, { Name = 'Far' })"), "from 1 to 4");
	CHECK_CONTAINS(stage.Deny("entity.Animator.Motions:Remove(9)"), "from 1 to 3, not 9");
	stage.Ask("entity.Animator.Motions:Clear()");
	CHECK_EQ(names(), "");
	CHECK_CONTAINS(stage.Deny("entity.Animator.Motions:Remove()"), "empty");

	stage.Ask("local kept = entity.Animator.Motions kept:Add{ Name = 'Late' } Shared.Kept = kept[1] kept:Clear()");
	CHECK_CONTAINS(stage.Deny("Shared.Kept.Name"), "number 1 no longer exists");
	stage.Ask("entity:Remove('Animator')");
	CHECK_CONTAINS(stage.Deny("Shared.Kept.Name"), "Animator");
}

TEST_CASE("Entities know where they are and what they belong to")
{
	Asked stage;
	stage.Scene.TryGet<Transform>(stage.Thing)->Position = {10, 0, 0};
	stage.Scene.TryGet<Transform>(stage.Thing)->Rotation = glm::angleAxis(glm::radians(90.0f), vec3(0, 1, 0));
	const Entity child = stage.Put("Child", {}, stage.Thing);
	stage.Scene.TryGet<Transform>(child)->Position = {0, 0, -2};
	stage.Put("Tip", {}, child);
	stage.Put("Other", {});
	stage.Begin();
	CHECK_TRUE("entity.Name == 'Thing' and #entity.Id == 16 and World.Find('Thing') == entity");
	CHECK_TRUE("entity.Parent == nil and #entity.Children == 1 and entity.Children[1].Name == 'Child'");
	CHECK_TRUE("entity:Find('Tip').Parent == entity:Find('Child') and entity:Find('Other') == nil");
	CHECK_TRUE("entity:Find('Tip'):IsInside(entity) and not entity:IsInside(entity:Find('Tip'))");
	CHECK_TRUE("entity:Find('Child').WorldPosition:Distance(Vec3(8, 0, 0)) < 1e-5");
	CHECK_TRUE("entity.Forward:Distance(Vec3(-1, 0, 0)) < 1e-6 and entity.Right:Distance(Vec3(0, 0, -1)) < 1e-6");
	CHECK_TRUE("entity.Up:Distance(Vec3(0, 1, 0)) < 1e-6");
	CHECK_TRUE("entity:ToWorld(Vec3(0, 0, -1)):Distance(Vec3(9, 0, 0)) < 1e-5");
	CHECK_TRUE("entity:ToLocal(Vec3(9, 0, 0)):Distance(Vec3(0, 0, -1)) < 1e-5");
	CHECK_TRUE("local c = entity:Find('Child') c.WorldPosition = Vec3(0, 5, 0) "
			   "return c.Transform.Position:Distance(Vec3(0, 5, -10)) < 1e-5");
	CHECK_TRUE("local c = entity:Find('Child') c.WorldRotation = Rotation.Degrees(0, 0, 0) "
			   "return c.Forward:Distance(Vec3(0, 0, -1)) < 1e-6");
	CHECK_TRUE(
		"local c = entity:Find('Child') c:LookAt(Vec3(0, 5, 7)) return c.Forward:Distance(Vec3(0, 0, 1)) < 1e-5");
	CHECK_TRUE("local t = entity:Find('Tip') t.Parent = nil return t.Parent == nil and #World.Roots() == 3");
	CHECK_TRUE("#World.With('Transform') == 4 and #World.FindAll('*') == 4 and #World.FindAll('T*') == 2");
	CHECK_CONTAINS(stage.Deny("entity.Parent = entity:Find('Child')"), "its own child");
	CHECK_CONTAINS(stage.Deny("World.With('Transfrom')"), "Did you mean 'Transform'?");
	CHECK_CONTAINS(stage.Deny("World.Create('Broken', { RigidBody = { Mass = -1 } })"), "Mass");
	CHECK_TRUE("World.Find('Broken') == nil");
	CHECK_CONTAINS(stage.Deny("World.Create('Broken', { 'RigidBody' })"), "by name");
	CHECK_CONTAINS(stage.Deny("entity.GetComponent('RigidBody')"), "entity.RigidBody");
}

TEST_CASE("Copies of prefabs come into the game where they are wanted")
{
	Asked stage;
	stage.Scene.TryGet<Transform>(stage.Thing)->Position = {10, 0, 0};
	stage.Scene.TryGet<Transform>(stage.Thing)->Rotation = glm::angleAxis(glm::radians(90.0f), vec3(0, 1, 0));
	const AssetId script = stage.Write("Shot", R"(
local Shot = {}
Shot.Values = { {"Damage", 1} }
function Shot:Create() self.Began = self.Entity.WorldPosition end
return Shot
)");
	World content(stage.Registry);
	const Entity shot = content.Create("Shot");
	content.Add(shot, Transform{.Position = {7, 7, 7}, .Scale = vec3(2)});
	content.Add(shot, Scripts{{{.Script = script, .Values = {{"Damage", 5}}}}});
	const Entity tail = content.Create("Tail", shot);
	content.Add(tail, Transform{.Position = {0, 0, 1}});
	content.Add(shot, Joint{.ConnectedBody = content.IdOf(tail)});
	stage.WritePrefab("Shot", content);
	const Entity bare = content.Create("Rest");
	content.Destroy(shot);
	content.Create("In it", bare);
	stage.WritePrefab("Bare", content);
	stage.Begin();
	CHECK_TRUE("Shared.Shot = World.Spawn('Prefabs/Shot.prefab', Vec3(1, 2, 3)) return Shared.Shot.Name == 'Shot'");
	CHECK_TRUE("Shared.Shot.WorldPosition == Vec3(1, 2, 3) and Shared.Shot.Transform.Scale == Vec3(2)");
	CHECK_TRUE("Shared.Shot:Script('Shot').Damage == 5 and Shared.Shot:Script('Shot').Began == Vec3(1, 2, 3)");
	CHECK_TRUE("Shared.Shot.Joint.ConnectedBody == Shared.Shot:Find('Tail') and Shared.Shot.Parent == nil");
	// Each has parts of its own.
	CHECK_TRUE("local other = World.Spawn('Prefabs/Shot.prefab') return other.Transform.Position == Vec3(0) "
			   "and other.Joint.ConnectedBody ~= Shared.Shot.Joint.ConnectedBody and #World.FindAll('Tail') == 2");
	CHECK_TRUE("local held = World.Spawn('Prefabs/Shot.prefab', nil, nil, entity) return held.Parent == entity "
			   "and held.WorldPosition:Distance(Vec3(10, 0, 0)) < 1e-5 and held.Transform.Position == Vec3(0)");
	CHECK_TRUE("local held = World.Spawn('Prefabs/Shot.prefab', Vec3(10, 0, 2), Rotation.Degrees(0, 0, 0), entity) "
			   "return held.WorldPosition:Distance(Vec3(10, 0, 2)) < 1e-5 and held.Forward:Distance(Vec3(0, 0, -1)) < "
			   "1e-5 and held.Transform.Position:Distance(Vec3(-2, 0, 0)) < 1e-5");
	CHECK_TRUE("World.Spawn('Prefabs/Bare.prefab', Vec3(1, 0, 0)).WorldPosition == Vec3(1, 0, 0)");
	CHECK_CONTAINS(stage.Deny("World.Spawn('Prefabs/Shop.prefab')"), "Did you mean 'Prefabs/Shot.prefab'?");
	CHECK_CONTAINS(stage.Deny("World.Spawn('Scripts/Shot.lua')"), "Prefab");
	CHECK_CONTAINS(stage.Deny("World.Spawn()"), "World.Spawn: prefab");
	CHECK_CONTAINS(stage.Deny("World.Spawn('Prefabs/Shot.prefab', 5)"), "position has to be a Vec3, not the number 5");
	REQUIRE(WriteTextFile(stage.Folder / "Prefabs/Bad.prefab", "{\"format\": 1, \"kind\": \"Scene\"}"));
	stage.Assets.Refresh();
	CHECK_CONTAINS(stage.Deny("World.Spawn('Prefabs/Bad.prefab')"), "this is not a prefab");
	stage.ExpectNoProblems();
}

TEST_CASE("Bodies are pushed, and the physics are asked what is where")
{
	Asked stage;
	stage.Settings.CollisionLayers = {{.Name = "Default"}, {.Name = "Ghosts"}};
	stage.Scene.Add(stage.Scene.Create("Rules"), PhysicsRules{.Gravity = {0, 0, 0}});
	stage.Scene.Add(stage.Thing, Collider{.Shape = ColliderShape::Sphere, .Radius = 0.5f});
	stage.Scene.Add(stage.Thing, RigidBody{.Mass = 2});
	const Entity wall = stage.Put("Wall", {});
	stage.Scene.TryGet<Transform>(wall)->Position = {0, 0, -10};
	stage.Scene.Add(wall, Collider{.Size = {4, 4, 1}});
	const Entity ghost = stage.Put("Ghost", {});
	stage.Scene.TryGet<Transform>(ghost)->Position = {0, 0, -5};
	stage.Scene.Add(ghost, Collider{.Size = {4, 4, 1}, .IsTrigger = true, .Layer = "Ghosts"});
	stage.Begin();
	CHECK_TRUE("local hit = Physics.CastRay(Vec3(0, 0, 0), Vec3(0, 0, -1), 100) "
			   "return hit.Entity.Name == 'Wall' and math.abs(hit.Distance - 9.5) < 1e-3 and hit.Normal.z > 0.99");
	CHECK_TRUE("Physics.CastRay(Vec3(0, 0, 0), Vec3(0, 0, -1), 100, { SeesTriggers = true }).Entity.Name == 'Ghost'");
	CHECK_TRUE("Physics.CastRay(Vec3(0, 0, 0), Vec3(0, 0, -1), 100, { Layers = { 'Ghosts' }, SeesTriggers = true })"
			   ".Part == World.Find('Ghost')");
	CHECK_TRUE("Physics.CastRay(Vec3(0, 0, 3), Vec3(0, 0, -1), 5).Entity == entity");
	CHECK_TRUE("Physics.CastRay(Vec3(0, 0, 3), Vec3(0, 0, -1), 5, { Except = entity }) == nil");
	CHECK_TRUE(
		"Physics.CastShape({ Shape = 'Sphere', Radius = 1 }, Vec3(0, 2, 0), Vec3(0, 0, -1), 100).Distance < 9.4");
	CHECK_TRUE("#Physics.Overlap({ Size = Vec3(50) }, Vec3(0)) == 2");
	CHECK_CONTAINS(
		stage.Deny("Physics.CastRay(Vec3(0), Vec3(1), 5, { Layers = { 'Gosts' } })"), "Did you mean 'Ghosts'?");
	CHECK_CONTAINS(stage.Deny("Physics.CastRay(Vec3(0), Vec3(1), 5, { Layer = 'Ghosts' })"), "Layer");
	CHECK_CONTAINS(stage.Deny("Physics.Raycast(Vec3(0), Vec3(1), 5)"), "CastRay");

	stage.Ask("entity.RigidBody:Push(Vec3(4, 0, 0))");
	stage.Step();
	CHECK_TRUE("math.abs(entity.RigidBody.Velocity.x - 2) < 0.05");
	stage.Ask("entity.RigidBody:Turn(Vec3(0, 1, 0)) entity.RigidBody:Force(Vec3(0, 120, 0))");
	stage.Step();
	CHECK_TRUE("entity.RigidBody.AngularVelocity.y > 0.5 and math.abs(entity.RigidBody.Velocity.y - 1) < 0.05");
	stage.Ask("entity.RigidBody:PushAt(Vec3(0, 0, 1), entity.WorldPosition + Vec3(0, 0.5, 0)) "
			  "entity.RigidBody:ForceAt(Vec3(0, 0, 1), entity.WorldPosition)");
	stage.Step();
	CHECK_TRUE("entity.RigidBody.AngularVelocity.x > 0.5 and not entity.RigidBody.IsAsleep");
	stage.ExpectNoProblems();
}

TEST_CASE("Characters and joints tell how they stand")
{
	Asked stage;
	stage.Scene.TryGet<Transform>(stage.Thing)->Position = {0, 1, 0};
	stage.Scene.Add(stage.Thing, Collider{.Shape = ColliderShape::Capsule, .Radius = 0.3f, .Height = 1.6f});
	stage.Scene.Add(stage.Thing, Character{});
	const Entity floor = stage.Put("Floor", {});
	stage.Scene.TryGet<Transform>(floor)->Position = {0, -0.5f, 0};
	stage.Scene.Add(floor, Collider{.Size = {10, 1, 10}});
	const Entity door = stage.Put("Door", {});
	stage.Scene.TryGet<Transform>(door)->Position = {5, 5, 0};
	stage.Scene.Add(door, Collider{});
	stage.Scene.Add(door, RigidBody{});
	stage.Scene.Add(door, Joint{});
	stage.Begin();
	stage.Step(60);
	CHECK_TRUE("entity.Character.IsOnGround and entity.Character.Ground.Name == 'Floor'");
	CHECK_TRUE("not entity.Character.IsAtWall and not entity.Character.IsAtCeiling");
	CHECK_TRUE("entity.Character.GroundNormal.y > 0.9 and entity.Character.GroundVelocity == Vec3(0)");
	stage.Ask("entity.Character.FallsThrough = true");
	CHECK(stage.Its<Character>().FallsThrough);
	CHECK_TRUE("local j = World.Find('Door').Joint return not j.IsBroken and j.Force > 1 and j.Torque ~= nil and "
			   "j.Travel ~= nil");
	stage.Ask("World.Find('Door').Joint.IsBroken = true");
	stage.Step(10);
	CHECK_TRUE("World.Find('Door').WorldPosition.y < 4.95");
	CHECK_CONTAINS(stage.Deny("entity.Character.IsOnGround = true"), "cannot be set");
}

TEST_CASE("Tile maps are read and changed, and know their cells")
{
	Asked stage;
	stage.Scene.TryGet<Transform>(stage.Thing)->Position = {10, 0, 0};
	stage.Scene.Add(stage.Thing, TileMap{});
	stage.Begin();
	CHECK_TRUE("entity.TileMap:Get(3, 4) == nil");
	stage.Ask("entity.TileMap:Put(3, -4, 7)");
	CHECK_TRUE("entity.TileMap:Get(3, -4) == 7");
	CHECK_EQ(stage.Its<TileMap>().At({3, -4}), 7);
	CHECK_TRUE("local x, y = entity.TileMap:CellAt(Vec3(13.5, -3.5, 0)) return x == 3 and y == -4");
	stage.Ask("entity.TileMap:Put(3, -4)");
	CHECK_TRUE("entity.TileMap:Get(3, -4) == nil");
	CHECK_CONTAINS(stage.Deny("entity.TileMap:Put(3, 4, -7)"), "frame numbers start at 0");
	CHECK_CONTAINS(stage.Deny("entity.TileMap:Put(3000000, 4, 1)"), "too far away");
	CHECK_CONTAINS(stage.Deny("entity.TileMap:Put(3.5, 4, 1)"), "x has to be an integer");
}

TEST_CASE("A game that digs changes the edges of auto tiles")
{
	Asked stage;
	REQUIRE(SavePng(stage.Folder / "Ground.png", Tests::DrawAutoTiles(Tests::BlockLooks(), 3, 8)));
	stage.Assets.Refresh();
	const AssetId ground = stage.Assets.FindFile("Ground.png")->Id;
	AnyValue settings = stage.Assets.ReadValues(ground).Take();
	SpriteSheet& sheet = static_cast<TextureSettings*>(settings.Data())->Sheet;
	sheet.CellSize = {8, 8};
	sheet.AutoTiles = {{.Name = "Grass"}, {.Name = "Stone"}};
	for (const uint8_t sides : Tests::BlockLooks())
		sheet.AutoTiles[0].Frames.push_back(
			{.Frame = static_cast<int>(sheet.AutoTiles[0].Frames.size()), .Around = WriteSides(sides)});
	REQUIRE(stage.Assets.WriteValues(ground, settings));
	stage.Scene.Add(stage.Thing, TileMap{.Texture = ground, .CellSize = {1, 1}});
	stage.Begin();
	stage.Ask("for y = 0, 2 do for x = 0, 3 do entity.TileMap:Put(x, y, 'Grass') end end");
	const auto rows = [&]
	{
		std::string out;
		for (int y = 2; y >= 0; y--)
			for (int x = 0; x < 4; x++)
			{
				const int tile = stage.Its<TileMap>().At({x, y});
				out += tile == Tile::Nothing ? "." : std::to_string(tile);
			}
		return out;
	};
	CHECK_EQ(rows(), "011234456778");
	CHECK_CONTAINS(stage.Deny("entity.TileMap:Put(1, 1, 'Stone')"), "the auto tile \"Stone\" has no Frames");
	CHECK_EQ(rows(), "011234456778"); // Nor has it given those beside it an edge.
	stage.Ask("entity.TileMap:Put(3, 0) entity.TileMap:Put(3, 1) entity.TileMap:Put(3, 2)");
	CHECK_EQ(rows(), "012.345.678.");
	CHECK_TRUE("entity.TileMap:GetAutoTile(1, 1) == 'Grass' and entity.TileMap:GetAutoTile(3, 1) == nil");
	stage.Ask("entity.TileMap:Put(1, 1, 0)"); // By its number it is put as it is.
	CHECK_EQ(rows(), "012.305.678.");
	CHECK_CONTAINS(stage.Deny("entity.TileMap:Put(1, 1, 'Gras')"), "no auto tile named \"Gras\"");
	CHECK_CONTAINS(stage.Deny("entity.TileMap:Put(1, 1, {})"), "the name of an auto tile or nil");
	CHECK_CONTAINS(stage.Deny("entity.TileMap:Put(1, 1, 1.5)"), "not a number from 0, the name of an auto tile or nil");
}

TEST_CASE("Animators are told what to do")
{
	Asked stage;
	stage.Scene.Add(stage.Thing, Animator{.Motions = {{.Name = "Walk"}}});
	stage.Scene.Add(stage.Thing, SpriteAnimator{});
	stage.Scene.Add(stage.Thing, SoundSource{});
	stage.Begin();
	stage.Ask("entity.Animator:Play('Walk') entity.Animator:Set('Speed', 2) entity.Animator:Set('IsArmed', true) "
			  "entity.Animator:Fire('Jump')");
	CHECK_CONTAINS(stage.Deny("entity.Animator:Play('Wlak')"), "Did you mean 'Walk'?");
	stage.Ask("entity.Animator:Set('LookAtTarget', Vec3(1, 2, 3))");
	CHECK_TRUE("entity.Animator.Parameters[4].Name == 'LookAtTarget' and entity.Animator.Parameters[4].Z == 3");
	stage.Ask("entity.Animator:Set('FootRotation', Rotation.Degrees(0, 180, 0))");
	CHECK_TRUE("entity.Animator.Parameters[5].Y == 1 and math.abs(entity.Animator.Parameters[5].W) < 0.001");
	CHECK_CONTAINS(stage.Deny("entity.Animator:Set('Speed', 'fast')"), "a number, true or false");
	CHECK_CONTAINS(stage.Deny("entity.Animator:State()"), "no Animation Graph");
	CHECK_TRUE("entity.Animator:Progress('Run') == nil");
	stage.Ask("entity.SpriteAnimator:Play('Walk') entity.SoundSource:Play()");
	CHECK_TRUE("entity.SpriteAnimator.Seconds == 0 and not entity.SpriteAnimator.HasEnded and "
			   "entity.SoundSource.Seconds == 0");
}

TEST_CASE("What the player does is asked by the names of the actions")
{
	Asked stage;
	stage.Settings.Input.Actions = {
		{.Name = "Jump", .Kind = ActionKind::Button, .Bindings = {{.Control = InputControl::Space}}},
		{.Name = "Move", .Kind = ActionKind::Vector, .Bindings = {{.Control = InputControl::D}}}};
	stage.Begin();
	CHECK_TRUE("not Input.IsDown('Jump') and Input.Vector('Move') == Vec2(0, 0) and Input.Pointer() == Vec2(0, 0)");
	stage.Game->Push({InputControl::Space, 1});
	stage.Game->Push({InputControl::D, 1});
	stage.Game->Push({.Pointer = {30, 40}});
	stage.Step();
	CHECK_TRUE("Input.IsDown('Jump') and Input.WasPressed('Jump') and not Input.WasReleased('Jump')");
	CHECK_TRUE(
		"Input.Vector('Move') == Vec2(1, 0) and Input.Control('Space') == 1 and Input.Pointer() == Vec2(30, 40)");
	stage.Step();
	CHECK_TRUE("not Input.WasPressed('Jump')");
	CHECK_CONTAINS(stage.Deny("Input.IsDown('Jupm')"), "Did you mean 'Jump'?");
	CHECK_CONTAINS(stage.Deny("Input.Control('Spcae')"), "Did you mean 'Space'?");
	CHECK_CONTAINS(stage.Deny("Input.GetKeyDown('Space')"), "WasPressed");
}

TEST_CASE("The log, the game and the assets")
{
	Asked stage;
	stage.Write("Empty", "return {}");
	stage.Begin();
	const uint64_t before = Log::LastNumber();
	stage.Ask("print('a', 1, Vec2(1, 2)) Log.Info('b') Log.Warning(5) Log.Error(entity)");
	std::string said;
	for (const LogEntry& entry : Log::ReadAfter(before))
		if (entry.Source == "Script")
			said += std::format("{}{} ", static_cast<int>(entry.Level), entry.Message);
	CHECK_EQ(said, std::format("{0}a 1 (1, 2) {0}b {1}5 {2}entity \"Thing\" ", static_cast<int>(LogLevel::Info),
					   static_cast<int>(LogLevel::Warning), static_cast<int>(LogLevel::Error)));
	CHECK_TRUE("Game.Step() == 1 and Game.StepSeconds() == 1 / 60 and World.Scene() == ''");
	CHECK_TRUE("Assets.Get('Scripts/Empty.lua').Kind == 'Script' and Assets.Get('Scripts/Empty.lua').Name == 'Empty'");
	CHECK_TRUE("Assets.Get('Cube', 'Mesh').Kind == 'Mesh' and #Assets.All('Script') == 1 and #Assets.All() > 5");
	CHECK_TRUE(
		"Assets.Get('Cube') == Assets.Get('Cube') and Assets.Get('Scripts/Empty.lua').Path == 'Scripts/Empty.lua'");
	CHECK_TRUE("#Assets.Get('Cube').Id == 16");
	stage.Ask("entity:Add('MeshRenderer', { Mesh = 'Sphere' }) entity.MeshRenderer.Mesh = 'Cube'");
	CHECK_TRUE("entity.MeshRenderer.Mesh == Assets.Get('Cube')");
	CHECK_CONTAINS(stage.Deny("Assets.Get('Scripts/Emty.lua')"), "Did you mean 'Scripts/Empty.lua'?");
	CHECK_CONTAINS(stage.Deny("entity.MeshRenderer.Mesh = 'Scripts/Empty.lua'"), "Script");
	CHECK_CONTAINS(stage.Deny("entity.MeshRenderer.Mesh = Assets.Get('Scripts/Empty.lua')"), "Script");
	CHECK_CONTAINS(stage.Deny("Sound.Play('Cube')"), "there is no Sound \"Cube\"");
	CHECK_CONTAINS(stage.Deny("Sound.SetGroupVolume('Musik', 1)"), "Did you mean 'Music'?");
	stage.Ask("Sound.SetGroupVolume('Music', 0.5)");

	CHECK_EQ(stage.Ask("Graphics.Get().RayTracedShadows"), Json(false));
	stage.Ask("Graphics.Set({RayTracedShadows = true})");
	stage.Ask("Graphics.Set({RayTracedReflections = true})"); // What is not named stays.
	CHECK_EQ(stage.Ask("Graphics.Get().RayTracedShadows and Graphics.Get().RayTracedReflections"), Json(true));
	stage.Ask("Graphics.Set({RayTracedReflections = false})");
	CHECK_EQ(stage.Ask("Graphics.Get().RayTracedShadows"), Json(true));
	CHECK_CONTAINS(stage.Deny("Graphics.Set({RayTracedShadow = true})"), "Did you mean");
	stage.Step();
	CHECK_TRUE("Sound.GroupVolume('Music') == 0.5");
}

TEST_CASE("What a game saves is there the next time")
{
	Asked stage;
	const std::filesystem::path saves = stage.Folder / "Player/Saves";
	stage.Begin();
	// A game that is only tried out leaves nothing behind.
	CHECK_TRUE("Game.Save('Settings', { Speed = 2 }) ~= '' and Game.Load('Settings') == nil");

	stage.Play({.Saves = saves});
	stage.Step();
	CHECK_TRUE("Game.Load('Settings') == nil");
	CHECK_TRUE(
		"Game.Save('Settings', { Speed = 2.5, Name = 'Ünï', Best = { 3, 1 }, IsLoud = false, At = Vec2(1, 2) }) == ''");
	CHECK_TRUE("Game.Save('Nothing', {}) == '' and Game.Save('List', { 'a', 'b' }) == ''");
	stage.Play({.Saves = saves});
	stage.Step();
	stage.Ask("Shared.Was = Game.Load('Settings')");
	CHECK_TRUE("Shared.Was.Speed == 2.5 and Shared.Was.Name == 'Ünï' and Shared.Was.IsLoud == false");
	CHECK_TRUE("#Shared.Was.Best == 2 and Shared.Was.Best[1] == 3 and math.type(Shared.Was.Best[1]) == 'integer'");
	CHECK_TRUE("#Shared.Was.At == 2 and Shared.Was.At[2] == 2");
	CHECK_TRUE("next(Game.Load('Nothing')) == nil and Game.Load('List')[2] == 'b'");
	CHECK_TRUE("Game.Save('Settings', { Speed = 3 }) == '' and Game.Load('Settings').Name == nil");

	// Nothing outside the folder, and no name that some system does not know.
	for (const char* const name : {"", "../Settings", "a/b", "a\\\\b", "C:x", "NUL", "Settings "})
		CHECK_CONTAINS(stage.Deny(std::format("Game.Load('{}')", name)), "cannot be used as the name");
	CHECK_CONTAINS(stage.Deny("Game.Save('../Settings', {})"), "cannot be used as the name");
	CHECK_CONTAINS(stage.Deny("Game.Save('Settings', { Run = print })"), "values.Run is a function");
	CHECK_CONTAINS(
		stage.Deny("Game.Save('Settings', { Best = { 1, { Who = World.Create('Ann') } } })"), "values.Best[2].Who is");
	CHECK_CONTAINS(stage.Deny("Game.Save('Settings', { Speed = 1 / 0 })"), "values.Speed has to be a finite number");
	CHECK_CONTAINS(stage.Deny("Game.Save('Settings', { Game = Game })"), "values.Game belongs to the engine");
	CHECK_CONTAINS(stage.Deny("Game.Save('Settings', { 1, 2, Name = 'Ann' })"), "values is a list with gaps");
	CHECK_CONTAINS(stage.Deny("Game.Save('Settings', { [3.5] = 1 })"), "values is a list with gaps");
	CHECK_CONTAINS(stage.Deny("local all = {} all.Again = all Game.Save('Settings', all)"), "contains itself");
	CHECK_TRUE("Game.Load('Settings').Speed == 3");

	// Somebody has had their hands in it.
	for (const char* const text : {"", "{ \"Speed\": ", "5", "null"})
	{
		REQUIRE(WriteTextFile(saves / "Settings.json", text));
		const uint64_t before = Log::LastNumber();
		CHECK_TRUE("Game.Load('Settings') == nil");
		CHECK_EQ(Log::ReadAfter(before).size(), 1);
	}
	CHECK_TRUE("Game.Save('Settings', { Speed = 4 }) == '' and Game.Load('Settings').Speed == 4");
}

namespace
{

struct GustOfTest
{
	float Strength = 2;
	EntityId From;
	std::vector<vec3> Way;
};
void Describe(StructBuilder<GustOfTest>& type)
{
	type.Name("Gust").Field("Strength", &GustOfTest::Strength, {.Unit = "m/s", .Min = 0, .Max = 50});
	type.Field("From", &GustOfTest::From).Field("Way", &GustOfTest::Way);
}
struct DamageOfTest
{
	float Sum = 0;
	EntityId Last;
};
void Describe(StructBuilder<DamageOfTest>& type)
{
	type.Name("Damage").Field("Sum", &DamageOfTest::Sum).Field("Last", &DamageOfTest::Last);
}

} // namespace

TEST_CASE("Plugins have functions for scripts")
{
	const auto blow = [](const ScriptParts& parts, float seconds, uint64_t step, const void* arguments,
						  void* answer) -> Result<void>
	{
		const GustOfTest& gust = *static_cast<const GustOfTest*>(arguments);
		if (gust.Strength > 40)
			return Error{"nothing would be left standing"};
		CHECK_EQ(seconds, doctest::Approx(1.0 / 60));
		CHECK_GE(step, 1);
		DamageOfTest& damage = *static_cast<DamageOfTest*>(answer);
		damage.Sum = gust.Strength * static_cast<float>(gust.Way.size());
		damage.Last = gust.From;
		static_cast<void>(parts);
		return {};
	};
	const auto clear = [](const ScriptParts& parts, float, uint64_t, const void*, void*) -> Result<void>
	{
		std::vector<Entity> all;
		parts.Content.Each<Scripts>([&](Entity entity, const Scripts&) { all.push_back(entity); });
		for (const Entity entity : all)
			parts.Content.Destroy(entity);
		return {};
	};
	const std::vector<ScriptFunction> functions = {
		{"Blow", "example.wind", "Blows once.", &TypeOf<GustOfTest>(), &TypeOf<DamageOfTest>(), blow},
		{"Clear", "example.wind", "", nullptr, nullptr, clear},
		{"Clear", "example.other", "", nullptr, nullptr, clear},
	};

	Scripted stage;
	const Entity thing = stage.PutText(R"(
local Wind = Plugins["example.wind"]
local Thing = {}
function Thing:Update()
	local damage = Wind.Blow{ Strength = 3, From = self.Entity, Way = { Vec3(1, 0, 0), Vec3(2, 0, 0) } }
	Shared.Sum, Shared.IsMe = damage.Sum, damage.Last == self.Entity
	if Shared.IsOver then
		Wind.Clear()
		Shared.WasThere = self.Entity:IsAlive()
	end
end
return Thing)");
	stage.Play({.Functions = functions});
	stage.Step();
	stage.ExpectNoProblems();
	CHECK_EQ(WriteJson(stage.Run("return { Shared.Sum, Shared.IsMe }"), JsonStyle::Compact), "[6,true]");
	CHECK_EQ(stage.Run("return Plugins['example.wind'].Blow().Sum").AsReal(), 0);
	const auto refuse = [&](const std::string& call) { return stage.Refuse("Plugins['example.wind']." + call, thing); };
	CHECK_CONTAINS(refuse("Blow{ Strenth = 3 }"), "Did you mean 'Strength'?");
	CHECK_CONTAINS(refuse("Blow{ Strength = 60 }"),
		"Plugins[\"example.wind\"].Blow: Blow.Strength has to be a number from 0 to 50 (m/s)");
	CHECK_CONTAINS(refuse("Blow{ Strength = 45 }"), "Plugins[\"example.wind\"].Blow: nothing would be left standing");
	CHECK_CONTAINS(refuse("Blow(3)"), "takes one table with named arguments, Blow{ Strength = … }, not the number 3");
	CHECK_CONTAINS(refuse("Blow({}, 1)"), "not 2 values");
	CHECK_CONTAINS(refuse("Clear{}"), "takes no arguments");
	CHECK_CONTAINS(refuse("Blov()"), "example.wind has no 'Blov'. Did you mean 'Blow'?");
	CHECK_CONTAINS(refuse("Blow = 3"), "cannot be changed");
	CHECK_CONTAINS(stage.Refuse("Plugins['example.wnd'].Blow()"), "Did you mean 'example.wind'?");

	// It may even take away the entity whose script called it.
	stage.Run("Shared.IsOver = true");
	stage.Step(2);
	stage.ExpectNoProblems();
	CHECK_EQ(stage.Run("return Shared.WasThere").AsBool(), false);
	CHECK_EQ(stage.Game->Content().Count(), 0);

	stage.Play();
	stage.Step();
	CHECK_CONTAINS(
		stage.Game->Scripts().Problems().at(0).What.Describe(), "Plugins has no 'example.wind'. It is empty");
}

TEST_CASE("Scripts wait for what plugins have begun")
{
	int asked = 0, most = 3;
	const std::vector<ScriptFunction> functions = {{"WaitForWind", "example.wind", "", nullptr, nullptr,
		[&](const ScriptParts&, float, uint64_t, const void*, void* answer) -> Result<void>
		{
			if (most < 0)
				return Error{"there is no wind"};
			if (most > 0)
				*static_cast<ScriptWait*>(answer) = [&] { return ++asked > most; };
			return {};
		},
		true}};
	Scripted stage;
	const Entity thing = stage.PutText(R"(
local Thing = {}
function Thing:Sail()
	self:Run(function()
		Shared.Begun = Game.Step()
		Shared.Answer = Plugins["example.wind"].WaitForWind()
		Shared.Over = Game.Step()
	end)
end
return Thing)");
	stage.Play({.Functions = functions});
	stage.Step();
	const auto over = [&] { return stage.Run("return Shared.Over and Shared.Over - Shared.Begun or -1").AsReal(); };
	stage.Run("self:Sail()", thing);
	CHECK_EQ(asked, 1); // At once: it may be over already.
	stage.Step(2);
	CHECK_EQ(asked, 3);
	CHECK_EQ(over(), -1);
	stage.Step(3);
	CHECK_EQ(asked, 4); // And not any more.
	CHECK_EQ(over(), 3);
	CHECK(stage.Run("return Shared.Answer == nil").AsBool());

	// Nothing to wait for.
	most = 0;
	stage.Run("Shared.Over = nil; self:Sail()", thing);
	CHECK_EQ(over(), 0);
	CHECK_CONTAINS(stage.Refuse("Plugins['example.wind'].WaitForWind()"), "only works in a function that was started");
	stage.ExpectNoProblems();
	most = -1;
	stage.Run("self:Sail()", thing);
	CHECK_CONTAINS(stage.Game->Scripts().Problems().at(0).What.Describe(), "there is no wind");
}

TEST_CASE("Plugins begin what scripts have")
{
	Scripted stage;
	uint64_t mine = 0;
	const std::vector<ScriptFunction> functions = {{"StopMe", "example.wind", "", nullptr, nullptr,
		[&](const ScriptParts& parts, float, uint64_t, const void*, void*) -> Result<void>
		{
			parts.Scripts->Stop(mine);
			return {};
		}}};
	const AssetId other =
		stage.Write("Other", "local Other = {} function Other:Ring() Shared.Rung = 'Other' end return Other");
	const AssetId door = stage.Write("Door", R"(
local Door = {}
Door.Values = { {"Seconds", 0.1} }
Door.Color = "red"
function Door:Open()
	Shared.State = "opens"
	Wait(self.Seconds)
	Shared.State = "is open"
end
function Door:Ring() Shared.Rung = "Door" end
function Door:Break() error("it is stuck") end
function Door:Leave()
	Shared.State = "leaves"
	Plugins["example.wind"].StopMe()
	Shared.State = "has said so"
	Wait(0)
	Shared.State = "is still there"
end
return Door)");
	const Entity house = stage.Put("House", {{.Script = other}, {.Script = door}}), empty = stage.Put("Empty", {});
	const EntityId id = stage.Scene.IdOf(house), emptyId = stage.Scene.IdOf(empty);
	stage.Play({.Functions = functions});
	ScriptAccess& scripts = stage.Game->Scripts();
	const Entity owner = stage.Game->Content().Find(id), nobody = stage.Game->Content().Find(emptyId);
	const auto state = [&] { return stage.Run("return Shared.State or ''").AsString(); };

	// Also before the first step.
	const uint64_t opens = scripts.Run(owner, "Open");
	CHECK_NE(opens, 0);
	CHECK(scripts.IsRunning(opens));
	CHECK_EQ(state(), "opens");
	stage.Step(4);
	CHECK(scripts.IsRunning(opens));
	stage.Step(4);
	CHECK_FALSE(scripts.IsRunning(opens));
	CHECK_EQ(state(), "is open");

	CHECK(scripts.Has(owner, "Open"));
	CHECK_FALSE(scripts.Has(owner, "Close"));
	CHECK_FALSE(scripts.Has(owner, "Color"));
	CHECK_FALSE(scripts.Has(owner, "Entity"));
	CHECK_FALSE(scripts.Has(nobody, "Open"));
	CHECK_EQ(scripts.Run(owner, "Close"), 0);
	CHECK_EQ(scripts.Run(nobody, "Open"), 0);
	CHECK_FALSE(scripts.IsRunning(0));
	// The first that has it, and what does not wait is over at once.
	const uint64_t rings = scripts.Run(owner, "Ring");
	CHECK_GT(rings, opens);
	CHECK_FALSE(scripts.IsRunning(rings));
	CHECK_EQ(stage.Run("return Shared.Rung").AsString(), "Other");

	// Stopped from outside, and by what it calls itself.
	const uint64_t second = scripts.Run(owner, "Open");
	scripts.Stop(second);
	CHECK_FALSE(scripts.IsRunning(second));
	stage.Step(10);
	CHECK_EQ(state(), "opens");
	scripts.Stop(second);
	scripts.Stop(0);
	mine = second + 1;
	CHECK_EQ(scripts.Run(owner, "Leave"), mine);
	CHECK_FALSE(scripts.IsRunning(mine));
	stage.Step(3);
	CHECK_EQ(state(), "has said so");
	stage.ExpectNoProblems();

	// A mistake is told as every other one, and nothing of that script runs any more.
	const uint64_t waits = scripts.Run(owner, "Open"), breaks = scripts.Run(owner, "Break");
	CHECK_NE(breaks, 0);
	CHECK_FALSE(scripts.IsRunning(breaks));
	CHECK_FALSE(scripts.IsRunning(waits));
	CHECK_EQ(scripts.Run(owner, "Open"), 0);
	CHECK_CONTAINS(stage.Game->Scripts().Problems().at(0).What.Describe(), "it is stuck");

	// It is over with its entity.
	stage.Play({.Functions = functions});
	ScriptAccess& again = stage.Game->Scripts();
	stage.Step();
	const Entity last = stage.Game->Content().Find(id);
	const uint64_t run = again.Run(last, "Open");
	CHECK(again.IsRunning(run));
	stage.Game->Content().Destroy(last);
	stage.Step();
	CHECK_FALSE(again.IsRunning(run));
	CHECK_EQ(again.Run(last, "Open"), 0);
	stage.ExpectNoProblems();

	Scripted bare; // Without a script there is no Lua.
	const Entity alone = bare.Put("Alone", {});
	bare.Play();
	CHECK_EQ(bare.Game->Scripts().Run(bare.Game->Content().Find(bare.Scene.IdOf(alone)), "Open"), 0);
	CHECK_FALSE(bare.Game->Scripts().Has(alone, "Open"));
}

TEST_CASE("What a function waits for can fail, or call the function off")
{
	uint64_t mine = 0;
	ScriptAccess* scripts = nullptr;
	const std::vector<ScriptFunction> functions = {
		{"StopMe", "example.wind", "", nullptr, nullptr,
			[&](const ScriptParts& parts, float, uint64_t, const void*, void*) -> Result<void>
			{
				parts.Scripts->Stop(mine);
				return {};
			}},
		{"WaitAndStop", "example.wind", "", nullptr, nullptr,
			[&](const ScriptParts&, float, uint64_t, const void*, void* answer) -> Result<void>
			{
				*static_cast<ScriptWait*>(answer) = [&, asked = 0]() mutable
				{
					if (asked++ > 0)
						scripts->Stop(mine);
					return asked > 1;
				};
				return {};
			},
			true}};
	Scripted stage;
	const EntityId id = stage.Scene.IdOf(stage.PutText(R"(
local Thing = {}
function Thing:Fail() WaitUntil(function() if Shared.Ready then error("cannot tell") end end) end
function Thing:Leave()
	WaitUntil(function() if Shared.Ready then Plugins["example.wind"].StopMe() end return Shared.Ready end)
	Shared.State = "went on"
end
function Thing:LeaveWind()
	Plugins["example.wind"].WaitAndStop()
	Shared.State = "went on"
end
return Thing)"));
	const auto begin = [&](const char* name)
	{
		stage.Play({.Functions = functions});
		scripts = &stage.Game->Scripts();
		stage.Step();
		mine = scripts->Run(stage.Game->Content().Find(id), name);
		REQUIRE(scripts->IsRunning(mine));
		stage.Run("Shared.Ready = true");
		stage.Step(3);
		CHECK_FALSE(scripts->IsRunning(mine));
		return stage.Run("return Shared.State or ''").AsString();
	};
	CHECK_EQ(begin("Leave"), "");
	stage.ExpectNoProblems();
	CHECK_EQ(begin("LeaveWind"), "");
	stage.ExpectNoProblems();
	CHECK_EQ(begin("Fail"), "");
	CHECK_CONTAINS(stage.Game->Scripts().Problems().at(0).What.Describe(), "cannot tell");
	// Nor does it run on once the script is mended, so that whoever waits for it is not kept waiting.
	stage.Write("Thing", "local Thing = {} function Thing:Wait() Wait(100) end return Thing");
	stage.Step();
	CHECK(scripts->IsRunning(scripts->Run(stage.Game->Content().Find(id), "Wait")));
	CHECK_FALSE(scripts->IsRunning(mine));
}

TEST_CASE("Everything that scripts can do is described")
{
	const ScriptApi& api = GetScriptApi();
	CHECK_GT(api.Entries.size(), 140);
	for (const ApiEntry& entry : api.Entries)
	{
		INFO(entry.Describe());
		CHECK_FALSE(entry.Name.empty());
		CHECK((entry.Note.empty() || entry.Note.ends_with('.') || entry.Note.ends_with("...") ||
			   entry.Note.ends_with('}')));
	}
	for (const ApiOwner& owner : api.Owners)
	{
		INFO(owner.Name);
		CHECK((owner.Name.empty() || !owner.Note.empty() || owner.Is == ApiOwner::Kind::Component));
	}
}

} // namespace Engine
