#include "Engine/Assets/BuiltIn.h"
#include "Engine/Core/Log.h"
#include "Engine/Physics/SolidGround.h"
#include "Engine/Terrain/Terrain.h"
#include "PhysicsFixture.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <random>
#include <string_view>

using namespace Engine;

TEST_SUITE_BEGIN("TerrainPhysics");

namespace
{

const Collider s_Land{.Shape = ColliderShape::Terrain};
constexpr LayerShares s_First = {255, 0, 0, 0}, s_Second = {0, 255, 0, 0}, s_Third = {0, 0, 255, 0};

// Hills that rise by 24 cm over a cell at most.
float HillAt(ivec2 corner)
{
	const vec2 at(corner);
	return 0.8f * std::sin(at.x * 0.3f) + 0.6f * std::cos(at.y * 0.25f);
}
Ground MakeHills(ivec2 blocks)
{
	const Ground flat(blocks);
	return flat.WithHeights(ivec2(0), flat.Cells(), [](ivec2 corner, float) { return HillAt(corner); });
}

struct Grounded : Physical
{
	Entity Lay(const std::string& name, const vec3& at, Ground ground, const Collider& collider = s_Land)
	{
		const Entity entity = Make(name, at, collider);
		Content.Add(entity, Terrain{.Dug = std::make_shared<const Ground>(std::move(ground))});
		return entity;
	}
	Terrain& TerrainOf(Entity land) { return *Content.TryGet<Terrain>(land); }
	PlacedGround PlacedOf(Entity land) { return *PlaceGround(TerrainOf(land), Assets, WorldMatrix(Content, land)); }
	// All corners from one to another get this height. They are counted from the middle of the terrain.
	void Level(Entity land, ivec2 first, ivec2 last, float height)
	{
		Terrain& terrain = TerrainOf(land);
		const ivec2 middle = terrain.Dug->Cells() / 2;
		terrain.Dug = std::make_shared<const Ground>(
			terrain.Dug->WithHeights(middle + first, middle + last, [&](ivec2, float) { return height; }));
	}
	void Paint(Entity land, ivec2 first, ivec2 last, LayerShares shares)
	{
		Terrain& terrain = TerrainOf(land);
		const ivec2 middle = terrain.Dug->Cells() / 2;
		terrain.Dug = std::make_shared<const Ground>(
			terrain.Dug->WithShares(middle + first, middle + last, [&](ivec2, LayerShares) { return shares; }));
	}
	// How far something is above the terrain that it is over.
	float Above(Entity land, Entity entity)
	{
		const std::optional<vec3> place = PlacedOf(land).PlaceAt(At(entity));
		REQUIRE(place);
		return At(entity).y - place->y;
	}
	std::optional<PhysicsHit> LookDown(float x, float z) { return Get().CastRay({x, 50, z}, {0, -1, 0}, 100); }
	SolidGround& Kept() { return Assets.Kept<SolidGround>(); }
	size_t CountWarnings(std::string_view words) const // Since the test began.
	{
		size_t count = 0;
		for (const LogEntry& entry : Log::ReadAfter(m_Before))
			count += entry.Message.find(words) != std::string::npos;
		return count;
	}

private:
	uint64_t m_Before = Log::LastNumber();
};

} // namespace

TEST_CASE_FIXTURE(Grounded, "A terrain is solid exactly where it is drawn")
{
	const quat turned = glm::angleAxis(glm::radians(30.0f), vec3(0, 1, 0));
	const quat tilted = glm::angleAxis(glm::radians(20.0f), glm::normalize(vec3(1, 0, 2)));
	const Transform places[] = {{}, {.Position = {400, 3, -5}, .Rotation = turned, .Scale = {1.5f, 2, 1}},
		{.Position = {0, -20, 400}, .Rotation = tilted}, {.Position = {400, 7, 400}, .Scale = {-1, 1, 1}}};
	std::vector<Entity> lands;
	for (const Transform& place : places)
	{
		lands.push_back(Lay("Land", vec3(0), MakeHills({2, 1})));
		*Content.TryGet<Transform>(lands.back()) = place;
		TerrainOf(lands.back()).Spacing = 0.5f;
	}
	std::mt19937 random(5);
	for (size_t i = 0; i < lands.size(); i++)
	{
		CAPTURE(i);
		const PlacedGround placed = PlacedOf(lands[i]);
		for (int j = 0; j < 200; j++)
		{
			// Once in each of the two triangles of a cell, away from their edges.
			const vec2 inCell = j % 2 ? vec2(0.3f, 0.6f) : vec2(0.6f, 0.3f);
			const vec2 at = vec2(random() % 254 + 1, random() % 126 + 1) + inCell;
			const vec3 place(placed.WorldFromCells * vec4(at.x, *placed.Cells->HeightAt(at), at.y, 1));
			const vec3 normal = *placed.NormalAt(place);
			const std::optional<PhysicsHit> hit = Get().CastRay(place + normal, -normal, 2);
			REQUIRE(hit);
			CHECK_EQ(hit->Thing, lands[i]);
			CHECK_LT(glm::distance(hit->Position, place), 0.002f);
			CHECK_GT(glm::dot(hit->Normal, normal), 0.9999f);
		}
	}
	// It ends where its last cells do: 64 m and 32 m from its middle.
	CHECK(LookDown(63.9f, 31.9f));
	CHECK_FALSE(LookDown(64.1f, 0));
	CHECK_FALSE(LookDown(0, 32.1f));
	CHECK_EQ(Get().Overlap({.Size = {1, 10, 1}}, vec3(0), quat(1, 0, 0, 0)), std::vector{lands[0]});
}

TEST_CASE_FIXTURE(Grounded, "Things slide and roll over where blocks meet as over one plate")
{
	const Entity land = Lay("Land", vec3(0), Ground({2, 2})); // Four blocks meet in its middle.
	TerrainOf(land).Layer1.Friction = Collider().Friction;
	Make("Plate", {0, -0.5f, 200}, {.Size = {40, 1, 40}});
	struct Roller
	{
		Entity Here, There;
	};
	std::vector<Roller> rollers;
	for (const Collider& collider :
		{Collider{.Shape = ColliderShape::Sphere, .Radius = 0.3f}, Collider{.Size = vec3(0.6f), .Friction = 0}})
	{
		const float z = -2 + static_cast<float>(rollers.size());
		const Body body{.Damping = 0, .AngularDamping = 0, .Velocity = {4, 0, 1}};
		rollers.push_back(
			{MakeBody("Here", {-8, 0.3f, z}, collider, body), MakeBody("There", {-8, 0.3f, 200 + z}, collider, body)});
	}
	for (int i = 0; i < 240; i++)
	{
		Step();
		for (const Roller& roller : rollers)
		{
			CHECK_LT(std::abs(At(roller.Here).y - At(roller.There).y), 0.002f);
			CHECK_LT(glm::distance(BodyOf(roller.Here).Velocity, BodyOf(roller.There).Velocity), 0.05f);
		}
	}
	for (const Roller& roller : rollers) // Over both lines.
	{
		CHECK_GT(At(roller.Here).x, 2);
		CHECK_GT(At(roller.Here).z, 0.5f);
	}
	CHECK_EQ(TouchesOf(rollers[1].Here), "Stays Land; ");
}

TEST_CASE_FIXTURE(Grounded, "A figure walks over hills and over where blocks meet, and a ball rolls into a valley")
{
	const Entity land = Lay("Land", vec3(0), MakeHills({2, 2}));
	const Entity figure = MakeFigure({-10, HillAt({118, 128}) + 0.85f, 0});
	const Entity ball = MakeBody("Ball", {20, 3, 20}, s_Ball);
	Step(30);
	for (int i = 0; i < 400; i++)
	{
		Walk(figure, 3, 1);
		CHECK(Of(figure).IsOnGround);
		CHECK_FALSE(Of(figure).IsAtWall);
		CHECK_GT(Above(land, figure), 0.76f);
		CHECK_LT(Above(land, figure), 0.92f);
	}
	CHECK_GT(At(figure).x, 5);
	CHECK_EQ(Of(figure).Ground, Content.IdOf(land));
	CHECK_GT(Above(land, ball), 0.45f);
	CHECK_LT(Above(land, ball), 0.6f);
}

TEST_CASE_FIXTURE(Grounded, "What is solid of a block is made once and kept for as long as there is the block")
{
	const Entity land = Lay("Land", vec3(0), Ground({4, 4}));
	Step();
	CHECK_EQ(Kept().CountMade(), 1); // All of them are the same one.
	Level(land, {10, 10}, {12, 12}, -1);
	Step();
	CHECK_EQ(Kept().CountMade(), 2);
	CHECK_EQ(LookDown(11.3f, 11.6f)->Position.y, doctest::Approx(-1).epsilon(0.001));
	Level(land, {0, 0}, {0, 0}, 2); // It is a corner of four blocks.
	Step();
	CHECK_EQ(Kept().CountMade(), 6);
	Paint(land, {-20, -20}, {20, 20}, s_Second);
	Step(3);
	CHECK_EQ(Kept().CountMade(), 6);
	Physics.reset(); // The game begins again.
	Step();
	CHECK_EQ(Kept().CountMade(), 6);
	CHECK_EQ(LookDown(11.3f, 11.6f)->Position.y, doctest::Approx(-1).epsilon(0.001));

	for (int i = 0; i < 10; i++)
	{
		const auto height = static_cast<float>(-2 - i);
		Level(land, {10, 10}, {12, 12}, height);
		Step();
		CHECK_EQ(LookDown(11.3f, 11.6f)->Position.y, doctest::Approx(height).epsilon(0.001));
	}
	CHECK_EQ(Kept().CountMade(), 16);
	CHECK_EQ(Kept().CountKept(), 6); // The flat one, four that are not, and what the last of these was before.

	TerrainOf(land).Spacing = 2;
	Step();
	CHECK_EQ(Kept().CountMade(), 21);
	CHECK_EQ(LookDown(22.6f, 23.2f)->Position.y, doctest::Approx(-11).epsilon(0.001));
	const Entity other = Make("Other", {1000, 0, 0}, s_Land);
	Content.Add(other, TerrainOf(land));
	Step();
	CHECK_EQ(Kept().CountMade(), 21);
	CHECK_EQ(LookDown(1000, 100)->Thing, other);
}

TEST_CASE_FIXTURE(Grounded, "Who digs wakes what lies there, and nothing else")
{
	const Entity land = Lay("Land", vec3(0), Ground({2, 2}));
	const Entity above = MakeBody("Above", {20, 0.5f, 20}, s_Box);
	const Entity beside = MakeBody("Beside", {27, 0.5f, 20}, s_Box), other = MakeBody("Other", {-20, 0.5f, 5}, s_Box);
	Step(180);
	for (const Entity entity : {above, beside, other})
		REQUIRE(BodyOf(entity).IsAsleep);
	const vec3 before = At(beside);
	Level(land, {17, 17}, {23, 23}, -3);
	Step();
	CHECK_FALSE(BodyOf(above).IsAsleep);
	CHECK(BodyOf(beside).IsAsleep); // Although it lies on the same block.
	CHECK(BodyOf(other).IsAsleep);
	Step(300);
	CHECK_EQ(At(above).y, doctest::Approx(-2.5).epsilon(0.01));
	CHECK_EQ(At(beside), before);
	REQUIRE_EQ(Get().Counts().Awake, 0);

	// Another block with the same heights is nothing new.
	const Ground& now = *TerrainOf(land).Dug;
	std::vector<Ground::HeightsPointer> blocks = now.HeightBlocks();
	for (Ground::HeightsPointer& block : blocks)
		block = std::make_shared<const HeightBlock>(std::vector(block->Heights()));
	TerrainOf(land).Dug = std::make_shared<const Ground>(now.Blocks(), std::move(blocks), now.LayerBlocks());
	Step();
	CHECK_EQ(Get().Counts().Awake, 0);
	Level(land, {17, 17}, {23, 23}, -4); // And it goes on from there.
	Step();
	CHECK_EQ(Get().Counts().Awake, 1);
}

TEST_CASE_FIXTURE(Grounded, "What is held to a terrain stays held as it is while somebody digs")
{
	const Entity land = Lay("Land", vec3(0), Ground({1, 1}));
	const Entity gate = MakeBody("Gate", {0, 5, 0}, {.Size = {2, 1, 0.2f}});
	Content.Add(gate, Joint{.Other = Content.IdOf(land), .Motor = JointMotor::Target, .Target = 90, .Strength = 1000});
	Step(120);
	const quat before = Content.TryGet<Transform>(gate)->Rotation;
	REQUIRE_EQ(std::abs(glm::dot(before, quat(1, 0, 0, 0))), doctest::Approx(std::sqrt(0.5)).epsilon(0.01));
	Level(land, {20, 20}, {25, 25}, -3);
	Step(120);
	// Were it held anew, it would count from where it stands now and turn on.
	CHECK_GT(std::abs(glm::dot(Content.TryGet<Transform>(gate)->Rotation, before)), 0.999f);
	CHECK_EQ(Content.TryGet<Joint>(gate)->Travel, doctest::Approx(90).epsilon(0.01));
	CHECK_EQ(At(gate).y, doctest::Approx(5).epsilon(0.002));
	CHECK_EQ(LookDown(22.3f, 22.6f)->Position.y, doctest::Approx(-3).epsilon(0.001));
}

TEST_CASE_FIXTURE(Grounded, "How the ground holds comes from what is painted there, also while it is painted")
{
	const float rise = 0.3f; // 17 degrees.
	const Entity land = Lay("Slope", vec3(0),
		Ground({1, 1}).WithHeights(
			{0, 0}, {128, 128}, [&](ivec2 corner, float) { return rise * static_cast<float>(corner.x - 64); }));
	Terrain& terrain = TerrainOf(land);
	terrain.Layer1.Friction = 1;
	terrain.Layer2.Friction = 0;
	terrain.Layer3.Friction = 1;
	Paint(land, {-64, 0}, {63, 63}, s_Second);
	const vec3 up = glm::normalize(vec3(-rise, 1, 0));
	const auto put = [&](float z)
	{
		const Entity crate = MakeBody(
			"Crate", vec3(20, 20 * rise, z) + up * 0.25f, {.Size = {1, 0.5f, 1}, .Friction = 1}, {.Damping = 0});
		Content.TryGet<Transform>(crate)->Rotation = glm::angleAxis(std::atan(rise), vec3(0, 0, 1));
		return crate;
	};
	const Entity held = put(-10), slides = put(10), other = put(-40);
	Step(120);
	CHECK_EQ(At(held).x, doctest::Approx(20).epsilon(0.003));
	// g sin(17°) t² / 2 along the slope.
	CHECK_EQ(20 - At(slides).x, doctest::Approx(9.81 * rise / (1 + rise * rise) * 2).epsilon(0.05));
	Step(180);
	REQUIRE(BodyOf(held).IsAsleep);
	REQUIRE(BodyOf(other).IsAsleep);

	const float before = At(held).x;
	Paint(land, {-64, -20}, {63, -1}, s_Second); // Ice under the one,
	Paint(land, {-64, -50}, {63, -30}, s_Third); // and under the other what holds as well as before.
	Step();
	CHECK_FALSE(BodyOf(held).IsAsleep);
	CHECK(BodyOf(other).IsAsleep);
	Step(60);
	CHECK_LT(At(held).x, before - 1);
	CHECK(BodyOf(other).IsAsleep);

	TerrainOf(land).Layer3.Friction = 0; // The layer itself has become ice.
	Step(60);
	CHECK_LT(At(other).x, 19);
	CHECK_EQ(Kept().CountMade(), 1);
}

TEST_CASE_FIXTURE(Grounded, "Where layers are mixed the ground holds as they do together")
{
	const Entity land = Lay("Land", vec3(0), Ground({1, 1}), {.Shape = ColliderShape::Terrain, .Friction = 0});
	TerrainOf(land).Layer1.Friction = 0.2f;
	TerrainOf(land).Layer2.Friction = 1;
	Paint(land, {-64, 0}, {63, 63}, {102, 153, 0, 0}); // 40 % and 60 %.
	const Collider sledge{.Size = {2, 0.4f, 2}, .Friction = 1};
	const Body body{.Damping = 0, .Velocity = {5, 0, 0}};
	const Entity first = MakeBody("First", {-20, 0.2f, -20}, sledge, body);
	const Entity mixed = MakeBody("Mixed", {-20, 0.2f, 20}, sledge, body);
	Step(180);
	const auto wayWith = [](double friction) { return 25 / (2 * 9.81 * std::sqrt(friction)); };
	CHECK_EQ(At(first).x + 20, doctest::Approx(wayWith(0.2)).epsilon(0.06));
	CHECK_EQ(At(mixed).x + 20, doctest::Approx(wayWith(0.68)).epsilon(0.06));
}

TEST_CASE_FIXTURE(Grounded, "Small things that fall fast stay above the ground, and tell how hard they came down")
{
	Lay("Flat", vec3(0), Ground({1, 1}));
	const Entity hills = Lay("Hills", {500, 0, 0}, MakeHills({2, 2}));
	const Collider pebble{.Shape = ColliderShape::Sphere, .Radius = 0.05f};
	std::vector<Entity> falling, thrown;
	std::vector<float> fallen, speeds(40);
	for (int i = 0; i < 40; i++)
	{
		// In each step they go by 25 cm, five times as far as they reach.
		fallen.push_back(11 + static_cast<float>(i) * 0.037f);
		falling.push_back(MakeBody("Falling", {i - 20, fallen.back() + 0.05f, 3}, pebble, {.Damping = 0}));
		thrown.push_back(MakeBody("Thrown", {460 + i, 6 + static_cast<float>(i) * 0.05f, i - 20}, pebble,
			{.Damping = 0, .Velocity = {30, -40, 5}}));
	}
	for (int i = 0; i < 150; i++)
	{
		Step();
		for (size_t j = 0; j < falling.size(); j++)
		{
			CHECK_GT(At(falling[j]).y, 0);
			CHECK_GT(Above(hills, thrown[j]), 0);
			Get().EachTouch(falling[j],
				[&](const Touch& touch)
				{
					if (touch.Phase == TouchPhase::Begins && speeds[j] == 0)
						speeds[j] = touch.Speed;
				});
		}
	}
	for (size_t j = 0; j < falling.size(); j++)
	{
		CAPTURE(j);
		CHECK_EQ(speeds[j], doctest::Approx(std::sqrt(2 * 9.81 * fallen[j])).epsilon(0.03));
		CHECK_LT(At(falling[j]).y, 0.06f); // It has not been thrown up either.
	}
}

TEST_CASE_FIXTURE(Grounded, "What the ground rises over ends up on it, without being thrown")
{
	const Entity land = Lay("Land", vec3(0), Ground({2, 2}));
	struct Riser
	{
		Entity At;
		float Middle; // How far above the ground it is when it lies there.
	};
	const std::vector<Riser> risers = {{MakeBody("Ball", {0, 0.5f, 0}, s_Ball), 0.5f},
		{MakeBody("Pebble", {3, 0.1f, 0}, {.Shape = ColliderShape::Sphere, .Radius = 0.1f}), 0.1f},
		{MakeBody("Crate", {6, 0.5f, 0}, s_Box), 0.5f}, {MakeFigure({9, 0.8f, 0}), 0.8f}};
	const Entity other = MakeBody("Other", {30, 0.5f, 0}, s_Box);
	const Entity under = MakeBody("Under", {3, -5, 0}, s_Ball, {.GravityScale = 0});
	Step(120);
	Level(land, {-5, -5}, {14, 5}, 3);
	for (int i = 0; i < 120; i++)
	{
		Step();
		for (const Riser& riser : risers)
		{
			CAPTURE(Content.NameOf(riser.At));
			CHECK_GT(At(riser.At).y, 3 + riser.Middle - 0.04f); // From the first step on.
			CHECK_LT(At(riser.At).y, 3 + riser.Middle + 0.04f);
		}
	}
	CHECK(Of(risers[3].At).IsOnGround);
	CHECK_EQ(At(other).y, doctest::Approx(0.5).epsilon(0.03));
	CHECK_EQ(At(under).y, -5); // It was not above it before, so it is where it wants to be.

	Level(land, {-5, -5}, {14, 5}, 0); // And down again, as everything falls.
	Step(120);
	for (const Riser& riser : risers)
		CHECK_EQ(At(riser.At).y, doctest::Approx(riser.Middle).epsilon(0.03));
}

TEST_CASE_FIXTURE(Grounded, "What ignores a terrain's layer falls through it for good")
{
	Layers = {{"Ghosts", {"Ground"}}, {"Ground", {}}};
	Lay("Land", vec3(0), Ground({1, 1}), {.Shape = ColliderShape::Terrain, .Layer = "Ground"});
	const Entity ghost = MakeBody("Ghost", {0, 2, 0}, {.Shape = ColliderShape::Sphere, .Layer = "Ghosts"});
	const Entity ball = MakeBody("Ball", {5, 2, 0}, s_Ball);
	Step(90);
	CHECK_LT(At(ghost).y, -5);
	CHECK_EQ(At(ball).y, doctest::Approx(0.5).epsilon(0.03));
}

TEST_CASE_FIXTURE(Grounded, "A terrain can be carried about with what is on it, and dug into on the way")
{
	const Entity lift = Lay("Lift", vec3(0), Ground({1, 1}));
	TerrainOf(lift).Spacing = 0.1f;
	Content.Add(lift, Body{.Kind = BodyKind::Kinematic, .Velocity = {0, 3, 0}});
	const Entity pebble = MakeBody("Pebble", {0, 0.1f, 0}, {.Shape = ColliderShape::Sphere, .Radius = 0.1f});
	const Entity crate = MakeBody("Crate", {3, 0.5f, 0}, s_Box);
	// Things of triangles pass through each other, and a trigger of them does not notice the terrain.
	const Entity net = MakeBody("Net", {-3, 4, 0},
		{.Shape = ColliderShape::Mesh, .Mesh = BuiltInMesh("Cube"), .IsTrigger = true}, {.Kind = BodyKind::Kinematic});
	const auto step = [&](int count)
	{
		for (int i = 0; i < count; i++)
		{
			Step();
			CHECK_EQ(TouchesOf(net), "");
		}
	};
	step(60);
	CHECK_EQ(At(lift).y, doctest::Approx(3));
	CHECK_EQ(At(pebble).y, doctest::Approx(3.1).epsilon(0.01));
	Level(lift, {-6, -6}, {6, 6}, -0.5f);
	step(60);
	CHECK_EQ(At(lift).y, doctest::Approx(6));
	CHECK_EQ(At(pebble).y, doctest::Approx(5.6).epsilon(0.01));
	CHECK_EQ(At(crate).y, doctest::Approx(6.5).epsilon(0.01));
}

TEST_CASE_FIXTURE(Grounded, "A terrain that comes later, changes or goes is noticed")
{
	const Entity land = Make("Land", vec3(0), s_Land);
	Step();
	CHECK_FALSE(LookDown(50, 50));
	CHECK_EQ(CountWarnings("Land: its Collider is made of a Terrain, but it has none"), 1);
	Content.Add(land, Terrain{.Dug = std::make_shared<const Ground>(ivec2(1, 1), 2.0f)});
	Step();
	REQUIRE(LookDown(50, 50));
	CHECK_EQ(LookDown(50, 50)->Position.y, doctest::Approx(2).epsilon(0.001));
	TerrainOf(land).Spacing = 0.5f;
	Step();
	CHECK_FALSE(LookDown(50, 50));
	CHECK(LookDown(30, 30));
	TerrainOf(land).Dug = std::make_shared<const Ground>(ivec2(2, 2), 4.0f);
	Step();
	REQUIRE(LookDown(50, 50));
	CHECK_EQ(LookDown(50, 50)->Position.y, doctest::Approx(4).epsilon(0.001));
	Content.Remove<Terrain>(land);
	Step();
	CHECK_FALSE(LookDown(50, 50));
}

TEST_CASE_FIXTURE(Grounded, "A terrain that cannot be solid says what to do about it, once")
{
	const Entity falls = Lay("Falls", vec3(0), Ground({1, 1}));
	Content.Add(falls, Body());
	Lay("Trigger", {200, 0, 0}, Ground({1, 1}), {.Shape = ColliderShape::Terrain, .IsTrigger = true});
	const Entity empty = Make("Empty", {400, 0, 0}, s_Land);
	Content.Add(empty, Terrain());
	const Entity lost = Make("Lost", {600, 0, 0}, s_Land);
	Content.Add(lost, Terrain{.Ground = {0x1234}});
	const Entity nothing = Lay("Nothing", {800, 0, 0}, Ground({1, 1}));
	Content.TryGet<Transform>(nothing)->Scale = {1, 0, 1};
	const Entity stretched = Content.Create("Stretched");
	Content.Add(stretched, Transform{.Position = {1000, 0, 0}, .Scale = {1, 1, 3}});
	const Entity skewed = Lay("Skewed", vec3(0), Ground({1, 1}));
	Content.SetParent(skewed, stretched);
	Content.TryGet<Transform>(skewed)->Rotation = glm::angleAxis(glm::radians(30.0f), vec3(0, 1, 0));
	const Entity wide = Lay("Wide", {0, -40, 0}, Ground({1, 1}));
	TerrainOf(wide).Spacing = 300;
	Step(60);
	CHECK_LT(At(falls).y, -4); // It is not solid, but it falls.
	for (const float x : {0.0f, 200.0f, 400.0f, 600.0f, 800.0f, 1000.0f})
	{
		CAPTURE(x);
		CHECK_FALSE(LookDown(x, 0));
	}
	CHECK_EQ(
		CountWarnings("Falls: its Collider is a Terrain, which cannot fall. Make the Body Kinematic or Static"), 1);
	CHECK_EQ(CountWarnings("Trigger: its Collider is a Terrain, which has no inside"), 1);
	CHECK_EQ(CountWarnings("Empty: its Terrain has no Ground"), 1);
	CHECK_EQ(CountWarnings("Lost: the Ground of its Terrain cannot be used: "), 1);
	CHECK_EQ(CountWarnings("Nothing: its Collider is scaled to nothing"), 1);
	CHECK_EQ(CountWarnings("Skewed: its Terrain is skewed"), 1);
	CHECK_EQ(CountWarnings("Wide: its Terrain is 38400 m wide, and it can only be solid up to 32768 m"), 1);

	BodyOf(falls).Kind = BodyKind::Kinematic; // As it was told.
	BodyOf(falls).Velocity = vec3(0);
	Content.TryGet<Transform>(falls)->Position = vec3(0);
	Step();
	CHECK(LookDown(0, 0));
	MakeFlat();
	Step();
	CHECK_FALSE(LookDown(0, 0));
	CHECK_EQ(CountWarnings("Falls: its Collider is a Terrain, which has no place in a flat scene"), 1);
}

TEST_CASE_FIXTURE(Grounded, "A large terrain has room for some other colliders in its body, and says when it is full")
{
	const Entity world = Content.Create("World");
	Content.Add(world, Transform());
	Content.Add(world, Body{.Kind = BodyKind::Static});
	const Entity land = Lay("Land", vec3(0), Ground({32, 32}));
	Content.SetParent(land, world);
	const auto add = [&](int count)
	{
		for (int i = 0; i < count; i++)
			Make("House", {i * 3, 1, 0}, s_Box, world);
	};
	add(31);
	Step();
	REQUIRE(LookDown(1, 100));
	CHECK_EQ(LookDown(1, 100)->Part, land);
	CHECK_EQ(LookDown(-2000, 2000)->Part, land);
	CHECK_EQ(LookDown(0, 0)->Position.y, doctest::Approx(1.5).epsilon(0.001));
	CHECK_EQ(Kept().CountMade(), 1);
	CHECK_EQ(CountWarnings("more pieces than one body can have"), 0);
	add(1);
	Step(2);
	CHECK_FALSE(LookDown(1, 100));
	CHECK_EQ(
		CountWarnings("World: its Terrain and the other Colliders of its Body are more pieces than one body can"), 1);
}

TEST_CASE("Terrains make the same game the same to the last bit, whether they were kept or not")
{
	const auto play = [](AssetDatabase* kept)
	{
		Grounded game;
		if (kept)
			game.Physics = std::make_unique<PhysicsWorld>(game.Content, *kept, game.Layers);
		const Entity land = game.Lay("Land", vec3(0), MakeHills({2, 2}));
		std::vector<Entity> bodies;
		for (int i = 0; i < 24; i++)
			bodies.push_back(game.MakeBody("Body", {i % 6 - 3, 2.5f + i / 6 * 1.2f, i % 5 - 2},
				i % 2 ? s_Box : Collider{.Shape = ColliderShape::Sphere, .Radius = 0.1f + 0.02f * i},
				{.Mass = 1.0f + i}));
		std::vector<float> places;
		for (int i = 0; i < 150; i++)
		{
			if (i == 60)
				game.Level(land, {-3, -3}, {1, 1}, -2);
			if (i == 100)
				game.Level(land, {-2, -4}, {4, 2}, 3);
			game.Step();
			for (const Entity body : bodies)
				places.insert(places.end(), {game.At(body).x, game.At(body).y, game.At(body).z});
		}
		return places;
	};
	AssetDatabase assets;
	const std::vector<float> first = play(nullptr);
	CHECK(first == play(nullptr));
	CHECK(first == play(&assets));
	CHECK(first == play(&assets));
}

// Measured by hand: TestStarter UnitTests --test-case="What * cost*" --no-skip
TEST_CASE("What solid terrains cost" * doctest::skip())
{
	Grounded game;
	const Entity land = game.Lay("Land", vec3(0), MakeHills({32, 32}));
	Measure("A terrain of 4096 x 4096 cells, for the first time", 1, [&] { game.Get(); });
	Measure("to begin again beside it", 20,
		[&]
		{
			game.Physics.reset();
			game.Get();
		});
	Measure("a step beside it", 100, [&] { game.Step(); });
	int dug = 0;
	Measure("a step in which somebody digs 20 x 20 cells", 100,
		[&]
		{
			game.Level(land, {10, 10}, {30, 30}, static_cast<float>(-1 - dug++ % 5));
			game.Step();
		});
	for (int i = 0; i < 1000; i++)
		game.MakeBody("Ball", {i % 40 * 3 - 60, 4, i / 40 * 3 - 40}, s_Ball);
	const Entity figure = game.MakeFigure({0, 3, 100});
	Measure("1000 balls that roll on it and a figure, a step", 240, [&] { game.Walk(figure, 3, 1); });
	Measure("a ray from above", 1000, [&] { CHECK(game.Get().CastRay({3, 50, 100}, {0, -1, 0}, 100)); });
}

TEST_SUITE_END();
