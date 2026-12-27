#include "Engine/Render/ProbeGrid.h"

#include <doctest/doctest.h>

#include <limits>

using namespace Engine;

TEST_SUITE_BEGIN("Render");

static void CheckNear(vec3 is, vec3 wanted)
{
	CAPTURE(is.x);
	CAPTURE(is.y);
	CAPTURE(is.z);
	CHECK_LT(glm::distance(is, wanted), 1e-4f);
}

TEST_CASE("Probes stand in the middle of the cells of their box")
{
	const ProbeGrid grid = MakeProbeGrid(glm::translate(mat4(1.0f), vec3(10, 0, 0)), {4, 2, 3.2f}, 1, 1000);
	CHECK_EQ(grid.Count, uvec3(4, 2, 4)); // So that they are no farther apart than was asked for.
	CheckNear(grid.Spacing, {1, 1, 0.8f});
	CheckNear(grid.PlaceOf({0, 0, 0}), {8.5f, -0.5f, -1.2f});
	CheckNear(grid.PlaceOf({3, 1, 3}), {11.5f, 0.5f, 1.2f});
	CheckNear(grid.Box().Min, {8, -1, -1.6f});
	CheckNear(grid.Box().Max, {12, 1, 1.6f});
	CheckNear(vec3(grid.GridFromWorld() * vec4(grid.PlaceOf({2, 1, 3}), 1)), {2, 1, 3});
	CHECK_EQ(MakeProbeGrid(mat4(1.0f), vec3(10), 0.1f, 1u << 30).Count, uvec3(100)); // And not one more by rounding.
}

TEST_CASE("The box of probes turns with its entity, and grows with its scale without stretching anything")
{
	const Placement place{.Position = {1, 2, 3}, .Rotation = FromEulerDegrees({0, 90, 0}), .Scale = {2, 1, 1}};
	const ProbeGrid grid = MakeProbeGrid(ToMatrix(place), {3, 1, 2}, 1, 1000);
	CHECK_EQ(grid.Count, uvec3(6, 1, 2));
	CheckNear(grid.Spacing, vec3(1));
	CheckNear(grid.Box().Max - grid.Box().Min, {2, 1, 6});
	for (int axis = 0; axis < 3; axis++)
		CHECK_EQ(glm::length(vec3(grid.WorldFromBox[axis])), doctest::Approx(1));
}

TEST_CASE("Too many probes stand farther apart, and a box without any size has one")
{
	const ProbeGrid grid = MakeProbeGrid(mat4(1.0f), {100, 20, 50}, 0.1f, 4096);
	CHECK_LE(grid.Probes(), 4096);
	CHECK_GT(grid.Probes(), 2000);
	CheckNear(grid.Size(), {100, 20, 50});
	CHECK_EQ(MakeProbeGrid(mat4(1.0f), vec3(0), 1, 4096).Probes(), 1);
	CHECK_EQ(MakeProbeGrid(mat4(1.0f), vec3(1e9f), 0.05f, 4096).Probes() <= 4096, true);
	const float none = std::numeric_limits<float>::quiet_NaN(), endless = std::numeric_limits<float>::infinity();
	CHECK_LE(MakeProbeGrid(mat4(1.0f), {endless, 1, 1}, 1, 4096).Probes(), 4096);
	CHECK_LE(MakeProbeGrid(mat4(1.0f), {1, none, 1e30f}, 1, 4096).Probes(), 4096);
}

TEST_CASE("Ground is as fine in a box as its probes are far apart along the ground")
{
	const auto width = [](vec3 size, float spacing)
	{ return MakeProbeGrid(mat4(1.0f), size, spacing, s_MostProbesInBox).GroundWidth(); };
	CHECK_EQ(width(vec3(16), 1), doctest::Approx(0.25));
	CHECK_EQ(width({2048, 128, 2048}, 32), doctest::Approx(8));
	CHECK_EQ(width({2048, 2, 2048}, 32), doctest::Approx(16)); // Where one layer has to do, or there would be too many,
	CHECK_EQ(width({2, 2048, 2048}, 32), doctest::Approx(16)); // also if it is turned.
}

TEST_CASE("Only probes near a change look around again")
{
	const ProbeGrid grid = MakeProbeGrid(mat4(1.0f), vec3(10), 1, 1000); // They stand at -4.5, -3.5 and so on.
	const ProbeRange near = ProbesNear(grid, {vec3(0), vec3(0)});
	CHECK_EQ(near.First, uvec3(3));
	CHECK_EQ(near.End, uvec3(7));
	CHECK(ProbesNear(grid, {vec3(8), vec3(9)}).IsEmpty());
	CHECK(ProbesNear(grid, Bounds()).IsEmpty());
	CHECK_EQ(ProbesNear(grid, {vec3(-100), vec3(100)}).End, uvec3(10));
	const float nothing = std::numeric_limits<float>::quiet_NaN();
	CHECK(ProbesNear(grid, {vec3(nothing), vec3(nothing)}).IsEmpty());
}

TEST_SUITE_END();
