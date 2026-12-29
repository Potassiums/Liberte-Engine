#include "Engine/Assets/AssetDatabase.h"
#include "Engine/Game/EngineTypes.h"
#include "Engine/Game/Simulation.h"
#include "Engine/Render/BetweenSteps.h"
#include "Engine/Render/Cloud.h"
#include "Engine/Render/GlobalIllumination.h"
#include "Engine/Render/SceneRenderer.h"
#include "Engine/Terrain/Terrain.h"
#include "Engine/World/ComponentRegistry.h"
#include "Engine/World/Transform.h"

#include <doctest/doctest.h>

#include <limits>
#include <unordered_set>

using namespace Engine;

TEST_SUITE_BEGIN("BetweenSteps");

namespace
{

struct Stage
{
	Stage()
		: Content(Components),
		  Player(Assets)
	{
	}
	static Transform At(vec3 place, vec3 degrees = vec3(0), vec3 scale = vec3(1))
	{
		return {place, FromEulerDegrees(degrees), scale};
	}
	Entity Add(const char* name, const Transform& place)
	{
		const Entity entity = Content.Create(name);
		Content.Add<Transform>(entity, place);
		Content.Add<MeshRenderer>(entity, {AssetId{5}, {}, true});
		return entity;
	}
	void Put(Entity entity, const Transform& place) { *Content.TryGet<Transform>(entity) = place; }
	// The scene as it is seen `share` of the way from the step before to this one.
	const RenderScene& See(uint64_t step, double share, Entity eye = Entity::None)
	{
		GatherScene(Content, Player, Scene);
		View = {};
		View.Clock = static_cast<double>(step) / 60;
		if (eye != Entity::None)
			View.Eye = CameraOf(Content, eye, Player);
		Steps.Place(Scene, View, {.World = Content.Number(), .Step = step, .Share = share, .Eye = eye});
		return Scene;
	}
	mat4 PlaceOf(Entity entity) const
	{
		for (const RenderThing& thing : Scene.Things)
			if (thing.Source == entity)
				return thing.WorldFromLocal;
		FAIL("it is not in the scene");
		return {};
	}
	float X(Entity entity) const { return PlaceOf(entity)[3].x; }

	struct All : ComponentRegistry
	{
		All() { AddEngineComponents(*this); }
	} Components;
	World Content;
	AssetDatabase Assets;
	AnimationPlayer Player;
	RenderScene Scene;
	RenderView View;
	BetweenSteps Steps;
};

} // namespace

TEST_CASE("A picture shows things on their way from one step to the next")
{
	Stage stage;
	const Entity cart = stage.Add("Cart", Stage::At({0, 0, 0})), rock = stage.Add("Rock", Stage::At({7, 0, 0}));
	stage.See(1, 0.5);
	CHECK_EQ(stage.X(cart), 0); // Nothing is known of where it came from.
	stage.Put(cart, Stage::At({0.4f, 0, 0}));
	stage.See(2, 0.25);
	CHECK_EQ(stage.X(cart), doctest::Approx(0.1f));
	CHECK_EQ(stage.X(rock), 7);
	CHECK_EQ(stage.View.Clock, doctest::Approx(1.25 / 60));
	stage.See(2, 0.75); // The same step again, on a faster screen.
	CHECK_EQ(stage.X(cart), doctest::Approx(0.3f));
	stage.See(2, 1);
	CHECK_EQ(stage.X(cart), 0.4f);

	// On a slower one there are several steps between two pictures.
	stage.Put(cart, Stage::At({1.6f, 0, 0}));
	stage.See(5, 0.5); // 2.5 of the 3 steps.
	CHECK_EQ(stage.X(cart), doctest::Approx(1.4f));
	CHECK_EQ(stage.View.Clock, doctest::Approx(4.5 / 60));
}

TEST_CASE("A terrain that moves is seen on its way as well, whatever is dug in it meanwhile")
{
	Stage stage;
	const Entity island = stage.Content.Create("Island");
	stage.Content.Add<Transform>(island);
	Terrain& terrain = stage.Content.Add<Terrain>(island);
	terrain.Dug = std::make_shared<const Ground>(ivec2(1));
	stage.See(1, 0.5);
	stage.Put(island, Stage::At({0, 0.4f, 0}));
	terrain.Dug =
		std::make_shared<const Ground>(terrain.Dug->WithHeights({0, 0}, {9, 9}, [](ivec2, float) { return 3.0f; }));
	const RenderScene& scene = stage.See(2, 0.25);
	REQUIRE_EQ(scene.Terrains.size(), 1);
	CHECK_EQ(scene.Terrains[0].WorldFromLocal[3].y, doctest::Approx(0.1f));
	CHECK_EQ(scene.Terrains[0].Component->Dug, terrain.Dug);
	stage.Put(island, Stage::At({0, 90, 0})); // Put elsewhere.
	CHECK_EQ(stage.See(3, 0.25).Terrains[0].WorldFromLocal[3].y, 90);
}

TEST_CASE("A box of light goes along with the walls of the lift that it is in")
{
	Stage stage;
	const Entity lift = stage.Add("Lift", Stage::At({0, 0, 0}));
	stage.Content.Add<GlobalIllumination>(lift);
	stage.Content.Add<Volume>(lift);
	stage.See(1, 0.5);
	stage.Put(lift, Stage::At({0, 0.4f, 0}));
	const RenderScene& scene = stage.See(2, 0.25);
	REQUIRE_EQ(scene.Bounces.size(), 1);
	CHECK_EQ(scene.Bounces[0].WorldFromLocal[3].y, doctest::Approx(0.1f));
	CHECK_EQ(scene.Bounces[0].WorldFromLocal, stage.PlaceOf(lift));
	REQUIRE_EQ(scene.Volumes.size(), 1);
	CHECK_EQ(scene.Volumes[0].WorldFromLocal, stage.PlaceOf(lift));
}

TEST_CASE("The sun of a volume turns between two steps as every other light does")
{
	Stage stage;
	const Entity hall = stage.Add("Hall", Stage::At(vec3(0))), sun = stage.Content.Create("Sun", hall);
	stage.Content.Add<Volume>(hall);
	stage.Content.Add<Transform>(sun);
	stage.Content.Add<DirectionalLight>(sun);
	stage.See(1, 0.5);
	stage.Put(sun, Stage::At(vec3(0), {0, 20, 0}));
	const RenderScene& scene = stage.See(2, 0.5);
	REQUIRE_EQ(scene.Volumes.size(), 1);
	REQUIRE(scene.Volumes[0].Sun);
	CHECK_LT(glm::distance(scene.Volumes[0].Sun->Direction, FromEulerDegrees({0, 10, 0}) * vec3(0, 0, -1)), 1e-4f);
}

TEST_CASE("A decal goes along with what it is hung on, on its way too")
{
	Stage stage;
	const Entity cart = stage.Add("Cart", Stage::At({0, 0, 0}));
	stage.Content.Add<Decal>(cart, {.SortOrder = 3});
	stage.See(1, 0.5);
	stage.Put(cart, Stage::At({0.4f, 0, 0}));
	const RenderScene& scene = stage.See(2, 0.25);
	REQUIRE_EQ(scene.Decals.size(), 1);
	CHECK_EQ(scene.Decals[0].WorldFromLocal, stage.PlaceOf(cart));
	CHECK_EQ(scene.Decals[0].WorldFromLocal[3].x, doctest::Approx(0.1f));
	CHECK_EQ(scene.Decals[0].Component->SortOrder, 3);
}

TEST_CASE("A cloud is on its way between two steps as everything else is")
{
	Stage stage;
	const Entity cloud = stage.Add("Cloud", Stage::At({0, 50, 0}));
	stage.Content.Add<Cloud>(cloud, {.Seed = 3});
	stage.See(1, 0.5);
	stage.Put(cloud, Stage::At({0.4f, 50, 0}));
	const RenderScene& scene = stage.See(2, 0.25);
	REQUIRE_EQ(scene.Clouds.size(), 1);
	CHECK_EQ(scene.Clouds[0].WorldFromLocal[3].x, doctest::Approx(0.1f));
	CHECK_EQ(scene.Clouds[0].Component->Seed, 3);
}

TEST_CASE("What is turned between two steps does not get smaller, and what is made or destroyed confuses nothing")
{
	Stage stage;
	const Entity wheel = stage.Add("Wheel", Stage::At({0, 0, 0}, {0, 0, 0}, {2, 1, 1}));
	const Entity gone = stage.Add("Gone", Stage::At({1, 0, 0}));
	const Entity cart = stage.Add("Cart", Stage::At({0, 0, 0}));
	stage.See(1, 0);
	stage.Put(wheel, Stage::At({0, 0, 0}, {0, 80, 0}, {2, 1, 1}));
	stage.Put(cart, Stage::At({0.5f, 0, 0}));
	stage.Content.Destroy(gone);
	const Entity late = stage.Add("Late", Stage::At({9, 0, 0})); // Has the place of the other now.
	stage.See(2, 0.5);
	const mat4 half = ToMatrix({.Rotation = FromEulerDegrees({0, 40, 0}), .Scale = {2, 1, 1}});
	const mat4 seen = stage.PlaceOf(wheel);
	for (int column = 0; column < 4; column++)
		CHECK_LT(glm::distance(seen[column], half[column]), 1e-5f);
	CHECK_EQ(stage.X(cart), doctest::Approx(0.25f));
	CHECK_EQ(stage.X(late), 9);

	stage.Put(wheel, Stage::At({0, 0, 0}, {0, 80, 0}, {-2, 1, 1})); // Mirrored: there is no way to that.
	stage.See(3, 0.5);
	CHECK_EQ(stage.PlaceOf(wheel), ToMatrix({.Rotation = FromEulerDegrees({0, 80, 0}), .Scale = {-2, 1, 1}}));
}

TEST_CASE("What is put elsewhere is not seen on the way, and what gets faster is")
{
	Stage stage;
	const Entity figure = stage.Add("Figure", Stage::At({0, 0, 0})), stone = stage.Add("Stone", Stage::At({0, 0, 0}));
	float at = 0, speed = 0.3f;
	stage.See(1, 0);
	for (uint64_t step = 2; step < 9; step++, speed *= 2) // Up to 19 m in a step.
	{
		stage.Put(stone, Stage::At({at += speed, 0, 0}));
		stage.Put(figure, Stage::At({0.1f * static_cast<float>(step), 0, 0}));
		stage.See(step, 0.5);
		CHECK_EQ(stage.X(stone), doctest::Approx(at - speed / 2));
		CHECK_EQ(stage.X(figure), doctest::Approx(0.1f * static_cast<float>(step) - (step == 2 ? 0.1f : 0.05f)));
	}
	stage.Put(figure, Stage::At({-30, 0, 0}));
	stage.See(9, 0.5);
	CHECK_EQ(stage.X(figure), -30);
}

TEST_CASE("Ground that begins anew is not seen on its way back, but a ball that bounces is")
{
	Stage stage;
	const Entity slow = stage.Add("Slow", Stage::At({0, 0, 0})), fast = stage.Add("Fast", Stage::At({0, 0, 0}));
	const Entity ball = stage.Add("Ball", Stage::At({0, 2, 0}));
	struct Ground
	{
		Entity Of;
		float Speed;
		float At = 0;
		int Times = 0;
	};
	std::vector<Ground> grounds{{slow, 0.08f}, {fast, 0.3f}};
	float height = 2, speed = -0.3f;
	stage.See(1, 0);
	for (uint64_t step = 2; step < 40; step++)
	{
		std::vector<float> expected;
		for (Ground& ground : grounds)
		{
			const float before = ground.At;
			ground.At -= ground.Speed;
			const bool isAnew = ground.At <= -1;
			ground.At += isAnew ? 1.0f : 0.0f;
			ground.Times += isAnew;
			expected.push_back(isAnew ? ground.At : (before + ground.At) / 2);
			stage.Put(ground.Of, Stage::At({ground.At, 0, 0}));
		}
		const float before = height;
		if (height + speed < 0)
			speed = 0.25f;
		height += speed;
		stage.Put(ball, Stage::At({0, height, 0}));
		stage.See(step, 0.5);
		for (size_t i = 0; i < grounds.size(); i++)
			CHECK_EQ(stage.X(grounds[i].Of), doctest::Approx(expected[i]));
		CHECK_EQ(stage.PlaceOf(ball)[3].y, doctest::Approx((before + height) / 2));
	}
	CHECK_EQ(grounds[0].Times, 3);
	CHECK_EQ(grounds[1].Times, 11);
}

TEST_CASE("What is shot is on its way from its first step on")
{
	Stage stage;
	stage.See(1, 0.5);
	const Entity shot = stage.Add("Shot", Stage::At({0, 0, 0}));
	stage.See(2, 0.5);
	CHECK_EQ(stage.X(shot), 0);
	for (uint64_t step = 3; step < 6; step++)
	{
		const float at = 1.6f * static_cast<float>(step - 2);
		stage.Put(shot, Stage::At({at, 0, 0}));
		stage.See(step, 0.5);
		CHECK_EQ(stage.X(shot), doctest::Approx(at - 0.8f));
	}
}

TEST_CASE("A camera that is turned round at once does not look to the side on the way")
{
	Stage stage;
	const Entity eye = stage.Content.Create("Eye");
	stage.Content.Add<Transform>(eye, Stage::At({0, 1, 0}));
	stage.Content.Add<Camera>(eye);
	stage.See(1, 0.5, eye);
	stage.Put(eye, Stage::At({0, 1, 0}, {0, 180, 0}));
	stage.See(2, 0.5, eye);
	CHECK_LT(glm::distance(stage.View.Eye.Rotation * vec3(0, 0, -1), vec3(0, 0, 1)), 1e-5f);
}

TEST_CASE("Two lights of one entity do not disturb each other")
{
	Stage stage;
	const Entity both = stage.Content.Create("Both");
	stage.Content.Add<Transform>(both, Stage::At({0, 0.5f, 0}, {-50, 30, 0}));
	stage.Content.Add<DirectionalLight>(both);
	stage.Content.Add<PointLight>(both);
	std::vector<vec3> directions;
	for (uint64_t step = 1; step < 4; step++)
	{
		const RenderScene& scene = stage.See(step, 0.5);
		REQUIRE_EQ(scene.Lights.size(), 2);
		CHECK_EQ(scene.Lights[1].Position, vec3(0, 0.5f, 0));
		directions.push_back(scene.Lights[0].Direction);
	}
	CHECK_LT(glm::distance(directions[0], FromEulerDegrees({-50, 30, 0}) * vec3(0, 0, -1)), 1e-5f);
	CHECK_EQ(directions[1], directions[0]);
	CHECK_EQ(directions[2], directions[0]);
}

TEST_CASE("What a game keeps on the pixels of its pictures stays on them between two steps")
{
	Stage stage;
	const Entity eye = stage.Content.Create("Eye"), figure = stage.Content.Create("Figure");
	const Entity cloud = stage.Content.Create("Cloud");
	const float pixel = 1.0f / 16;
	stage.Content.Add<Camera>(eye, {.Kind = Projection::Orthographic, .Height = 9, .PixelsPerMeter = 16});
	stage.Content.Add<SpriteRenderer>(figure);
	stage.Content.Add<SpriteRenderer>(cloud);
	for (const Entity entity : {eye, figure, cloud})
		stage.Content.Add<Transform>(entity);
	for (int step = 1; step < 12; step++)
	{
		// Three and a half steps to the left of the middle, so that some of it is below 0.
		const float x = static_cast<float>(step * 3 - 14) * pixel;
		stage.Put(eye, Stage::At({x + 7 * pixel, -2 * pixel, 5}));
		stage.Put(figure, Stage::At({x, -2 * pixel, 0}));
		stage.Put(cloud, Stage::At({0.01f * static_cast<float>(step), 0, 0}));
		for (const double share : {0.0, 0.2, 0.5, 0.8})
		{
			const RenderScene& scene = stage.See(static_cast<uint64_t>(step), share, eye);
			REQUIRE_EQ(scene.Flats.size(), 2);
			const float at = scene.Flats[0].WorldFromLocal[3].x / pixel;
			CHECK_EQ(at, std::round(at));
			CHECK_EQ(stage.View.Eye.Position.x / pixel, at + 7);
			if (step > 1)
				CHECK_EQ(scene.Flats[1].WorldFromLocal[3].x, doctest::Approx(0.01 * (step - 1 + share)).epsilon(1e-4));
		}
	}
}

TEST_CASE("Clouds are carried by the wind between two steps as well")
{
	Stage stage;
	const auto see = [&](uint64_t step, std::optional<double> way, double share)
	{
		GatherScene(stage.Content, stage.Player, stage.Scene);
		stage.View = {.WindWay = way};
		stage.Steps.Place(stage.Scene, stage.View, {.World = stage.Content.Number(), .Step = step, .Share = share});
		return stage.View.WindWay;
	};
	see(1, 10, 0.5);
	CHECK_EQ(*see(2, 14, 0.25), doctest::Approx(11));
	CHECK_EQ(*see(2, 14, 1), 14);
	CHECK_FALSE(see(3, {}, 0.5)); // As the clock says.
}

TEST_CASE("Particles are moved between two steps as their source is, but not back to the time before it began anew")
{
	Stage stage;
	const Entity source = stage.Content.Create("Sparks");
	stage.Content.Add<Transform>(source);
	stage.Content.Add<ParticleSource>(source, {.Effect = AssetId{6}, .Seconds = -1});
	const auto seconds = [&](uint64_t step, double at, uint32_t round)
	{
		ParticleSource& component = *stage.Content.TryGet<ParticleSource>(source);
		component.Seconds = at;
		component.Round = round;
		const RenderScene& scene = stage.See(step, 0.25);
		REQUIRE_EQ(scene.Particles.size(), 1);
		return scene.Particles[0].Seconds;
	};
	CHECK_EQ(seconds(1, -1, 0), -1);
	CHECK_EQ(seconds(2, 2, 0), 2); // It has just begun, and is over there already.
	CHECK_EQ(seconds(3, 2.4, 0), doctest::Approx(2.1));
	CHECK_EQ(seconds(4, 0.4, 1), 0.4);
	CHECK_EQ(seconds(5, 0.8, 1), doctest::Approx(0.5));
}

TEST_CASE("Cameras, lights and sprites are on their way too, but not from one camera to another")
{
	Stage stage;
	const Entity eye = stage.Content.Create("Eye"), other = stage.Content.Create("Other");
	stage.Content.Add<Transform>(eye, Stage::At({0, 0, 5}));
	stage.Content.Add<Camera>(eye, {.FieldOfView = 60});
	stage.Content.Add<Transform>(other, Stage::At({0, 9, 5}));
	stage.Content.Add<Camera>(other);
	stage.Content.Add<SpotLight>(eye);
	stage.Content.Add<SpriteRenderer>(eye);
	stage.See(1, 0, eye);
	stage.Put(eye, Stage::At({0, 1, 5}, {0, 60, 0}));
	stage.Content.TryGet<Camera>(eye)->FieldOfView = 40;
	stage.Content.TryGet<Camera>(eye)->FocusDistance = 9;
	stage.Content.TryGet<Camera>(eye)->FocusRange = 2;
	const RenderScene& scene = stage.See(2, 0.5, eye);
	CHECK_LT(glm::distance(stage.View.Eye.Position, vec3(0, 0.5f, 5)), 1e-6f);
	CHECK_LT(glm::distance(stage.View.Eye.Rotation * vec3(0, 0, -1), vec3(-0.5f, 0, -0.8660254f)), 1e-6f);
	CHECK_EQ(stage.View.Eye.Lens.FieldOfView, doctest::Approx(50));
	CHECK_EQ(stage.View.Eye.Lens.FocusDistance, doctest::Approx(7));
	CHECK_EQ(stage.View.Eye.Lens.FocusRange, doctest::Approx(1));
	REQUIRE_EQ(scene.Lights.size(), 1);
	CHECK_LT(glm::distance(scene.Lights[0].Position, vec3(0, 0.5f, 5)), 1e-6f);
	CHECK_LT(glm::distance(scene.Lights[0].Direction, vec3(-0.5f, 0, -0.8660254f)), 1e-5f);
	REQUIRE_EQ(scene.Flats.size(), 1);
	CHECK_EQ(scene.Flats[0].WorldFromLocal[3].y, doctest::Approx(0.5f));
	stage.See(3, 0.5, other);
	CHECK_EQ(stage.View.Eye.Position, vec3(0, 9, 5));
}

TEST_CASE("A camera that blurs what moves is told where everything was a step before the picture")
{
	Stage stage;
	const Entity eye = stage.Content.Create("Eye");
	stage.Content.Add<Transform>(eye, Stage::At({0, 1, 0}));
	stage.Content.Add<Camera>(eye, {.FieldOfView = 60, .MotionBlur = 0.5f});
	const Entity cart = stage.Add("Cart", Stage::At({0, 0, 0})), rock = stage.Add("Rock", Stage::At({7, 0, 0}));
	const Entity wheel = stage.Add("Wheel", Stage::At({0, 0, 0})), wizard = stage.Add("Wizard", Stage::At({0, 0, 0}));
	const Entity flipped = stage.Add("Flipped", Stage::At({0, 0, 0}));
	const Entity island = stage.Content.Create("Island");
	stage.Content.Add<Transform>(island);
	stage.Content.Add<Terrain>(island).Dug = std::make_shared<const Ground>(ivec2(1));
	CHECK_FALSE(stage.See(1, 0.5, eye).Motion); // Nothing is known of what was.

	stage.Put(cart, Stage::At({0.2f, 0, 0}));
	CHECK(stage.See(2, 0.5, eye).Motion);
	stage.Put(cart, Stage::At({0.6f, 0, 0}));
	stage.Put(wheel, Stage::At({0, 0, 0}, {0, 50, 0})); // As that of a car does.
	stage.Put(wizard, Stage::At({-30, 0, 0}));
	stage.Put(flipped, Stage::At({0, 0.2f, 0}, {0, 170, 0}));
	stage.Put(island, Stage::At({0, 0.2f, 0}));
	stage.Put(eye, Stage::At({0, 1.2f, 0}, {0, 10, 0}));
	stage.Content.TryGet<Camera>(eye)->FieldOfView = 50;
	const Entity late = stage.Add("Late", Stage::At({9, 0, 0}));
	const RenderScene& scene = stage.See(3, 0.25, eye);
	REQUIRE(scene.Motion);
	const RenderMotion& motion = *scene.Motion;
	CHECK_EQ(motion.Seconds, doctest::Approx(1.0 / 60));
	REQUIRE_EQ(motion.Things.size(), scene.Things.size());
	const auto before = [&](Entity entity)
	{
		for (size_t i = 0; i < scene.Things.size(); i++)
			if (scene.Things[i].Source == entity)
				return motion.Things[i];
		FAIL("it is not in the scene");
		return mat4(1);
	};
	CHECK_EQ(stage.X(cart), doctest::Approx(0.3f));
	CHECK_EQ(before(cart)[3].x, doctest::Approx(-0.1f)); // It goes on as it went.
	for (const Entity entity : {rock, wizard, late})     // Still, put elsewhere, and new.
		CHECK_EQ(before(entity), stage.PlaceOf(entity));
	// Round the circle, and as large as it is.
	for (int axis = 0; axis < 3; axis++)
		CHECK_LT(
			glm::distance(vec3(before(wheel)[axis]), FromEulerDegrees({0, -50, 0}) * vec3(stage.PlaceOf(wheel)[axis])),
			1e-5f);
	// Turned round at once: it has moved, and not turned.
	CHECK_EQ(before(flipped)[3].y, doctest::Approx(stage.PlaceOf(flipped)[3].y - 0.2f));
	CHECK_EQ(mat3(before(flipped)), mat3(stage.PlaceOf(flipped)));
	REQUIRE_EQ(motion.Terrains.size(), 1);
	CHECK_EQ(motion.Terrains[0][3].y, doctest::Approx(0.05f - 0.2f));
	CHECK_EQ(motion.Eye.Position.y, doctest::Approx(1.05f - 0.2f));
	CHECK_LT(
		glm::distance(motion.Eye.Rotation * vec3(0, 0, -1), FromEulerDegrees({0, -7.5f, 0}) * vec3(0, 0, -1)), 1e-5f);
	CHECK_EQ(motion.Eye.Lens.FieldOfView, doctest::Approx(57.5f + 10));

	// Several steps between two pictures: the time is that of all of them.
	const RenderScene& later = stage.See(6, 0.5, eye);
	REQUIRE(later.Motion);
	CHECK_EQ(later.Motion->Seconds, doctest::Approx(3.0 / 60));
	CHECK_FALSE(stage.See(6, 1, eye).Motion); // A step itself is a picture of its own.
	stage.Content.TryGet<Camera>(eye)->MotionBlur = 0;
	CHECK_FALSE(stage.See(6, 0.5, eye).Motion);
	stage.Content.TryGet<Camera>(eye)->MotionBlur = 0.5f;
	stage.Put(eye, Stage::At({0, 1.2f, 0}, {0, 150, 0}));
	CHECK_FALSE(stage.See(7, 0.5, eye).Motion); // Another view at once.
}

TEST_CASE("Vertices that somebody sets in every step are on their way from one to the next")
{
	Stage stage;
	const Entity flag = stage.Add("Flag", Stage::At({0, 0, 0})), rock = stage.Add("Rock", Stage::At({7, 0, 0}));
	MeshShape& shape = stage.Content.TryGet<MeshRenderer>(flag)->Shape;
	const auto see = [&](uint64_t step, double share) -> const RenderThing&
	{
		const RenderScene& scene = stage.See(step, share);
		REQUIRE_EQ(scene.Things.size(), 2);
		CHECK_EQ(scene.Things[1].Source, rock);
		CHECK_EQ(scene.Things[1].Shape, nullptr);
		return scene.Things[0];
	};
	CHECK_EQ(see(1, 0.5).Shape, nullptr);
	shape = {.Positions = {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}},
		.Normals = std::vector(3, vec3(0, 0, 1)),
		.Tangents = std::vector(3, vec4(1, 0, 0, 1))};
	CHECK_EQ(see(2, 0.25).Shape, &shape); // It had none before.
	shape.Positions[2] = {0, 1, 0.4f};
	shape.Normals[2] = {0, 1, 0};
	shape.Tangents[2] = {0, 1, 0, -1};
	stage.Put(flag, Stage::At({0.2f, 0, 0})); // From rest: farther at once would be a jump.
	{
		const RenderThing& seen = see(3, 0.25);
		REQUIRE(HasShape(seen, 3));
		CHECK_EQ(seen.Shape->Positions[1], vec3(1, 0, 0));
		CHECK_LT(glm::distance(seen.Shape->Positions[2], vec3(0, 1, 0.1f)), 1e-6f);
		CHECK_LT(glm::distance(seen.Shape->Normals[2], vec3(0, 0.25f, 0.75f)), 1e-6f);
		CHECK_LT(glm::distance(seen.Shape->Tangents[2], vec4(0.75f, 0.25f, 0, -1)), 1e-6f);
		CHECK_EQ(seen.WorldFromLocal[3].x, doctest::Approx(0.05f));
		CHECK_EQ(seen.ShapeBox.Min, vec3(0)); // Around both, so also around whatever lies between them.
		CHECK_EQ(seen.ShapeBox.Max, vec3(1, 1, 0.4f));
	}
	CHECK_LT(glm::distance(see(3, 0.75).Shape->Positions[2], vec3(0, 1, 0.3f)), 1e-6f); // On a faster screen.
	CHECK_EQ(see(3, 1).Shape, &shape);
	CHECK_EQ(see(4, 0.5).Shape, &shape); // At rest it is exactly what was set.

	// Nobody knows which vertex belongs to which of another mesh, or where there are more of them.
	shape.Positions[0].x = 0.1f;
	stage.Content.TryGet<MeshRenderer>(flag)->Mesh = AssetId{6};
	CHECK_EQ(see(5, 0.5).Shape, &shape);
	shape = {.Positions = std::vector(4, vec3(0.1f, 0, 0))};
	CHECK_EQ(see(6, 0.5).Shape, &shape);
	// Without normals before there is no way to those of now.
	shape.Positions[3].x = 0.3f;
	shape.Normals = std::vector(4, vec3(0, 1, 0));
	{
		const RenderThing& seen = see(7, 0.5);
		CHECK_EQ(seen.Shape->Positions[3].x, doctest::Approx(0.2f));
		CHECK_EQ(seen.Shape->Normals, shape.Normals);
	}
	shape = {};
	CHECK_EQ(see(8, 0.5).Shape, nullptr);
}

TEST_CASE("A camera that blurs what moves is told where vertices that somebody sets were a step before the picture")
{
	Stage stage;
	const Entity eye = stage.Content.Create("Eye");
	stage.Content.Add<Transform>(eye);
	stage.Content.Add<Camera>(eye, {.MotionBlur = 0.5f});
	stage.Add("Rock", Stage::At({7, 0, 0}));
	const Entity flag = stage.Add("Flag", Stage::At({0, 0, 0}));
	MeshShape& shape = stage.Content.TryGet<MeshRenderer>(flag)->Shape;
	shape.Positions = {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}};
	const auto see = [&](uint64_t step) -> const RenderMotion&
	{
		const RenderScene& scene = stage.See(step, 0.25, eye);
		REQUIRE(scene.Motion);
		return *scene.Motion;
	};
	stage.See(1, 0.5, eye);
	CHECK(see(2).Shapes.empty()); // It is at rest.
	shape.Positions[2].z = 0.1f;
	{
		const RenderMotion& motion = see(3);
		REQUIRE_EQ(motion.Shapes.size(), 1);
		const size_t number = motion.Shapes.begin()->first;
		CHECK_EQ(stage.Scene.Things[number].Source, flag);
		CHECK_EQ(stage.Scene.Things[number].Shape->Positions[2].z, doctest::Approx(0.025f));
		const std::vector<vec3>& before = motion.Shapes.at(number);
		REQUIRE_EQ(before.size(), 3);
		CHECK_EQ(before[1], vec3(1, 0, 0));
		CHECK_LT(glm::distance(before[2], vec3(0, 1, 0.025f - 0.1f)), 1e-6f); // It goes on as it went.
	}
	for (vec3& position : shape.Positions)
		position.x += 40;
	CHECK(see(4).Shapes.empty()); // Put elsewhere.
	shape.Positions.push_back({40, 0, 1});
	CHECK(see(5).Shapes.empty()); // Others than before.
}

TEST_CASE("Vertices that are put elsewhere are not seen on the way, whether with their entity or without it")
{
	Stage stage;
	const Entity flag = stage.Add("Flag", Stage::At({0, 0, 0}));
	MeshShape& shape = stage.Content.TryGet<MeshRenderer>(flag)->Shape;
	const auto put = [&](uint64_t step, float entity, float vertices)
	{
		stage.Put(flag, Stage::At({entity, 0, 0}));
		shape.Positions = {{vertices, 0, 0}, {vertices + 1, 0, 0}, {vertices, 1, 0}};
		return stage.See(step, 0.5).Things[0].Shape->Positions[0].x;
	};
	put(1, 0, 0);
	CHECK_EQ(put(2, 0, 0.1f), doctest::Approx(0.05f));
	CHECK_EQ(put(3, 0.1f, 0.2f), doctest::Approx(0.15f));
	CHECK_EQ(put(4, 0.2f, 30), 30);
	CHECK_EQ(put(5, 0.3f, 30.1f), doctest::Approx(30.05f));
	// Somebody holds the vertices where they are in the world, while the entity is put elsewhere.
	CHECK_EQ(put(6, 60, -29.5f), -29.5f);
	CHECK_EQ(put(7, 60, -29.4f), doctest::Approx(-29.45f));
}

TEST_CASE("Vertices that are nowhere are not drawn, and there is no way from them")
{
	Stage stage;
	const Entity flag = stage.Add("Flag", Stage::At({0, 0, 0}));
	MeshShape& shape = stage.Content.TryGet<MeshRenderer>(flag)->Shape;
	const std::vector<vec3> good{{0, 0, 0}, {1, 0, 0}, {0, 1, 0}};
	shape.Positions = good;
	uint64_t step = 1;
	CHECK(HasShape(stage.See(step++, 0.5).Things[0], 3));
	CHECK_FALSE(HasShape(stage.Scene.Things[0], 4));
	for (const float bad : {std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(),
			 -std::numeric_limits<float>::infinity(), 1e30f})
	{
		CAPTURE(bad);
		shape.Positions[1].y = bad;
		CHECK_FALSE(HasShape(stage.See(step++, 0.5).Things[0], 3));
		shape.Positions = good;
		const RenderThing& seen = stage.See(step++, 0.5).Things[0];
		CHECK(HasShape(seen, 3));
		CHECK_EQ(seen.Shape->Positions, good);
	}
	shape.Normals = {{0, 0, 1}};
	CHECK_FALSE(HasShape(stage.See(step++, 0.5).Things[0], 3));
	shape.Normals = {};
	shape.Tangents.resize(4);
	CHECK_FALSE(HasShape(stage.See(step++, 0.5).Things[0], 3));
}

TEST_CASE("Of thousands of sprites each is on its own way, also when others come and go")
{
	Stage stage;
	std::vector<Entity> leaves;
	const auto add = [&]
	{
		leaves.push_back(stage.Content.Create("Leaf"));
		stage.Content.Add<Transform>(leaves.back(), Stage::At({0, 0, 0}));
		stage.Content.Add<SpriteRenderer>(leaves.back());
	};
	const auto speedOf = [](Entity entity) { return static_cast<float>(static_cast<uint32_t>(entity) % 200) / 1000; };
	std::unordered_set<Entity> isNew;
	for (int i = 0; i < 20'000; i++)
		add();
	for (uint64_t step = 1; step < 5; step++)
	{
		for (const Entity leaf : leaves)
			stage.Content.TryGet<Transform>(leaf)->Position.x += speedOf(leaf);
		const RenderScene& scene = stage.See(step, 0.25);
		REQUIRE_EQ(scene.Flats.size(), leaves.size());
		int wrong = 0;
		for (size_t i = 0; i < scene.Flats.size(); i++)
		{
			const RenderFlat& flat = scene.Flats[i];
			const float now = stage.Content.TryGet<Transform>(flat.Source)->Position.x;
			const bool hasBefore = step > 1 && !isNew.contains(flat.Source);
			const float should = hasBefore ? now - 0.75f * speedOf(flat.Source) : now;
			wrong += flat.Source != leaves[i] || std::abs(flat.WorldFromLocal[3].x - should) > 1e-5f;
		}
		CAPTURE(step);
		CHECK_EQ(wrong, 0);
		// Their slots are given to others.
		for (size_t i = 0; i < leaves.size(); i += 7)
			stage.Content.Destroy(leaves[i]);
		std::erase_if(leaves, [&](Entity leaf) { return !stage.Content.IsAlive(leaf); });
		isNew.clear();
		const size_t before = leaves.size();
		for (int i = 0; i < 3000; i++)
			add();
		isNew.insert(leaves.begin() + static_cast<ptrdiff_t>(before), leaves.end());
	}
}

TEST_CASE("Another world has nothing to do with the one before, and neither has a game that begins again")
{
	Stage stage, next;
	const Entity cart = stage.Add("Cart", Stage::At({0, 0, 0})), same = next.Add("Cart", Stage::At({0.5f, 0, 0}));
	stage.See(1, 0);
	std::swap(stage.Steps, next.Steps);
	next.See(2, 0.5);
	CHECK_EQ(next.X(same), 0.5f);
	std::swap(stage.Steps, next.Steps);
	stage.See(5, 0.5);
	stage.Put(cart, Stage::At({0.5f, 0, 0}));
	stage.See(3, 0.5);
	CHECK_EQ(stage.X(cart), 0.5f);
}

TEST_SUITE_END();
