// The Grid Texture node: how wide its lines are on the screen, where they lie on things, and what becomes of them far
// away. What a picture should show is worked out here point by point, without the formulas of the shader.
#include "Editor/ShaderGraph/ShaderMaker.h"
#include "Engine/Render/GlobalIllumination.h"
#include "Engine/ShaderGraph/ShaderNodes.h"
#include "Render/ReferenceImage.h"
#include "Render/Stage.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <format>
#include <functional>
#include <optional>

using namespace Engine;
using Engine::Editor::ShaderMaker;
using Tests::CheckAgainstReference;
using Tests::Stage;

namespace
{

using Values = std::vector<Json::Member>;

constexpr uvec2 s_Small{96, 64};
constexpr float s_Away = 8; // How far the eye is from a side that it looks at.

struct Grid // As the node is set, in metres.
{
	double Size = 1, Thickness = 0.035;
	int Parts = 4;
	double ThinThickness = 0.006, ThinStrength = 0.25;

	Values ToValues() const
	{
		return {{"Size", Size}, {"Thickness", Thickness}, {"Parts", Parts}, {"ThinThickness", ThinThickness},
			{"ThinStrength", ThinStrength}};
	}
	// Along one of the two directions: 2 on a line, 1 on a thin one.
	int LineAt(double place) const
	{
		const auto isOn = [&](double each, double width)
		{ return std::abs(place - each * std::round(place / each)) < width / 2; };
		return isOn(Size, Thickness) ? 2 : isOn(Size / Parts, ThinThickness) ? 1 : 0;
	}
	// How much of a pixel around `middle` is covered, thin lines counting less.
	double In(dvec2 middle, double pixel, int samples = 400) const
	{
		std::array<std::array<double, 3>, 2> counted{};
		for (int axis = 0; axis < 2; axis++)
			for (int i = 0; i < samples; i++)
				counted[size_t(axis)][size_t(LineAt(middle[axis] + ((i + 0.5) / samples - 0.5) * pixel))] +=
					1.0 / samples;
		double sum = 0;
		for (size_t a = 0; a < 3; a++)
			for (size_t b = 0; b < 3; b++)
				sum += counted[0][a] * counted[1][b] *
					   (std::max(a, b) == 2      ? 1
						   : std::max(a, b) == 1 ? ThinStrength
												 : 0);
		return sum;
	}
	double Average() const { return In(dvec2(Size / 2), Size, 20000); }
};

struct GridStage : Stage
{
	explicit GridStage(std::initializer_list<const char*> folders = {})
		: Stage(folders),
		  Maker(Assets)
	{
		Renderer->TakeShadersFrom(Maker);
		Scene->Add<PostProcessing>(
			Scene->Create("Effects"), {.Tone = Tonemapper::None, .Bloom = 0, .Occlusion = 0, .AntiAliasing = false});
		SetSky({.Color = vec3(0)});
	}
	~GridStage() { Renderer.reset(); } // It asks the other one.

	AssetId AddShader(const std::string& name, const ShaderGraph& graph)
	{
		AnyValue content(TypeOf<ShaderGraph>());
		*static_cast<ShaderGraph*>(content.Data()) = graph;
		const Result<AssetId> made = Assets.Create(name + ".shader", content);
		REQUIRE_MESSAGE(made.IsOk(), made.GetError().Describe());
		return *made;
	}
	// Shines as brightly as lines cover it, and shows nothing else.
	Material Lines(const std::string& name, const Values& values, bool followsWorld = false)
	{
		ShaderGraph graph;
		ShaderNode grid = MakeShaderNode(ShaderNodeKind::GridTexture);
		grid.Id = 2;
		for (const Json::Member& value : values)
			grid.Values.Set(value.Name, value.Value);
		grid.Values.Set("Follows", followsWorld ? "World" : "Thing");
		graph.Nodes.push_back(std::move(grid));
		REQUIRE(graph.Connect({2, "Lines", 1, "EmissionColor"}).IsOk());
		graph.Find(1)->Values.Set("EmissionStrength", 1);
		graph.Find(1)->Values.Set("BaseColor", Json::MakeArray({0, 0, 0}));
		return {.IsUnlit = true, .Shader = AddShader(name, graph)};
	}
	// Straight onto a side of a thing, whose axes `turn` turns, so that each pixel is a square of `pixel` metres.
	void LookAtSide(vec3 middle, quat turn, vec3 normal, float pixel)
	{
		Eye.Lens = {.Kind = Projection::Orthographic, .Height = pixel * float(s_Small.y)};
		Eye.Rotation = turn * LookRotation(-normal);
		Eye.Position = middle - Eye.Rotation * vec3(0, 0, -s_Away);
	}
	// Where the middle of a pixel is, on the side.
	vec3 PlaceOf(uint32_t x, uint32_t y, float pixel, uvec2 size) const
	{
		return Eye.Position + Eye.Rotation * vec3((float(x) + 0.5f - float(size.x) / 2) * pixel,
												 (float(size.y) / 2 - float(y) - 0.5f) * pixel, -s_Away);
	}
	Image Drawn(uvec2 size)
	{
		Maker.Finish();
		return Picture(size);
	}

	ShaderMaker Maker;
};

double Linear(uint8_t value)
{
	const double x = value / 255.0;
	return x <= 0.04045 ? x / 12.92 : std::pow((x + 0.055) / 1.055, 2.4);
}

struct Difference // In shares of a pixel.
{
	double Largest = 0, Average = 0;
	size_t Pixels = 0;
};

// `expected`: how much of the pixel around a place in the world is covered, or nothing if that is not to be compared.
Difference Compare(const GridStage& stage, const Image& image, float pixel,
	const std::function<std::optional<double>(vec3 place)>& expected)
{
	Difference difference;
	for (uint32_t y = 0; y < image.Height; y++)
		for (uint32_t x = 0; x < image.Width; x++)
			if (const auto share = expected(stage.PlaceOf(x, y, pixel, {image.Width, image.Height})))
			{
				const double off = std::abs(Linear(image.At(x, y)[0]) - *share);
				difference.Largest = std::max(difference.Largest, off);
				difference.Average += off;
				difference.Pixels++;
			}
	difference.Average /= double(std::max<size_t>(difference.Pixels, 1));
	return difference;
}

} // namespace

TEST_SUITE_BEGIN("Grid");

TEST_CASE("Lines are as wide as they are set, on every side of a block that is scaled and turned")
{
	GridStage stage;
	const Grid grid;
	const vec3 at(3, 2, -5), scale(3.3f, 2.2f, 0.7f);
	const Entity block = stage.Put("Block", "Cube", stage.Lines("Lines", grid.ToValues()), at, vec3(25, 40, 70), scale);
	const quat turn = stage.Scene->TryGet<Transform>(block)->Rotation;
	// A line is 17.5 pixels wide, then 3.5, and at last less than one. There a thin one is a seventh of a pixel, but
	// still six pixels away from the next.
	for (const float pixel : {0.002f, 0.01f, 0.04f})
		for (const vec3 normal :
			{vec3(0, 0, 1), vec3(0, 0, -1), vec3(1, 0, 0), vec3(-1, 0, 0), vec3(0, 1, 0), vec3(0, -1, 0)})
		{
			CAPTURE(pixel);
			CAPTURE(normal.x);
			CAPTURE(normal.y);
			CAPTURE(normal.z);
			// Beside the middle, where two lines cross, by parts of a pixel.
			const vec3 along = vec3(1) - abs(normal);
			stage.LookAtSide(at + turn * (along * vec3(0.0137f, 0.0171f, 0.0093f)), turn, normal, pixel);
			const Difference difference = Compare(stage, stage.Drawn(s_Small), pixel,
				[&](vec3 place) -> std::optional<double>
				{
					const vec3 own = glm::inverse(turn) * (place - at); // In metres along the block's own axes.
					if (glm::any(glm::greaterThan((abs(own) + pixel) * along, scale / 2.0f)))
						return {}; // Beside the block.
					return grid.In(normal.x != 0   ? dvec2(own.z, own.y)
								   : normal.y != 0 ? dvec2(own.x, own.z)
												   : dvec2(own.x, own.y),
						double(pixel));
				});
			CHECK_GT(difference.Pixels, 800);
			CHECK_LT(difference.Average, 0.004);
			CHECK_LT(difference.Largest, 0.03);
		}
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("Squares are a metre wide on whatever a thing was made of")
{
	GridStage stage;
	const Grid grid;
	const Material lines = stage.Lines("Lines", grid.ToValues());
	constexpr float pixel = 0.01f;
	// Of an upright side, `beside` metres from the middle of the thing. Those are counted from there.
	const auto check = [&](const std::string& what, vec3 middle, vec3 normal, float beside)
	{
		CAPTURE(what);
		const vec3 level = glm::normalize(glm::cross(vec3(0, 1, 0), normal));
		stage.LookAtSide(middle + level * (beside + 0.0137f) + vec3(0, 0.0171f, 0), quat(1, 0, 0, 0), normal, pixel);
		const Difference difference =
			Compare(stage, stage.Drawn(s_Small), pixel, [&](vec3 place) -> std::optional<double>
				{ return grid.In(dvec2(dot(place - middle, level), place.y - middle.y), double(pixel)); });
		CHECK_LT(difference.Average, 0.004);
		CHECK_LT(difference.Largest, 0.03);
	};
	stage.Put("Mirrored", "Cube", lines, vec3(0), vec3(0), vec3(-3, 2, 0.5f));
	check("mirrored", vec3(0), vec3(0, 0, 1), 0);
	stage.Put("Flat", "Cube", lines, vec3(20, 0, 0), vec3(0), vec3(2, 2, 0)); // One of its scales is 0.
	check("flat", vec3(20, 0, 0), vec3(0, 0, 1), 0);

	// Its parent is stretched along an axis that is none of its own, and so it is skewed.
	const Entity stretched = stage.Put("Stretched", vec3(40, 0, 0), vec3(0), vec3(3, 1, 1)),
				 skewed = stage.Put("Skewed", "Cube", lines, vec3(0), vec3(0, 45, 0), vec3(2));
	stage.Scene->SetParent(skewed, stretched);
	const vec3 along =
		glm::normalize(vec3(3, 0, -1)); // Of its side, whose own axis went by 45 degrees between the two.
	check("skewed", vec3(40, 0, 0), glm::normalize(glm::cross(along, vec3(0, 1, 0))), 1);

	// So large that it hardly bends from one pixel to the next. It is round all the same: what is flat would be counted
	// along its side from where that is nearest to the middle, which is everywhere here.
	constexpr float radius = 50, close = 0.0004f;
	stage.Put("Tank", "Cylinder", lines, vec3(0, 0, -200), vec3(0), vec3(2 * radius, 10, 2 * radius));
	stage.LookAtSide(vec3(0.0137f, 0.0171f, -200 + radius), quat(1, 0, 0, 0), vec3(0, 0, 1), close);
	const Difference onTank = Compare(stage, stage.Drawn(s_Small), close,
		[&](vec3 place) -> std::optional<double> { return grid.In(dvec2(place.x, place.y), double(close)); });
	CHECK_LT(onTank.Average, 0.004);
	CHECK_LT(onTank.Largest, 0.06); // A line is nearly a hundred pixels wide, and its edge may lie a little beside.
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("Lines that lie on each other are as bright from any distance")
{
	GridStage stage;
	const Entity wall = stage.Put("Wall", "Cube", Material(), vec3(0), vec3(0), vec3(100, 100, 1));
	int count = 0;
	for (const Grid& grid : {Grid{.Thickness = 0.05, .ThinThickness = 0.05, .ThinStrength = 1},
			 Grid{.Thickness = 0.1, .Parts = 2, .ThinThickness = 0.1, .ThinStrength = 1},
			 Grid{.Thickness = 0.3, .Parts = 10, .ThinThickness = 0.03, .ThinStrength = 1},
			 Grid{.Thickness = 0.6, .ThinThickness = 0.1, .ThinStrength = 0.5}})
	{
		CAPTURE(count);
		const std::string name = std::format("Lines{}", count++);
		stage.Scene->TryGet<MeshRenderer>(wall)->Materials = {stage.Add(name, stage.Lines(name, grid.ToValues()))};
		const double average = grid.Average();
		for (const float pixel : {0.0625f, 0.125f, 0.25f, 0.5f}) // Whole squares fit into each of the pictures.
		{
			CAPTURE(pixel);
			stage.LookAtSide(vec3(0.0137f, 0.0171f, 0), quat(1, 0, 0, 0), vec3(0, 0, 1), pixel);
			const Image image = stage.Drawn(s_Small);
			double sum = 0;
			for (uint32_t y = 0; y < s_Small.y; y++)
				for (uint32_t x = 0; x < s_Small.x; x++)
					sum += Linear(image.At(x, y)[0]) / double(s_Small.x * s_Small.y);
			CHECK_LT(std::abs(sum - average), 0.005);
		}
	}
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("A ramp has squares from its foot on, and lines that follow the world stay where they are")
{
	GridStage stage;
	const Grid grid{.Size = 0.5, .Thickness = 0.02, .Parts = 1};
	constexpr float pixel = 0.01f;
	const Material ofWorld = stage.Lines("OfWorld", grid.ToValues(), true),
				   ofThing = stage.Lines("OfThing", grid.ToValues());
	// It leans back by 30 degrees from lying flat, and does not look along any axis.
	const quat turn = FromEulerDegrees(vec3(0, 35, 0)) * FromEulerDegrees(vec3(30, 0, 0));
	const vec3 up = turn * vec3(0, 1, 0), at = up * -0.5f + vec3(0.3f, 0.2f, 0);
	const Entity ramp = stage.Put("Ramp", "Cube", ofWorld, at, vec3(0), vec3(4, 1, 4));
	stage.Scene->TryGet<Transform>(ramp)->Rotation = turn;
	stage.LookAtSide(vec3(0.3f, 0.2f, 0), turn, vec3(0, 1, 0), pixel);
	const Image before = stage.Drawn(s_Small);
	const auto inWorld = [&](vec3 place) -> std::optional<double>
	{
		// Up the ramp each half metre is a quarter of a metre higher.
		const vec3 level = turn * vec3(1, 0, 0);
		return grid.In(dvec2(dot(place, level), place.y / 0.5), double(pixel));
	};
	const Difference onRamp = Compare(stage, before, pixel, inWorld);
	CHECK_LT(onRamp.Average, 0.004);
	CHECK_LT(onRamp.Largest, 0.03);

	// The ramp moves along itself, and the eye stays.
	Transform& place = *stage.Scene->TryGet<Transform>(ramp);
	const vec3 way = turn * vec3(0.21f, 0, 0.13f);
	place.Position += way;
	const Image moved = stage.Drawn(s_Small);
	CHECK(Compare(stage, moved, pixel, inWorld).Largest < 0.03);

	// What follows the thing goes along with it: seen by an eye that moves too it stays the same.
	stage.Scene->TryGet<MeshRenderer>(ramp)->Materials = {stage.Add("OfThing", ofThing)};
	const Image carried = stage.Drawn(s_Small);
	place.Position -= way;
	const Image there = stage.Drawn(s_Small);
	stage.Eye.Position -= way;
	const Image back = stage.Drawn(s_Small);
	int stayed = 0, went = 0;
	for (size_t i = 0; i < back.Pixels.size(); i++)
	{
		stayed = std::max(stayed, std::abs(int(back.Pixels[i]) - int(carried.Pixels[i])));
		went = std::max(went, std::abs(int(there.Pixels[i]) - int(carried.Pixels[i])));
	}
	CHECK_LE(stayed, 3);
	CHECK_GT(went, 100);
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("Far away lines are what they are on average, without a pattern and without flicker")
{
	GridStage stage;
	const Grid grid;
	stage.Put("Floor", "Plane", stage.Lines("Lines", grid.ToValues()), vec3(0), vec3(0), vec3(4000, 1, 4000));
	constexpr uvec2 size{640, 360};
	constexpr float height = 1.7f, fieldOfView = 50;
	const double perPixel = 2 * std::tan(glm::radians(fieldOfView) / 2) / size.y;
	const double average = grid.Average();
	CHECK_LT(std::abs(average - 0.0774), 0.0002); // Two lines of 3.5 % are 0.0688, and the thin ones add the rest.
	std::vector<Image> pictures;
	for (int i = 0; i < 6; i++) // Somebody walks: 11 cm to the side and 7 ahead each time.
	{
		const vec3 from(0.11f * float(i), height, -0.07f * float(i));
		stage.Look(from, from + vec3(0, 0, -1), fieldOfView);
		pictures.push_back(stage.Drawn(size));
	}
	double farthest = 0, jump = 0, wave = 0;
	int farRows = 0, middleRows = 0;
	for (uint32_t y = size.y / 2 + 1; y < size.y; y++)
	{
		const double distance =
			height / ((y + 0.5 - size.y / 2.0) * perPixel); // Straight ahead, where the row meets the floor.
		const double wide = distance * perPixel;            // Of a pixel there, in metres.
		if (distance > 1500)
			continue; // The floor ends.
		if (wide > 0.5)
		{
			farRows++;
			for (const Image& picture : pictures)
				for (uint32_t x = 0; x < size.x; x++)
					farthest = std::max(farthest, std::abs(Linear(picture.At(x, y)[0]) - average));
		}
		else if (wide > 0.2)
		{
			// Lines pass into their average here. What is left of them may go from pixel to pixel by no more than a
			// line is wide, and whole squares together have to be as bright everywhere.
			middleRows++;
			const auto squares = static_cast<uint32_t>(std::lround(std::round(40 * wide) / wide));
			for (size_t i = 0; i < pictures.size(); i++)
			{
				for (uint32_t x = 0; i > 0 && x < size.x; x++)
					jump =
						std::max(jump, std::abs(Linear(pictures[i].At(x, y)[0]) - Linear(pictures[i - 1].At(x, y)[0])));
				for (uint32_t x = 0; x + squares <= size.x; x += squares)
				{
					double sum = 0;
					for (uint32_t k = 0; k < squares; k++)
						sum += Linear(pictures[i].At(x + k, y)[0]) / squares;
					wave = std::max(wave, std::abs(sum - average));
				}
			}
		}
	}
	MESSAGE("far: " << farthest << " in " << farRows << " rows, in between: " << jump << " from picture to picture, "
					<< wave << " between squares, in " << middleRows << " rows");
	CHECK_GT(farRows, 0);
	CHECK_GT(middleRows, 2);
	CHECK_LT(farthest, 0.004);
	CHECK_LT(jump, 0.2); // A line is 0.175 of a pixel wide where this begins.
	CHECK_LT(wave, 0.008);
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("Light that bounces off a grid has the colour that the grid has on average")
{
	GridStage stage;
	if (!stage.Card->Adapter().RayTracing)
	{
		MESSAGE("not tried: this card traces no rays");
		return;
	}
	stage.Look(vec3(0, 1.4f, 4), vec3(0, 1.4f, 0), 34);
	stage.Scene->Add<GlobalIllumination>(
		stage.Put("Light", vec3(0, 1.4f, 0)), {.Size = vec3(6, 4, 6), .Spacing = 0.5f});
	stage.Put("Wall", "Cube", {.Color = vec4(0.8f, 0.8f, 0.8f, 1), .Roughness = 1}, vec3(0, 1.4f, -1), vec3(0),
		vec3(2.4f, 2.4f, 0.2f));
	stage.Scene->Add<PointLight>(
		stage.Put("Lamp", vec3(1.6f, 1.4f, 0.9f)), {.Color = vec3(1), .Intensity = 1.2f, .Range = 100});
	// Beside what is looked at, and not in the picture. Half of it is line, so that either colour alone would be wrong.
	const vec3 ground(0.9f, 0.1f, 0.05f), line(0.05f, 0.1f, 0.9f);
	const Entity side =
		stage.Put("Side", "Cube", Material{.Roughness = 1}, vec3(2.4f, 1.4f, 0), vec3(0), vec3(0.2f, 3, 3));
	const auto show = [&](const AssetId material)
	{
		stage.Scene->TryGet<MeshRenderer>(side)->Materials = {material};
		return stage.Drawn({160, 120});
	};
	const auto off = [](const Image& a, const Image& b)
	{
		int largest = 0;
		for (size_t i = 0; i < a.Pixels.size(); i++)
			largest = std::max(largest, std::abs(int(a.Pixels[i]) - int(b.Pixels[i])));
		return largest;
	};
	// Along the UVs whole squares fit into the metre that rays see, or they do not, or it is only a corner of one. On
	// all sides they lie where the UVs do not say, however large the thing is.
	for (const auto& [each, isAlongUv] : {std::pair(0.5, true), {0.7, true}, {1000.0, true}, {1.0, false}})
	{
		CAPTURE(each);
		const Grid grid{.Size = each, .Thickness = each * 0.3, .Parts = 1};
		ShaderGraph graph;
		ShaderNode node = MakeShaderNode(ShaderNodeKind::GridTexture);
		node.Id = 2;
		for (const Json::Member& value : grid.ToValues())
			node.Values.Set(value.Name, value.Value);
		node.Values.Set("Color", Json::MakeArray({ground.r, ground.g, ground.b}));
		node.Values.Set("LineColor", Json::MakeArray({line.r, line.g, line.b}));
		graph.Nodes.push_back(std::move(node));
		REQUIRE(graph.Connect({2, "Color", 1, "BaseColor"}).IsOk());
		graph.Find(1)->Values.Set("Roughness", 1);
		if (isAlongUv)
		{
			ShaderNode place = MakeShaderNode(ShaderNodeKind::TextureCoordinate);
			place.Id = 3;
			graph.Nodes.push_back(std::move(place));
			REQUIRE(graph.Connect({3, "UV", 2, "Vector"}).IsOk());
		}
		const std::string name = std::format("Grid{}", each * 10);
		const Image lines = show(stage.Add(name, {.Shader = stage.AddShader(name, graph)}));
		const vec3 mixed = glm::mix(ground, line, float(grid.Average()));
		const Image plain = show(stage.Add(name + "Plain", {.Color = vec4(mixed, 1), .Roughness = 1}));
		const Image alone = show(stage.Add(name + "Ground", {.Color = vec4(ground, 1), .Roughness = 1}));
		MESSAGE("away from the average: ", off(lines, plain), ", from the ground alone: ", off(lines, alone));
		CHECK_LE(off(lines, plain), 2);
		CHECK_GT(off(lines, alone), 5);
	}
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("What a grid looks like on things of every kind")
{
	GridStage stage;
	stage.SetSky({.Color = vec3(0.4f, 0.5f, 0.6f)});
	const auto material = [&](const std::string& name, vec3 color, const Values& values, bool isAlongUv = false)
	{
		ShaderGraph graph;
		ShaderNode grid = MakeShaderNode(ShaderNodeKind::GridTexture);
		grid.Id = 2;
		for (const Json::Member& value : values)
			grid.Values.Set(value.Name, value.Value);
		grid.Values.Set("Color", Json::MakeArray({color.r, color.g, color.b}));
		grid.Values.Set("LineColor", Json::MakeArray({color.r * 0.3f, color.g * 0.3f, color.b * 0.3f}));
		graph.Nodes.push_back(std::move(grid));
		REQUIRE(graph.Connect({2, "Color", 1, "BaseColor"}).IsOk());
		graph.Find(1)->Values.Set("Roughness", 0.7f);
		if (isAlongUv)
		{
			ShaderNode place = MakeShaderNode(ShaderNodeKind::TextureCoordinate);
			place.Id = 3;
			graph.Nodes.push_back(std::move(place));
			REQUIRE(graph.Connect({3, "UV", 2, "Vector"}).IsOk());
		}
		return Material{.Shader = stage.AddShader(name, graph)};
	};
	const Values usual = Grid().ToValues();
	stage.Put("Floor", "Plane", material("Floor", vec3(0.45f), usual), vec3(0), vec3(0), vec3(300, 1, 300));
	const Material red = material("Red", vec3(0.7f, 0.12f, 0.08f), usual),
				   green = material("Green", vec3(0.1f, 0.5f, 0.2f), usual),
				   blue = material("Blue", vec3(0.1f, 0.25f, 0.7f), usual);
	// Long, turned about one axis and about all, a ramp, and round things.
	stage.Put("Long", "Cube", red, vec3(-3, 0.75f, -1), vec3(0, 25, 0), vec3(3, 1.5f, 0.5f));
	stage.Put("Askew", "Cube", red, vec3(0.2f, 1.2f, -2), vec3(30, 20, 40), vec3(1.5f));
	stage.Put("Ramp", "Cube", green, vec3(3.2f, 0.3f, -1), vec3(20, -30, 0), vec3(2, 0.4f, 4));
	stage.Put("Ball", "Sphere", blue, vec3(-1.6f, 0.75f, 1.2f), vec3(0), vec3(1.5f));
	stage.Put("Pillar", "Cylinder", blue, vec3(0.4f, 0.8f, 1), vec3(0), vec3(0.8f, 1.6f, 0.8f));
	// Without thin lines; and along the UVs, where a side is one metre whatever its size.
	stage.Put("Coarse", "Cube",
		material("Coarse", vec3(0.7f, 0.6f, 0.1f), {{"Size", 0.5f}, {"Thickness", 0.06f}, {"Parts", 1}}),
		vec3(1.8f, 0.5f, 1.4f), vec3(0, 40, 0));
	stage.Put("Along UV", "Cube", material("AlongUv", vec3(0.6f, 0.6f, 0.6f), {{"Size", 0.25f}, {"Parts", 1}}, true),
		vec3(-3.4f, 0.5f, 1.6f), vec3(0, 20, 0), vec3(1.4f, 1, 0.7f));
	stage.Scene->Add<DirectionalLight>(stage.Put("Sun", vec3(0), vec3(-50, 40, 0)));
	stage.Look(vec3(0.6f, 2.4f, 6.5f), vec3(0, 0.7f, 0), 50);
	CHECK_EQ(CheckAgainstReference("Grid", stage.Drawn({960, 540}), stage.WithTextures()), "");
	CHECK_EQ(stage.Errors(), 0);
}

TEST_SUITE_END();
