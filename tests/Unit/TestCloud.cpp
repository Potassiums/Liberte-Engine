#include "Engine/Math/Bounds.h"
#include "Engine/Render/Cloud.h"

#include <doctest/doctest.h>

#include <array>
#include <cmath>

using namespace Engine;

TEST_SUITE_BEGIN("Render");

static constexpr std::array s_Types{
	CloudType::Cumulus, CloudType::Round, CloudType::Flat, CloudType::Storm, CloudType::Lens};

TEST_CASE("A cloud is hit from every side, on its outside, and beside its box never")
{
	const mat4 place = glm::translate(mat4(1.0f), vec3(3, 40, -7)) * glm::mat4_cast(FromEulerDegrees({20, 60, -15})) *
					   glm::scale(mat4(1.0f), vec3(2, 1, 0.5f));
	for (const CloudType type : s_Types)
	{
		const Cloud cloud{.Type = type, .Size = {20, 9, 16}};
		const mat4 worldFromBox = WorldFromCloudBox(cloud, place), boxFromWorld = glm::inverse(worldFromBox);
		CHECK_LT(glm::distance(vec3(worldFromBox * vec4(1, -1, 1, 1)), vec3(place * vec4(10, -4.5f, 8, 1))), 1e-4f);
		for (int up = -85; up <= 85; up += 17)
			for (int turn = 0; turn < 360; turn += 20)
			{
				INFO("type " << int(type) << ", up " << up << ", turn " << turn);
				const vec3 way = FromEulerDegrees({up, turn, 0}) * vec3(0, 0, -1);
				const vec3 middle(worldFromBox * vec4(0, -0.3f, 0, 1));
				const vec3 from = middle - way * 200.0f;
				const std::optional<CloudHit> hit = HitCloud(cloud, place, from, way);
				REQUIRE(hit);
				const vec3 at = from + way * hit->Distance;
				CHECK_LT(hit->Distance, 200);
				CHECK_LT(glm::dot(hit->Normal, way), 0);
				CHECK_EQ(glm::length(hit->Normal), doctest::Approx(1));
				const vec3 inBox = glm::abs(vec3(boxFromWorld * vec4(at, 1)));
				CHECK_LE(std::max({inBox.x, inBox.y, inBox.z}), 0.91f);
				// A longer direction is a shorter distance, and behind the eye there is nothing.
				CHECK_EQ(HitCloud(cloud, place, from, way * 4.0f)->Distance, doctest::Approx(hit->Distance / 4));
				CHECK_FALSE(HitCloud(cloud, place, from, -way));
				CHECK_FALSE(HitCloud(cloud, place, middle, way)); // Who is in it looks out of it.
				const vec3 side = glm::normalize(glm::cross(way, vec3(0, 1, 0)));
				CHECK_FALSE(HitCloud(cloud, place, from + side * 40.0f, way));
			}
	}
}

TEST_CASE("A cumulus is hit on its flat bottom from below, and what cannot be seen is not hit at all")
{
	const Cloud cloud;
	const std::optional<CloudHit> hit = HitCloud(cloud, mat4(1.0f), vec3(1, -30, 1), vec3(0, 1, 0));
	REQUIRE(hit);
	CHECK_EQ(hit->Distance, doctest::Approx(30 - 0.9f * 4.5f));
	CHECK_EQ(hit->Normal, vec3(0, -1, 0));

	CHECK_FALSE(HitCloud({.Density = 0}, mat4(1.0f), vec3(1, -30, 1), vec3(0, 1, 0)));
	CHECK_FALSE(HitCloud({.Size = {20, 0, 20}}, mat4(1.0f), vec3(1, -30, 1), vec3(0, 1, 0)));
	CHECK_FALSE(HitCloud(cloud, glm::scale(mat4(1.0f), vec3(0, 1, 1)), vec3(1, -30, 1), vec3(0, 1, 0)));
}

TEST_SUITE_END();
