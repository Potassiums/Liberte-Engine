#include "Engine/Render/ViewRays.h"

#include <doctest/doctest.h>

#include <cmath>
#include <memory>

using namespace Engine;

TEST_SUITE_BEGIN("ViewRays");

namespace
{

RenderLight Lamp(vec3 position, float range, bool castsShadows = true)
{
	return {.Kind = RenderLight::LightKind::Point, .Position = position, .Range = range, .CastsShadows = castsShadows};
}

} // namespace

TEST_CASE("Lamps that shine on the same places get different numbers, and others may share one")
{
	const std::vector<RenderLight> lamps{
		Lamp({0, 0, 0}, 2), Lamp({3, 0, 0}, 2), Lamp({6, 0, 0}, 2), Lamp({100, 0, 0}, 5), Lamp({1, 0, 0}, 5, false)};
	CHECK(ShareRayShadows(lamps, 1) == std::vector<uint32_t>{1, 2, 1, 1, 0});
	CHECK(ShareRayShadows(lamps, 2) == std::vector<uint32_t>{2, 3, 2, 2, 0});
}

TEST_CASE("Of too many lamps in one place the last ones get no number")
{
	const std::vector<RenderLight> lamps(10, Lamp({0, 0, 0}, 5));
	const std::vector<uint32_t> numbers = ShareRayShadows(lamps, 2);
	for (uint32_t i = 0; i < 10; i++)
		CHECK_EQ(numbers[i], i + 2 <= Shaders::RayShadowsAtOnce ? i + 2 : 0);
}

TEST_CASE("Rays reach what throws a shadow into the picture, and what is large in a mirror")
{
	// The eye looks along -Z.
	const mat4 clipFromView = ProjectionMatrix(Camera{}, 1.0f, 1000);
	RayReach reach{.Seen = FrustumOf(clipFromView)};
	const auto box = [](vec3 center) { return Bounds{center - 0.5f, center + 0.5f}; };
	CHECK_FALSE(reach.Has(box({0, 0, -10}))); // There is no light, and no mirror.
	reach.AlongSun = glm::normalize(vec3(0, -1, 0));
	CHECK(reach.Has(box({0, 0, -10})));
	CHECK(reach.Has(box({0, 200, -10})));        // High above, but its shadow falls into the picture.
	CHECK_FALSE(reach.Has(box({0, -200, -10}))); // That of this one falls away from it.
	CHECK_FALSE(reach.Has(box({200, 0, -10})));
	CHECK_FALSE(reach.Has(box({0, 0, 10})));
	reach.AlongSun = glm::normalize(vec3(0, 0, -1)); // From behind the eye.
	CHECK(reach.Has(box({0, 0, 10})));

	reach.AlongSun = std::nullopt;
	const RenderLight lamp = Lamp({0, 0, 30}, 5);
	reach.Lamps = {&lamp};
	CHECK(reach.Has(box({0, 5, 30})));
	CHECK_FALSE(reach.Has(box({0, 6, 30})));

	reach.Lamps.clear();
	reach.HasMirrors = true;
	CHECK(reach.Has(box({0, 0, 50})));
	CHECK_FALSE(reach.Has(box({0, 0, 500})));
	reach.Eye.Lens.FieldOfView = 5; // It is large in this one.
	CHECK(reach.Has(box({0, 0, 500})));
	reach.Eye.Lens = {.Kind = Projection::Orthographic, .Height = 10}; // And in this one, from wherever.
	CHECK(reach.Has(box({0, 0, 5000})));
	reach.Eye.Lens.Height = 1000;
	CHECK_FALSE(reach.Has(box({0, 0, 50})));
}

TEST_CASE("Without a perspective the ground for rays is as fine as its picture is high, and only where one sees it")
{
	Terrain terrain;
	const Ground flat(ivec2(32));
	terrain.Dug = std::make_shared<const Ground>(flat.WithHeights(
		{0, 0}, flat.Cells(), [](ivec2 corner, float) { return 10 * std::sin(float(corner.x) * 0.1f); }));
	const mat4 world = WorldFromCells(terrain, *terrain.Dug, mat4(1.0f));
	const PlacedGround ground{terrain.Dug, world, glm::inverse(world)};
	const auto stepAt = [&](const GroundCut& cut, vec3 place)
	{
		const vec3 cell(ground.CellsFromWorld * vec4(place, 1));
		for (const GroundPiece& piece : cut.Pieces())
			if (cell.x >= float(piece.First.x) && cell.z >= float(piece.First.y) && cell.x < float(piece.Last.x) &&
				cell.z < float(piece.Last.y))
				return piece.Step;
		return 0;
	};
	const auto triangles = [](const GroundCut& cut)
	{
		int64_t sum = 0;
		for (const GroundPiece& piece : cut.Pieces())
			sum += int64_t(piece.Across().x) * piece.Across().y * 2;
		return sum;
	};
	RenderCamera eye;
	eye.Lens = {.Kind = Projection::Orthographic, .Height = 40};
	const vec3 target(100, 0, -300);
	for (const vec3 degrees : {vec3(0, 0, 0), vec3(-30, 45, 0), vec3(-90, 0, 0), vec3(-10, 100, 0)})
	{
		CAPTURE(degrees.x);
		CAPTURE(degrees.y);
		eye.Rotation = FromEulerDegrees(degrees);
		const vec3 ahead = eye.Rotation * vec3(0, 0, -1), right = eye.Rotation * vec3(1, 0, 0);
		std::vector<GroundPlace> before;
		for (const float away : {3000.0f, 5000.0f})
		{
			eye.Position = target - ahead * away;
			const std::vector<GroundPlace> places = PlacesOf(eye, 1.5f, nullptr, ground, vec2(1));
			const GroundCut cut(terrain.Dug->Blocks(), vec2(1), places);
			for (const float beside : {-29.0f, 0.0f, 29.0f})
				CHECK_EQ(stepAt(cut, target + right * beside), 1);
			// All of it would be 33 millions. Level, one looks along four kilometres.
			CHECK_LT(triangles(cut), degrees.x == 0 ? 2'500'000 : 1'000'000);
			CHECK((before.empty() || before == places));
			before = places;
		}
	}
	eye.Rotation = FromEulerDegrees({-90, 0, 0});
	eye.Position = vec3(0, 100, 0);
	eye.Lens.Height = 1000; // Now a pixel is a metre wide.
	CHECK_EQ(stepAt(GroundCut(terrain.Dug->Blocks(), vec2(1), PlacesOf(eye, 1, nullptr, ground, vec2(1))), vec3(0)), 8);
	eye.Lens.Height = 30;
	eye.Position = vec3(5000, 100, 0); // Beside all of it.
	CHECK_LT(triangles(GroundCut(terrain.Dug->Blocks(), vec2(1), PlacesOf(eye, 1, nullptr, ground, vec2(1)))), 30'000);
}

TEST_CASE("Ground for rays does not change with every step of an eye")
{
	Terrain terrain;
	terrain.Dug = std::make_shared<const Ground>(ivec2(32));
	const mat4 world = WorldFromCells(terrain, *terrain.Dug, mat4(1.0f));
	const PlacedGround ground{terrain.Dug, world, glm::inverse(world)};
	RenderCamera eye;
	std::vector<GroundPlace> places;
	int changes = 0;
	for (int i = 0; i < 40; i++)
	{
		// To and fro over the lines where it would become twice as wide, and where it would be another place.
		eye.Position = vec3(16 + (i % 2) * 0.5f, 255 + (i % 2) * 2, 0);
		std::vector<GroundPlace> now = PlacesOf(eye, 1.5f, places.empty() ? nullptr : &places.front(), ground, vec2(1));
		changes += now != places;
		places = std::move(now);
	}
	CHECK_EQ(changes, 1);
	eye.Position.y = 1100;
	CHECK_EQ(PlacesOf(eye, 1.5f, &places.front(), ground, vec2(1)).front().Width, 16);
	eye.Position.y = 10;
	CHECK_EQ(PlacesOf(eye, 1.5f, &places.front(), ground, vec2(1)).front().Width, 1);
}

TEST_SUITE_END();
