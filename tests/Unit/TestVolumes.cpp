#include "Engine/Assets/AssetDatabase.h"
#include "Engine/Game/EngineTypes.h"
#include "Engine/Render/RenderScene.h"
#include "Engine/World/ComponentRegistry.h"
#include "Engine/World/Transform.h"

#include <doctest/doctest.h>

#include <limits>

using namespace Engine;

TEST_SUITE_BEGIN("Volumes");

namespace
{

struct Stage
{
	Stage()
		: Content(Components),
		  Player(Assets)
	{
	}
	Entity Add(const char* name, vec3 place, vec3 degrees = vec3(0), Entity parent = Entity::None)
	{
		const Entity entity = Content.Create(name, parent);
		Content.Add<Transform>(entity, {place, FromEulerDegrees(degrees), vec3(1)});
		return entity;
	}
	RenderLook From(std::optional<vec3> eye)
	{
		GatherScene(Content, Player, Scene);
		return LookFrom(Scene, eye);
	}

	struct All : ComponentRegistry
	{
		All() { AddEngineComponents(*this); }
	} Components;
	World Content;
	AssetDatabase Assets;
	AnimationPlayer Player;
	RenderScene Scene;
};

} // namespace

TEST_CASE("A volume is complete in its box and ends at its blend distance")
{
	const Volume volume{.Size = {2, 4, 6}, .BlendDistance = 2};
	const mat4 here(1);
	CHECK(ShareAt(volume, here, vec3(0)) == 1);
	CHECK(ShareAt(volume, here, vec3(1, 2, 3)) == 1);
	CHECK(ShareAt(volume, here, vec3(2, 0, 0)) == doctest::Approx(0.5));
	CHECK(ShareAt(volume, here, vec3(0, -3.5f, 0)) == doctest::Approx(0.25));
	CHECK(ShareAt(volume, here, vec3(0, 0, 5)) == 0);
	CHECK(ShareAt(volume, here, vec3(1 + 0.6f, 2 + 0.8f, 0)) == doctest::Approx(0.5)); // As far from its edge.
	CHECK(ShareAt({.Size = {2, 2, 2}, .BlendDistance = 0}, here, vec3(1.01f, 0, 0)) == 0);
	CHECK(ShareAt({.Size = {2, 2, 2}, .BlendDistance = 0}, here, vec3(1, 0, 0)) == 1);

	// Moved, turned and scaled as its entity is. The distance is one of the world.
	const mat4 there =
		ToMatrix({.Position = {10, 0, 0}, .Rotation = FromEulerDegrees({0, 90, 0}), .Scale = {1, 1, -2}});
	CHECK(ShareAt(volume, there, vec3(16, 0, 0)) == doctest::Approx(1));
	CHECK(ShareAt(volume, there, vec3(17, 0, 0)) == doctest::Approx(0.5));
	CHECK(ShareAt(volume, there, vec3(10, 0, 1.9f)) == doctest::Approx(0.55));
	const float none = std::numeric_limits<float>::quiet_NaN();
	CHECK(ShareAt(volume, ToMatrix({.Position = vec3(none)}), vec3(0)) == 0);
}

TEST_CASE("What is on a volume or below it counts only there")
{
	Stage stage;
	stage.Content.Add<Fog>(stage.Add("Fog", vec3(0)), {.Density = 1});
	stage.Content.Add<DirectionalLight>(stage.Add("Sun", vec3(0)), {.Intensity = 2});
	stage.Content.Add<PostProcessing>(stage.Add("Effects", vec3(0)), {.Exposure = 1});
	const Entity first = stage.Add("First", vec3(100, 0, 0));
	stage.Content.Add<Volume>(first, {.Size = vec3(10), .BlendDistance = 0});
	stage.Content.Add<Fog>(stage.Add("Its fog", vec3(0), vec3(0), first), {.Density = 3});
	const Entity group = stage.Add("Group", vec3(0), vec3(0), first);
	stage.Content.Add<DirectionalLight>(stage.Add("Its sun", vec3(0), {-90, 0, 0}, group), {.Intensity = 5});
	const Entity second = stage.Add("Second", vec3(200, 0, 0));
	stage.Content.Add<Volume>(second, {.Size = vec3(10), .BlendDistance = 0});
	stage.Content.Add<PostProcessing>(second, {.Exposure = 4});

	for (const std::optional<vec3> eye :
		{std::optional<vec3>(), std::optional(vec3(0)), std::optional(vec3(150, 0, 0))})
	{
		const RenderLook look = stage.From(eye);
		CHECK(look.Mist->Density == 1);
		CHECK(look.Effects.Exposure == 1);
		REQUIRE(look.Suns.size() == 1);
		CHECK(look.Suns[0].Color == vec3(2));
	}
	RenderLook look = stage.From(vec3(100, 0, 0));
	CHECK(look.Mist->Density == 3);
	CHECK(look.Effects.Exposure == 1);
	REQUIRE(look.Suns.size() == 1);
	CHECK(look.Suns[0].Color == vec3(5));
	CHECK(look.Suns[0].Direction.y == doctest::Approx(-1));
	look = stage.From(vec3(200, 0, 0));
	CHECK(look.Mist->Density == 1);
	CHECK(look.Effects.Exposure == 4);

	// A volume in another one has its own.
	const Entity inner = stage.Add("Inner", vec3(0), vec3(0), first);
	stage.Content.Add<Volume>(inner, {.Size = vec3(2), .BlendDistance = 0, .Priority = 1});
	stage.Content.Add<Fog>(inner, {.Density = 7});
	CHECK(stage.From(vec3(100, 0, 0)).Mist->Density == 7);
	CHECK(stage.From(vec3(104, 0, 0)).Mist->Density == 3);
}

TEST_CASE("A volume that is everywhere counts wherever the camera is, and also where there is none")
{
	Stage stage;
	stage.Content.Add<PostProcessing>(stage.Add("Effects", vec3(0)), {.Exposure = 1});
	const Entity all = stage.Add("All", vec3(1000, 0, 0));
	stage.Content.Add<Volume>(all, {.IsEverywhere = true, .Size = vec3(0), .BlendDistance = 0});
	stage.Content.Add<PostProcessing>(all, {.Exposure = 2, .Saturation = 0});
	for (const std::optional<vec3> eye : {std::optional<vec3>(), std::optional(vec3(0)), std::optional(vec3(-5000))})
	{
		CHECK(stage.From(eye).Effects.Exposure == 2);
		CHECK(stage.From(eye).Effects.Saturation == 0);
	}
	// One of a higher priority still comes over it.
	const Entity room = stage.Add("Room", vec3(0));
	stage.Content.Add<Volume>(room, {.Size = vec3(2), .BlendDistance = 2, .Priority = 1});
	stage.Content.Add<PostProcessing>(
		room, {.Exposure = 4, .Contrast = 2, .Shadows = 1, .Highlights = -1, .Saturation = 1});
	CHECK(stage.From(vec3(0)).Effects.Exposure == 4);
	const PostProcessing between = stage.From(vec3(2, 0, 0)).Effects;
	CHECK(between.Exposure == 3);
	CHECK(between.Contrast == 1.5f);
	CHECK(between.Shadows == 0.5f);
	CHECK(between.Highlights == -0.5f);
	CHECK(between.Saturation == 0.5f);
}

TEST_CASE("Volumes blend into what is around them and into each other by their priority")
{
	Stage stage;
	const Entity box = stage.Add("Volume", vec3(0));
	stage.Content.Add<Volume>(box, {.Size = vec3(2), .BlendDistance = 2, .Priority = 1});
	stage.Content.Add<Fog>(box, {.Color = {1, 0, 0}, .Intensity = 2, .Density = 4});
	stage.Content.Add<DirectionalLight>(box, {.Color = {0, 1, 0}, .Intensity = 2, .LightShafts = 3});
	// Without any around it, it gets thinner and darker, and keeps its color.
	RenderLook look = stage.From(vec3(2, 0, 0));
	CHECK(look.Mist->Density == 2);
	CHECK(look.Mist->Color * look.Mist->Intensity == vec3(2, 0, 0));
	REQUIRE(look.Suns.size() == 1);
	CHECK(look.Suns[0].Color == vec3(0, 1, 0));
	look = stage.From(vec3(3, 0, 0));
	CHECK_FALSE(look.Mist);
	CHECK(look.Suns.empty());

	stage.Content.Add<Fog>(stage.Add("Fog", vec3(0)), {.Color = {0, 0, 1}, .Density = 0, .StartDistance = 8});
	look = stage.From(vec3(2, 0, 0));
	CHECK(look.Mist->Density == 2);
	CHECK(look.Mist->StartDistance == 4);
	CHECK(look.Mist->Color * look.Mist->Intensity == vec3(1, 0, 0.5f));

	// One sun turns into the other: there are never two with shadows.
	stage.Content.Add<DirectionalLight>(stage.Add("Sun", vec3(0), {0, 90, 0}), {.Intensity = 4});
	look = stage.From(vec3(2, 0, 0));
	REQUIRE(look.Suns.size() == 1);
	CHECK(look.Suns[0].Direction.x == doctest::Approx(look.Suns[0].Direction.z));
	CHECK(look.Suns[0].Color == vec3(2, 3, 2));
	CHECK(look.Suns[0].Shafts == 1.5f);

	// The first in the outliner has the higher priority here.
	const Entity other = stage.Add("Other", vec3(1, 0, 0));
	stage.Content.Add<Volume>(other, {.Size = vec3(2), .BlendDistance = 0});
	stage.Content.Add<Fog>(other, {.Density = 100});
	CHECK(stage.From(vec3(0.5f, 0, 0)).Mist->Density == 4);
	CHECK(stage.From(vec3(2, 0, 0)).Mist->Density == 52); // Half of each.
	stage.Content.TryGet<Volume>(other)->Priority = 2;
	CHECK(stage.From(vec3(0.5f, 0, 0)).Mist->Density == 100);
}

TEST_SUITE_END();
