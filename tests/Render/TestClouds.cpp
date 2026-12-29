#include "Engine/Assets/BuiltIn.h"
#include "Engine/Sky/Daylight.h"
#include "Render/ReferenceImage.h"
#include "Render/Stage.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <string_view>

using namespace Engine;
using Tests::CheckAgainstReference;
using Tests::Stage;

TEST_SUITE_BEGIN("Clouds");

namespace
{

class Outside
{
public:
	Outside()
	{
		On.Put("Ground", "Plane", {.Color = vec4(0.20f, 0.19f, 0.15f, 1), .Roughness = 0.95f}, vec3(0), vec3(0),
			vec3(60000));
		On.Scene->Add<PostProcessing>(
			On.Scene->Create("Effects"), {.Tone = Tonemapper::None, .Bloom = 0, .Occlusion = 0, .AntiAliasing = false});
	}

	Image Draw(const Atmosphere& atmosphere, uvec2 size = {320, 180})
	{
		Atmosphere* found = nullptr;
		On.Scene->Each<Atmosphere>([&](Entity, Atmosphere& one) { found = &one; });
		if (found)
			*found = atmosphere;
		else
			On.Scene->Add<Atmosphere>(On.Scene->Create("Atmosphere"), atmosphere);
		return On.Picture(size);
	}

	void Look(vec3 from, float up, float turn = 0, float fieldOfView = 65)
	{
		On.Eye.Position = from;
		On.Eye.Rotation = FromEulerDegrees({up, turn, 0});
		On.Eye.Lens.FieldOfView = fieldOfView;
	}

	Stage On;
};

double Bright(const Image& image, uint32_t x, uint32_t y)
{
	const auto pixel = image.At(x, y);
	return (pixel[0] + pixel[1] + pixel[2]) / 765.0;
}

double Average(const Image& image)
{
	double sum = 0;
	for (uint32_t y = 0; y < image.Height; y++)
		for (uint32_t x = 0; x < image.Width; x++)
			sum += Bright(image, x, y);
	return sum / (image.Width * image.Height);
}

double Apart(const Image& a, const Image& b)
{
	double sum = 0;
	for (uint32_t y = 0; y < a.Height; y++)
		for (uint32_t x = 0; x < a.Width; x++)
			for (size_t i = 0; i < 3; i++)
				sum += std::abs(static_cast<int>(a.At(x, y)[i]) - static_cast<int>(b.At(x, y)[i]));
	return sum / (3.0 * a.Width * a.Height);
}

// The share of pixels that are not as they are in the other one.
double ShareThatDiffers(const Image& a, const Image& b, double by)
{
	uint32_t count = 0;
	for (uint32_t y = 0; y < a.Height; y++)
		for (uint32_t x = 0; x < a.Width; x++)
			count += std::abs(Bright(a, x, y) - Bright(b, x, y)) > by;
	return double(count) / (a.Width * a.Height);
}

} // namespace

TEST_CASE("CloudCover is the share of the sky that is covered")
{
	Outside outside;
	Atmosphere atmosphere{.Time = 12, .HighClouds = 0, .CloudThickness = 600};
	// So high above all of them that each is seen straight from above, and so many that chance hardly matters.
	outside.Look(vec3(0, 60000, 0), -90, 0, 50);
	const Image none = outside.Draw(atmosphere);
	double last = 0;
	for (const float cover : {0.2f, 0.4f, 0.6f, 0.8f, 1.0f})
	{
		atmosphere.CloudCover = cover;
		const double share = ShareThatDiffers(outside.Draw(atmosphere), none, 0.05);
		INFO(cover << " " << share);
		CHECK_GT(share, last);
		CHECK_LT(std::abs(share - cover), 0.08);
		last = share;
	}
	CHECK_EQ(outside.On.Errors(), 0);
}

TEST_CASE("The cover is what the setting says in every pattern and in both layers")
{
	Outside outside;
	outside.Look(vec3(0, 60000, 0), -90, 0, 30);
	const Atmosphere clear{.Time = 12, .HighClouds = 0};
	const Image none = outside.Draw(clear, {640, 360});
	for (const CloudPattern pattern :
		{CloudPattern::Scattered, CloudPattern::Rows, CloudPattern::Waves, CloudPattern::Cells, CloudPattern::Lenses})
		for (const bool isLow : {true, false})
		{
			Atmosphere atmosphere = clear;
			(isLow ? atmosphere.CloudPattern : atmosphere.MidCloudPattern) = pattern;
			(isLow ? atmosphere.CloudCover : atmosphere.MidCloudCover) = 0.5f;
			atmosphere.CloudThickness = 600;
			atmosphere.CloudSize = 0.5f; // As many of them as there are of the others.
			const double share = ShareThatDiffers(outside.Draw(atmosphere, {640, 360}), none, 0.05);
			const std::string layer = isLow ? "low" : "middle";
			INFO("pattern " << int(pattern) << ", " << layer << ": " << share);
			CHECK_LT(std::abs(share - 0.5), 0.1);
		}
	CHECK_EQ(outside.On.Errors(), 0);
}

TEST_CASE("Rows follow the wind and waves lie across it, wherever it blows")
{
	Outside outside;
	outside.Look(vec3(0, 60000, 0), -90, 0, 30);
	// How much the picture changes over a kilometre or so to the side, compared with as far up.
	const auto sideways = [&](CloudPattern pattern, float wind)
	{
		const Image image = outside.Draw({.Time = 12,
											 .HighClouds = 0,
											 .CloudCover = 0.5f,
											 .CloudThickness = 600,
											 .CloudPattern = pattern,
											 .WindDirection = wind},
			{360, 360});
		double across = 0, up = 0;
		for (uint32_t y = 0; y + 12 < image.Height; y++)
			for (uint32_t x = 0; x + 12 < image.Width; x++)
			{
				across += std::abs(Bright(image, x + 12, y) - Bright(image, x, y));
				up += std::abs(Bright(image, x, y + 12) - Bright(image, x, y));
			}
		return across / up;
	};
	CHECK_GT(sideways(CloudPattern::Rows, 0), 1.3); // The wind blows up in the picture, and so the rows go.
	CHECK_LT(sideways(CloudPattern::Rows, 90), 1 / 1.3);
	CHECK_LT(sideways(CloudPattern::Waves, 0), 1 / 1.3);
	CHECK_GT(sideways(CloudPattern::Waves, 90), 1.3);
	CHECK_EQ(outside.On.Errors(), 0);
}

TEST_CASE("No pattern of clouds has a seam where it begins again")
{
	Outside outside;
	// Straight down onto the middle of the world, where all of them begin: 4 km, 8 m in a pixel.
	outside.Look(vec3(0, 60000, 0), -90, 0, 3.9f);
	for (const CloudPattern pattern :
		{CloudPattern::Scattered, CloudPattern::Rows, CloudPattern::Waves, CloudPattern::Cells, CloudPattern::Lenses})
		for (const bool isLow : {true, false})
		{
			Atmosphere atmosphere{.Time = 12, .HighClouds = 0};
			(isLow ? atmosphere.CloudPattern : atmosphere.MidCloudPattern) = pattern;
			(isLow ? atmosphere.CloudCover : atmosphere.MidCloudCover) = 0.5f;
			atmosphere.MidCloudSize = 2;
			const Image image = outside.Draw(atmosphere, {512, 512});
			// How far neighbors are apart, close to the two lines on which the map ends, and elsewhere.
			double close = 0, elsewhere = 0;
			int closeCount = 0, elsewhereCount = 0;
			for (uint32_t y = 1; y < 511; y++)
				for (uint32_t x = 1; x < 511; x++)
				{
					const double apart = std::max(std::abs(Bright(image, x + 1, y) - Bright(image, x, y)),
						std::abs(Bright(image, x, y + 1) - Bright(image, x, y)));
					const bool isClose = std::abs(int(x) - 256) < 4 || std::abs(int(y) - 256) < 4;
					(isClose ? close : elsewhere) += apart * apart;
					(isClose ? closeCount : elsewhereCount)++;
				}
			close /= closeCount;
			elsewhere /= elsewhereCount;
			INFO("pattern ", int(pattern), isLow ? ", low: " : ", middle: ", close, " there, and ", elsewhere);
			CHECK_GT(elsewhere, 0.00003); // There are clouds.
			// None of them has more than 1.6 times as much there. Waves had 2.5 and 3.3 when they were torn.
			CHECK_LT(close, 2 * elsewhere);
		}
	CHECK_EQ(outside.On.Errors(), 0);
}

TEST_CASE("The tops of storms spread out, and clouds lean the way the wind blows")
{
	Outside outside;
	outside.Look(vec3(0, 60000, 0), -90, 0, 50);
	const Atmosphere clear{.Time = 12, .HighClouds = 0};
	const Image none = outside.Draw(clear);
	Atmosphere storm = clear;
	storm.CloudCover = 0.3f;
	storm.CloudSize = 2;
	storm.CloudThickness = 9000;
	const double towers = ShareThatDiffers(outside.Draw(storm), none, 0.05);
	storm.CloudAnvil = 1;
	const double anvils = ShareThatDiffers(outside.Draw(storm), none, 0.05);
	CHECK_GT(anvils, 1.2 * towers);

	Atmosphere fair = clear;
	fair.CloudCover = 0.4f;
	fair.CloudThickness = 2000;
	fair.WindDirection = -90; // To the right.
	const Image upright = outside.Draw(fair);
	fair.WindShear = 2;
	const Image leaning = outside.Draw(fair);
	const auto apartWhenMoved = [&](int by)
	{
		double apart = 0;
		for (int y = 0; y < int(upright.Height); y++)
			for (int x = 20; x < int(upright.Width) - 20; x++)
				apart += std::abs(
					Bright(upright, uint32_t(x), uint32_t(y)) - Bright(leaning, uint32_t(x + by), uint32_t(y)));
		return apart;
	};
	int best = -10;
	for (int by = -10; by <= 10; by++)
		if (apartWhenMoved(by) < apartWhenMoved(best))
			best = by;
	INFO(best);
	CHECK_GE(best,
		2); // Their tops are what is seen, half a kilometre above the bottom and more. A pixel is 300 metres wide.
	CHECK_LE(best, 10);
	CHECK_EQ(outside.On.Errors(), 0);
}

TEST_CASE("The middle layer lies over the low one, and both take light from the ground")
{
	Outside outside;
	Atmosphere atmosphere{.Time = 12, .HighClouds = 0, .MidCloudCover = 1, .MidCloudDensity = 4};
	outside.Look(vec3(0, 20000, 0), -90);
	const Image alone = outside.Draw(atmosphere);
	atmosphere.CloudCover = 0.5f;
	CHECK_LT(Apart(outside.Draw(atmosphere), alone), 1.5); // What lies below it cannot be seen through it.
	atmosphere.MidCloudCover = 0;
	CHECK_GT(Apart(outside.Draw(atmosphere), alone), 10);

	// Under a closed one hardly any is left, whichever it is.
	outside.Look(vec3(0, 8, 0), -90);
	const double lit = Average(outside.Draw({.Time = 12, .HighClouds = 0}));
	const double low = Average(outside.Draw({.Time = 12, .HighClouds = 0, .CloudCover = 1}));
	const double mid = Average(outside.Draw({.Time = 12, .HighClouds = 0, .MidCloudCover = 1, .MidCloudDensity = 2}));
	CHECK_LT(low, 0.85 * lit);
	CHECK_LT(mid, 0.85 * lit);

	// A cloud below others is darker than one in the sun.
	outside.Look(vec3(0, 2000, 0), -90, 0, 30);
	const Atmosphere below{.Time = 12, .HighClouds = 0, .CloudCover = 1, .CloudHeight = 800, .CloudThickness = 600};
	const double inSun = Average(outside.Draw(below));
	Atmosphere covered = below;
	covered.MidCloudCover = 1;
	covered.MidCloudDensity = 2;
	CHECK_LT(Average(outside.Draw(covered)), 0.9 * inSun);
	CHECK_EQ(outside.On.Errors(), 0);
}

TEST_CASE("Clouds move with the wind while the game runs, and their shadows with them")
{
	Outside outside;
	Atmosphere atmosphere{.Time = 12, .HighClouds = 0, .CloudCover = 0.45f, .WindSpeed = 10, .WindDirection = 90};
	// The ground from just below them. All that differs on it is what the clouds do to its light.
	outside.Look(vec3(0, 1100, 0), -90, 0, 90);
	const Image without = outside.Draw({.Time = 12, .HighClouds = 0});
	const Image now = outside.Draw(atmosphere);
	CHECK_GT(ShareThatDiffers(now, without, 0.1), 0.15); // Some of it lies in shadow,
	uint32_t lit = 0;
	for (uint32_t x = 0; x < now.Width; x++)
		for (uint32_t y = 0; y < now.Height; y++)
			lit += Bright(now, x, y) > 0.8 * Bright(without, x, y);
	CHECK_GT(lit, now.Width * now.Height / 5); // and some in the sun.
	CHECK(outside.On.Renderer->Statistics().HasMotion);
	CHECK_EQ(Apart(outside.Draw(atmosphere), now), 0);

	// Seen from this height one pixel is 2200 / 180 metres wide. The wind blows to the left.
	outside.On.Eye.Position.x -= 440;
	outside.On.Clock = 44;
	const Image later = outside.Draw(atmosphere);
	outside.On.Clock = 0;
	const Image beside = outside.Draw(atmosphere);
	// Other clouds stand above the scene by then, so all of it gets a little brighter or darker. That is not what
	// counts.
	const auto shadowsApart = [&](const Image& a, const Image& b)
	{
		const double brighter = Average(a) - Average(b);
		double apart = 0;
		for (uint32_t y = 0; y < a.Height; y++)
			for (uint32_t x = 0; x < a.Width; x++)
				apart += std::abs(Bright(a, x, y) - Bright(b, x, y) - brighter);
		return 255 * apart / (a.Width * a.Height);
	};
	const double unmoved = shadowsApart(beside, now), moved = shadowsApart(later, now);
	INFO("moved with them " << moved << ", not moved " << unmoved << ", brighter "
							<< 255 * (Average(later) - Average(now)));
	CHECK_GT(unmoved, 3);
	CHECK_LT(moved, 0.25 * unmoved); // They also change their shape a little on the way.

	atmosphere.WindSpeed = 0;
	outside.Draw(atmosphere);
	CHECK_FALSE(outside.On.Renderer->Statistics().HasMotion);
	CHECK_EQ(outside.On.Errors(), 0);
}

TEST_CASE("Under a closed layer it is darker, and nothing throws a shadow")
{
	Outside outside;
	// Only its shadow is seen: at noon in June the sun stands 68 degrees high in the south.
	outside.On.Put("Roof", "Cube", {}, vec3(0, 12, 0), vec3(0), vec3(2, 0.1f, 2));
	outside.Look(vec3(0, 8, -4.75f), -90);
	Atmosphere atmosphere{.Time = 12, .HighClouds = 0};
	const auto contrast = [&](const Image& image)
	{ return Bright(image, 10, 10) - Bright(image, image.Width / 2, image.Height / 2); };
	const Image clear = outside.Draw(atmosphere);
	atmosphere.CloudCover = 1;
	atmosphere.CloudDensity = 2;
	const Image overcast = outside.Draw(atmosphere);
	CHECK_LT(Average(overcast), 0.8 * Average(clear));
	CHECK_GT(Average(overcast), 0.15 * Average(clear)); // Light still comes from everywhere.
	CHECK_GT(contrast(clear), 0.1);
	CHECK_LT(contrast(overcast), 0.2 * contrast(clear));
	CHECK_EQ(outside.On.Errors(), 0);
}

TEST_CASE("Clouds stand behind what is nearer, and before what is farther")
{
	Outside outside;
	Atmosphere atmosphere{.Time = 12, .HighClouds = 0, .CloudCover = 1, .CloudHeight = 1000, .CloudThickness = 800};
	const Material red{.Color = vec4(0.8f, 0.02f, 0.02f, 1), .Roughness = 1, .Emission = vec3(0.6f, 0, 0)};
	const Entity wall = outside.On.Put("Wall", "Cube", red, vec3(0, 700, 0), vec3(0), vec3(300, 1, 300));
	outside.Look(vec3(0, 0.5f, 0), 90, 0, 30);
	const auto isRed = [&]
	{
		const Image image = outside.Draw(atmosphere);
		const auto pixel = image.At(image.Width / 2, image.Height / 2);
		return pixel[0] > pixel[1] + 60;
	};
	CHECK(isRed());
	outside.On.Scene->TryGet<Transform>(wall)->Position.y = 2500;
	outside.On.Scene->TryGet<Transform>(wall)->Scale = vec3(3000, 1, 3000);
	CHECK_FALSE(isRed());
	atmosphere.CloudCover = 0;
	CHECK(isRed());
	CHECK_EQ(outside.On.Errors(), 0);
}

TEST_CASE("Clouds are seen in mirrors, with rays and without")
{
	Outside outside;
	outside.On.Put(
		"Mirror", "Plane", {.Color = vec4(0.95f), .Metallic = 1, .Roughness = 0}, vec3(0, 0.1f, 0), vec3(0), vec3(200));
	Atmosphere atmosphere{.Time = 12, .HighClouds = 0};
	for (const bool rays : {false, true})
	{
		if (rays && !outside.On.Renderer->CanTraceRays())
			break;
		outside.On.Graphics.RayTracedReflections = rays;
		outside.Look(vec3(0, 2, 0), -40);
		atmosphere.CloudCover = 0;
		const Image without = outside.Draw(atmosphere);
		atmosphere.CloudCover = 0.6f;
		const Image mirrored = outside.Draw(atmosphere);
		CHECK_GT(ShareThatDiffers(mirrored, without, 0.05), 0.3);
		if (!rays)
			continue;
		// The same clouds as above, upside down.
		outside.Look(vec3(0, -2, 0), 40);
		const Image above = outside.Draw(atmosphere);
		double apart = 0;
		for (uint32_t y = 0; y < above.Height; y++)
			for (uint32_t x = 0; x < above.Width; x++)
				apart += std::abs(Bright(above, x, y) - Bright(mirrored, x, above.Height - 1 - y) / 0.95);
		CHECK_LT(apart / (above.Width * above.Height), 0.05);
	}
	CHECK_EQ(outside.On.Errors(), 0);
}

TEST_CASE("Without thick clouds nothing is done for them, and they leave nothing behind")
{
	Outside outside;
	outside.Look(vec3(0, 2, 0), 15);
	Atmosphere atmosphere{.Time = 15};
	const Image before = outside.Draw(atmosphere);
	atmosphere.CloudCover = 0.5f;
	CHECK_GT(Apart(outside.Draw(atmosphere), before), 5);
	atmosphere.CloudCover = 0;
	CHECK_EQ(Apart(outside.Draw(atmosphere), before), 0);
	CHECK_EQ(outside.On.Errors(), 0);
}

TEST_CASE("Several views of one scene are drawn at once, at other times and with nothing of its clouds in them")
{
	Outside outside;
	outside.Look(vec3(0, 2, 0), 15);
	outside.Draw({.CloudCover = 0.5f});
	nvrhi::IDevice* device = outside.On.Card->Nvrhi();
	const nvrhi::FramebufferHandle target =
		device->createFramebuffer(nvrhi::FramebufferDesc().addColorAttachment(device->createTexture(nvrhi::TextureDesc()
				.setWidth(64)
				.setHeight(36)
				.setFormat(nvrhi::Format::RGBA8_UNORM)
				.setIsRenderTarget(true)
				.enableAutomaticStateTracking(nvrhi::ResourceStates::RenderTarget))));
	outside.On.Eye.Lens.Kind =
		Projection::Orthographic; // It does not see them, so what is written for it is never read.
	const RenderScene scene = GatherScene(*outside.On.Scene, outside.On.Renderer->Animations());
	const std::shared_ptr<ViewBuffers> first = outside.On.Renderer->MakeBuffers(),
									   second = outside.On.Renderer->MakeBuffers();
	const nvrhi::CommandListHandle commands = device->createCommandList();
	commands->open();
	for (int i = 0; i < 4; i++)
		outside.On.Renderer->Render(
			commands, target, scene, {.Eye = outside.On.Eye, .Clock = i * 10.0}, i % 2 == 0 ? *first : *second);
	commands->close();
	device->executeCommandList(commands);
	device->waitForIdle();
	CHECK_EQ(outside.On.Errors(), 0);
}

TEST_CASE("Clouds can be drawn at the limits of every setting, from below, inside and above")
{
	Outside outside;
	for (const float thickness : {100.0f, 12000.0f})
		for (const float height : {0.0f, 12000.0f})
			for (const float y : {1.0f, height + thickness * 0.5f, height + thickness + 500})
				for (const float up : {-89.0f, 0.0f, 90.0f})
				{
					outside.Look(vec3(0, y, 0), up);
					outside.Draw({.Time = 17,
									 .HighClouds = 0,
									 .CloudCover = 1,
									 .CloudHeight = height,
									 .CloudThickness = thickness,
									 .CloudDensity = 4,
									 .CloudDetail = 3,
									 .CloudDetailSize = 0.25f,
									 .WindSpeed = 1000},
						{64, 36});
				}
	for (const CloudPattern pattern :
		{CloudPattern::Rows, CloudPattern::Waves, CloudPattern::Cells, CloudPattern::Lenses})
		for (const float size : {0.25f, 4.0f})
			for (const float up : {-89.0f, 5.0f, 90.0f})
			{
				outside.Look(vec3(0, 5000, 0), up);
				outside.Draw({.Time = 17,
								 .CloudCover = 0.5f,
								 .CloudHeight = 0,
								 .CloudThickness = 12000,
								 .CloudSize = size,
								 .CloudPattern = pattern,
								 .CloudAnvil = 1,
								 .MidCloudCover = 1,
								 .MidCloudHeight = size < 1 ? 0.0f : 12000.0f,
								 .MidCloudThickness = size < 1 ? 100.0f : 2500.0f,
								 .MidCloudDensity = 4,
								 .MidCloudSize = 2 * size,
								 .MidCloudPattern = pattern,
								 .MidCloudDetail = 3,
								 .WindShear = 2},
					{64, 36});
			}
	outside.Look(vec3(0, 2, 0), 20);
	const Image thin = outside.Draw({.CloudCover = 1, .CloudDensity = 1e-6f, .CloudDetail = 0, .CloudDetailSize = 4});
	CHECK_LT(Apart(thin, outside.Draw({})), 0.5); // Nothing is so thin that it cannot be seen through.
	CHECK_EQ(outside.On.Errors(), 0);
}

TEST_CASE("Clouds of low quality are the same ones, and what stands before them stays as it is")
{
	Outside outside;
	const Material red{.Color = vec4(0.8f, 0.02f, 0.02f, 1), .Roughness = 1, .Emission = vec3(4, 0, 0)};
	outside.On.Put("Mast", "Cube", red, vec3(-60, 60, -200), vec3(0, 0, 20), vec3(2, 160, 2));   // About a pixel wide.
	outside.On.Put("Tower", "Cube", red, vec3(900, 1400, -3000), vec3(0), vec3(200, 2800, 200)); // Up into the clouds.
	outside.Look(vec3(0, 2, 0), 16);
	const Atmosphere clear{.Time = 14}, cloudy{.Time = 14, .CloudCover = 0.6f};
	const auto isRed = [](const Image& image, uint32_t x, uint32_t y)
	{ return image.At(x, y)[0] > 200 && image.At(x, y)[1] < 60; };
	const Image without = outside.Draw(clear), high = outside.Draw(cloudy);
	outside.On.Graphics.CloudQuality = CloudQuality::Low;
	CHECK_EQ(Apart(outside.Draw(clear), without), 0);
	const Image low = outside.Draw(cloudy);
	CHECK_GT(Apart(low, high), 0);
	CHECK_LT(Apart(low, high), 0.15 * Apart(high, without));
	int masts = 0, others = 0;
	for (uint32_t y = 0; y < low.Height; y++)
		for (uint32_t x = 0; x < low.Width; x++)
		{
			masts += isRed(high, x, y);
			others += isRed(high, x, y) != isRed(low, x, y);
		}
	CHECK_GT(masts, 100);
	CHECK_LT(others, 0.03 * masts);
	for (const uvec2 size : {uvec2(1), uvec2(5, 3), uvec2(67, 41)}) // Not to be divided by four.
		outside.Draw(cloudy, size);
	CHECK_EQ(outside.On.Errors(), 0);
}

TEST_CASE("Layers that reach into each other stand before and behind each other cloud by cloud")
{
	Outside outside;
	Stage& on = outside.On;
	const Atmosphere clear{.Time = 15, .HighClouds = 0};
	Atmosphere low = clear, middle = clear;
	low.CloudCover = 0.4f;
	low.CloudHeight = 0;
	low.CloudThickness = 5000;
	low.CloudDensity = 1.2f;
	middle.MidCloudCover = 0.6f;
	middle.MidCloudHeight = 1500;
	Atmosphere both = low;
	both.MidCloudCover = middle.MidCloudCover;
	both.MidCloudHeight = middle.MidCloudHeight;
	const Entity wall =
		on.Put("Wall", "Cube", {.Color = vec4(0, 0, 0, 1), .Emission = vec3(9, 0, 0)}, vec3(0), vec3(0), vec3(0));
	int certain = 0, right = 0;
	for (const float turn : {0.0f, 90.0f, 180.0f, 270.0f})
	{
		outside.Look(vec3(0, 2, 0), 14, turn);
		const auto draw = [&](const Atmosphere& atmosphere, bool hasWall)
		{
			Transform& place = *on.Scene->TryGet<Transform>(wall);
			place.Scale = hasWall ? vec3(40000, 40000, 10) : vec3(0);
			place.Rotation = FromEulerDegrees({0, turn, 0});
			place.Position = place.Rotation * vec3(0, 0, -5000);
			return outside.Draw(atmosphere);
		};
		const Image sky = draw(clear, false), onlyLow = draw(low, false), onlyMiddle = draw(middle, false),
					together = draw(both, false);
		const Image bare = draw(clear, true), lowBefore = draw(low, true), middleBefore = draw(middle, true);
		// How much of the red wall is hidden, as clouds are gray.
		const auto hidden = [&](const Image& image, uint32_t x, uint32_t y)
		{
			const auto red = [&](const Image& one) { return double(one.At(x, y)[0]) - one.At(x, y)[2]; };
			return 1 - red(image) / red(bare);
		};
		const auto apart = [](const Image& a, const Image& b, uint32_t x, uint32_t y)
		{ return std::abs(Bright(a, x, y) - Bright(b, x, y)); };
		for (uint32_t y = 0; y < sky.Height; y++)
			for (uint32_t x = 0; x < sky.Width; x++)
			{
				// Where the wall says that a middle cloud comes first and one of the low ones only behind it.
				if (hidden(middleBefore, x, y) < 0.9 || hidden(lowBefore, x, y) > 0.02 ||
					apart(onlyLow, sky, x, y) < 0.1 || apart(onlyLow, onlyMiddle, x, y) < 0.1)
					continue;
				certain++;
				right += apart(together, onlyMiddle, x, y) < apart(together, onlyLow, x, y);
			}
	}
	INFO(right << " of " << certain);
	CHECK_GT(certain, 300);
	CHECK_GT(right, 0.8 * certain);

	// Nothing jumps when the eye or a layer gets past the bottom of the other one.
	const auto jump = [&](Atmosphere a, Atmosphere b, float from, float to, float up)
	{
		outside.Look(vec3(0, from, 0), up);
		const Image before = outside.Draw(a);
		outside.Look(vec3(0, to, 0), up);
		return ShareThatDiffers(outside.Draw(b), before, 0.1);
	};
	CHECK_LT(jump(both, both, 1499, 1501, 0), 0.015);
	Atmosphere below = both, above = both;
	below.CloudHeight = above.CloudHeight = 1000;
	below.MidCloudHeight = 999;
	above.MidCloudHeight = 1001;
	CHECK_LT(jump(below, above, 2, 2, 14), 0.02);
	below.CloudHeight = above.CloudHeight = 1200;
	below.CloudThickness = above.CloudThickness = 1400;
	below.MidCloudHeight = 2599;
	above.MidCloudHeight = 2601;
	CHECK_LT(jump(below, above, 2, 2, 14), 0.01);
	CHECK_EQ(on.Errors(), 0);
}

TEST_CASE("Clouds beside the edge of a near one are not lost in large pictures")
{
	Outside outside;
	// Between towers that reach down to the ground rays go along their sides for kilometres before they get to the
	// next.
	const Atmosphere clear{.Time = 12, .HighClouds = 0};
	Atmosphere storm = clear;
	storm.CloudCover = 0.4f;
	storm.CloudHeight = 0;
	storm.CloudThickness = 9000;
	storm.CloudDensity = 1.5f;
	storm.CloudDetail = 2;
	storm.CloudAnvil = 0.7f;
	const uint32_t times = 5; // A large picture has shorter steps, and needs more of them.
	const uvec2 size(320, 180);
	for (const vec3 from : {vec3(-8000, 30, -28000), vec3(24000, 30, 0)})
	{
		outside.Look(from, 14, 180);
		const Image sky = outside.Draw(clear, size), small = outside.Draw(storm, size),
					large = outside.Draw(storm, size * times);
		uint32_t lost = 0;
		for (uint32_t y = 0; y < size.y; y++)
			for (uint32_t x = 0; x < size.x; x++)
			{
				double inSmall = 0, inLarge = 0; // How far from the clear sky, in the color that shows it most.
				for (size_t i = 0; i < 3; i++)
				{
					double sum = 0;
					for (uint32_t j = 0; j < times * times; j++)
						sum += large.At(x * times + j % times, y * times + j / times)[i];
					inSmall = std::max(inSmall, std::abs(double(small.At(x, y)[i]) - sky.At(x, y)[i]));
					inLarge = std::max(inLarge, std::abs(sum / (times * times) - sky.At(x, y)[i]));
				}
				lost += inSmall > 25 && inLarge < 8;
			}
		INFO("lost: " << double(lost) / (size.x * size.y));
		CHECK_LT(lost, size.x * size.y / 100);
	}
	CHECK_EQ(outside.On.Errors(), 0);
}

TEST_CASE("Clouds hide the grid of an editor behind them, and none that is before them")
{
	Outside outside;
	Stage& on = outside.On;
	on.Scene->TryGet<Transform>(on.Find("Ground"))->Position.y = -500; // At the height of the grid it would hide it.
	RenderShow show = RenderShow::Picture;
	// How opaque the grid is on average: how far a white one and a black one are apart.
	const auto opacity = [&](const Atmosphere& atmosphere)
	{
		outside.Draw(atmosphere, {64, 36}); // Puts it into the scene.
		const RenderScene scene = GatherScene(*on.Scene, on.Renderer->Animations());
		const auto draw = [&](float shade)
		{
			RenderOverlay overlay{.HasGrid = true};
			overlay.GridColor = vec4(vec3(shade), 1);
			overlay.AxisX = overlay.AxisZ = vec3(shade);
			Result<Image> image = on.Renderer->Picture(scene,
				RenderView{.Eye = on.Eye, .Show = show, .Graphics = on.Graphics, .Overlay = overlay, .Dither = false},
				{320, 180});
			REQUIRE(image);
			return image.Take();
		};
		return Apart(draw(1), draw(0));
	};
	const Atmosphere clear{.Time = 12, .HighClouds = 0};
	Atmosphere closed = clear, thin = clear;
	closed.CloudCover = 1;
	closed.CloudHeight = 1000;
	closed.CloudThickness = 800;
	closed.CloudDensity = 2;
	thin.MidCloudCover = 1;
	thin.MidCloudHeight = 1000;
	thin.MidCloudThickness = 300;
	thin.MidCloudDensity = 0.1f;
	outside.Look(vec3(0, 5000, 0), -90);
	const double whole = opacity(clear);
	CHECK_GT(whole, 2);
	for (const CloudQuality quality : {CloudQuality::High, CloudQuality::Low})
	{
		on.Graphics.CloudQuality = quality;
		CHECK_LT(opacity(closed), 0.03 * whole);
		const double through = opacity(thin);
		INFO("through thin ones: " << through / whole);
		CHECK_GT(through, 0.1 * whole);
		CHECK_LT(through, 0.9 * whole);
	}
	const auto isUnchanged = [&](const char* where)
	{
		INFO(where);
		const double without = opacity(clear);
		CHECK_GT(without, 0.5);
		CHECK_EQ(opacity(closed), doctest::Approx(without).epsilon(0.02));
	};
	outside.Look(vec3(0, 500, 0), -90);
	isUnchanged("clouds above the eye");
	outside.Look(vec3(0, -20, 0), 90);
	isUnchanged("the grid between the eye and the clouds");
	outside.Look(vec3(0, 5000, 0), -90);
	show = RenderShow::Wireframe;
	isUnchanged("wires");
	show = RenderShow::Picture;
	on.Eye.Lens.Kind = Projection::Orthographic;
	on.Eye.Lens.Height = 5000;
	isUnchanged("without perspective");
	CHECK_EQ(on.Errors(), 0);
}

TEST_CASE("The shading of clouds has neither stripes nor holes")
{
	Outside outside;
	Atmosphere atmosphere{.HighClouds = 0};
	atmosphere.CloudCover = 0.5f;
	atmosphere.CloudHeight = 100;
	atmosphere.CloudThickness = 6000;

	// Close by their shading changes little by little, so a line across it that is only a few pixels wide is a fault,
	// and a dot or a sudden step as well. Counts all calm places in these views, and the uneven ones among them.
	const auto checkViews = [&](vec3 from, float detail, std::initializer_list<float> sunHeights,
								std::initializer_list<float> turns, double mostUneven)
	{
		atmosphere.CloudDetail = detail;
		int calm = 0, uneven = 0;
		for (const float sunHeight : sunHeights)
			for (const float turn : turns)
			{
				atmosphere.Time = TimeOfSun(atmosphere, sunHeight, true);
				outside.Look(from, 28, turn, 35);
				const Image image = outside.Draw(atmosphere, {384, 216});
				// The mean of a pixel and its neighbors, as the brightness of one is rounded.
				const auto bright = [&](uint32_t x, uint32_t y)
				{
					double sum = 0;
					for (uint32_t i = 0; i < 9; i++)
						sum += Bright(image, x + i % 3 - 1, y + i / 3 - 1);
					return sum / 9;
				};
				for (uint32_t y = 9; y < image.Height - 9; y++)
					for (uint32_t x = 9; x < image.Width - 9; x++)
					{
						double least = 1, most = 0;
						for (uint32_t i = 0; i < 9; i++)
						{
							const double around = bright(x + 8 * (i % 3) - 8, y + 8 * (i / 3) - 8);
							least = std::min(least, around);
							most = std::max(most, around);
						}
						if (most - least > 0.06)
							continue; // Here a cloud ends.
						calm++;
						const double beside = bright(x - 4, y) + bright(x + 4, y) + bright(x, y - 4) + bright(x, y + 4);
						uneven += std::abs(bright(x, y) - beside / 4) > 0.006;
					}
			}
		INFO("detail " << detail << ": " << uneven << " of " << calm);
		CHECK_GT(calm, 30000 * static_cast<int>(sunHeights.size() * turns.size()));
		CHECK_LT(uneven, mostUneven * calm);
	};
	checkViews(vec3(-3000, 2, -12000), 0, {46.0f, 20.0f}, {150.0f, 180.0f, 210.0f, 240.0f},
		0.04);                                                            // Sides in the sun, without bumps,
	checkViews(vec3(3000, 2, -3000), 1, {46.0f}, {120.0f, 150.0f}, 0.02); // and shaded ones with them.

	// A ray that gets near a cloud must not end there, and one that has found a cloud must not lose it.
	const auto checkHoles = [&](const Atmosphere& clouds)
	{
		for (const float turn : {0.0f, 90.0f, 180.0f, 270.0f})
		{
			outside.Look(vec3(0, 2, 0), 20, turn);
			const Image image = outside.Draw(clouds, {320, 180});
			int holes = 0; // Pixels unlike all that is around them, where that is everywhere the same.
			for (uint32_t y = 3; y < image.Height - 3; y++)
				for (uint32_t x = 3; x < image.Width - 3; x++)
				{
					double least = 1, most = 0;
					for (uint32_t i = 0; i < 49; i++)
						if (i % 7 == 0 || i % 7 == 6 || i / 7 == 0 || i / 7 == 6)
						{
							const double around = Bright(image, x + i % 7 - 3, y + i / 7 - 3);
							least = std::min(least, around);
							most = std::max(most, around);
						}
					const double bright = Bright(image, x, y);
					holes += most - least < 0.04 && (bright > most + 0.03 || bright < least - 0.03);
				}
			INFO("turn " << turn << ": " << holes);
			CHECK_LT(holes, 60);
		}
	};
	atmosphere.Time = TimeOfSun(atmosphere, 46, true);
	for (const float detail : {0.0f, 0.05f})
	{
		CAPTURE(detail);
		atmosphere.CloudDetail = detail;
		checkHoles(atmosphere);
	}
	checkHoles({.Time = atmosphere.Time,
		.HighClouds = 0,
		.MidCloudCover = 0.5f,
		.MidCloudHeight = 1500,
		.MidCloudThickness = 2500,
		.MidCloudSize = 0.25f,
		.MidCloudDetail = 0}); // Tall, narrow and smooth.
	CHECK_EQ(outside.On.Errors(), 0);
}

TEST_CASE("The kinds of clouds look as they were accepted")
{
	Outside outside;
	outside.On.Scene->Each<PostProcessing>([](Entity, PostProcessing& effects) { effects = {}; });
	Atmosphere atmosphere{.North = -90, .MoonFollowsDate = false};
	const auto check = [&](const char* name)
	{ CHECK_EQ(CheckAgainstReference(name, outside.Draw(atmosphere, {800, 450}), outside.On.WithTextures()), ""); };
	const auto withSunAt = [&](float height) { atmosphere.Time = TimeOfSun(atmosphere, height, true); };
	outside.Look(vec3(0, 1.7f, 0), 14, 60);
	withSunAt(40);
	atmosphere.CloudCover = 0.35f;
	check("CloudsFair");
	atmosphere.CloudCover = 0.7f;
	atmosphere.CloudHeight = 1000;
	atmosphere.CloudThickness = 800;
	check("CloudsBroken");
	atmosphere.CloudCover = 0.6f;
	atmosphere.CloudHeight = 900;
	atmosphere.CloudThickness = 8000;
	atmosphere.CloudDensity = 1.5f;
	check("CloudsStorm");
	atmosphere = {.North = -90, .MoonFollowsDate = false, .CloudCover = 0.45f};
	withSunAt(2);
	outside.Look(vec3(0, 1.7f, 0), 12);
	check("CloudsSunset");
	outside.Look(vec3(0, 3500, 0), -12, 60);
	withSunAt(30);
	check("CloudsFromAbove");

	const Atmosphere clear{.North = -90, .MoonFollowsDate = false};
	outside.Look(vec3(0, 1.7f, 0), 14, 90, 75);
	atmosphere = clear;
	atmosphere.CloudCover = 0.4f;
	atmosphere.CloudHeight = 900;
	atmosphere.CloudThickness = 9000;
	atmosphere.CloudDensity = 1.5f;
	atmosphere.CloudSize = 2;
	atmosphere.CloudAnvil = 0.7f;
	withSunAt(30);
	check("CloudsAnvil");
	outside.Look(vec3(0, 1.7f, 0), 14);
	atmosphere = clear;
	atmosphere.CloudCover = 0.4f;
	atmosphere.CloudPattern = CloudPattern::Rows;
	withSunAt(45);
	check("CloudsRows");
	outside.Look(vec3(0, 1.7f, 0), 18, 60);
	atmosphere = clear;
	atmosphere.CloudCover = 0.3f;
	atmosphere.MidCloudCover = 0.6f;
	withSunAt(35);
	check("CloudsTwoLayers");
	atmosphere.CloudCover = 0;
	atmosphere.MidCloudPattern = CloudPattern::Waves;
	check("CloudsRipples");
	outside.Look(vec3(0, 1.7f, 0), 16, 20, 50);
	atmosphere = clear;
	atmosphere.MidCloudCover = 0.3f;
	atmosphere.MidCloudHeight = 3000;
	atmosphere.MidCloudThickness = 700;
	atmosphere.MidCloudSize = 6;
	atmosphere.MidCloudPattern = CloudPattern::Lenses;
	atmosphere.MidCloudDetail = 0;
	withSunAt(12);
	check("CloudsLenses");

	outside.On.Graphics.CloudQuality = CloudQuality::Low;
	outside.Look(vec3(0, 1.7f, 0), 14, 60);
	atmosphere = clear;
	atmosphere.CloudCover = 0.45f;
	withSunAt(40);
	check("CloudsLowQuality");
	CHECK_EQ(outside.On.Errors(), 0);
}

TEST_SUITE_END();
