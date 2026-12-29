#include "Engine/ShaderGraph/ShaderNodes.h"

#include "Engine/Core/Text.h"

#include <algorithm>
#include <cassert>
#include <cctype>
#include <cmath>
#include <format>
#include <utility>

namespace Engine
{

namespace
{

using Look = ShaderSocket::FieldLook;
using Source = ShaderSocket::Source;
constexpr vec3 s_Black(0), s_White(1), s_Half(0.5f), s_Light(0.6f);

// "Base Color" is called BaseColor in files and commands.
std::string NameOfTitle(std::string_view title)
{
	std::string name;
	bool isFirst = true;
	for (const char c : title)
	{
		const auto letter = static_cast<unsigned char>(c);
		if (std::isalnum(letter))
			name += isFirst ? static_cast<char>(std::toupper(letter)) : c;
		isFirst = !std::isalnum(letter);
	}
	return name;
}

ShaderSocket Socket(const char* title, ShaderSort sort, Look field, vec3 standard, const char* note = "")
{
	ShaderSocket socket;
	socket.Title = title;
	socket.Name = NameOfTitle(title);
	socket.Sort = sort;
	socket.Field = field;
	socket.Standard = standard;
	socket.Note = note;
	return socket;
}

ShaderSocket Number(
	const char* title, float standard, double min = 0, double max = 0, double step = 0.01, const char* unit = "")
{
	ShaderSocket socket = Socket(title, ShaderSort::Value, Look::Number, vec3(standard, 0, 0));
	socket.Min = min;
	socket.Max = max;
	socket.Step = step;
	socket.Unit = unit;
	return socket;
}

ShaderSocket Share(const char* title, float standard, const char* note = "")
{
	ShaderSocket socket = Socket(title, ShaderSort::Value, Look::Share, vec3(standard, 0, 0), note);
	socket.Max = 1;
	socket.Step = 0.005;
	return socket;
}

ShaderSocket Color(const char* title, vec3 standard, const char* note = "")
{
	return Socket(title, ShaderSort::Color, Look::Color, standard, note);
}

ShaderSocket Vector(const char* title, vec3 standard, double step = 0.01, const char* unit = "")
{
	ShaderSocket socket = Socket(title, ShaderSort::Vector, Look::Vector, standard);
	socket.Step = step;
	socket.Unit = unit;
	return socket;
}

ShaderSocket Along(const char* title, Source otherwise)
{
	ShaderSocket socket = Socket(title, ShaderSort::Vector, Look::None, vec3(0));
	socket.Otherwise = otherwise;
	return socket;
}

ShaderSocket Gives(const char* title, ShaderSort sort, const char* note = "")
{
	return Socket(title, sort, Look::None, vec3(0), note);
}

ShaderSocket Metres(const char* title, float standard, double min, double max, const char* note)
{
	ShaderSocket socket = Number(title, standard, min, max, 0.001, "m");
	socket.Note = note;
	return socket;
}

ShaderSocket InGroup(uint8_t group, ShaderSocket socket)
{
	socket.Group = group;
	return socket;
}

ShaderSocket WithoutPin(ShaderSocket socket)
{
	socket.HasPin = false;
	return socket;
}

ShaderChoice Choice(const char* title, std::vector<std::string> titles, uint8_t group = 0)
{
	ShaderChoice choice{title, NameOfTitle(title), std::move(titles), {}, group};
	for (const std::string& one : choice.Titles)
		choice.Names.push_back(NameOfTitle(one));
	return choice;
}

ShaderSwitch Switch(const char* title, bool standard = false)
{
	return {title, NameOfTitle(title), standard};
}

std::vector<ShaderNodeInfo> MakeInfos()
{
	using K = ShaderNodeKind;
	using F = ShaderFamily;
	constexpr ShaderSort value = ShaderSort::Value, vector = ShaderSort::Vector, color = ShaderSort::Color;
	const ShaderSocket alongUv = Along("Vector", Source::Uv);
	std::vector<ShaderNodeInfo> all;
	const auto add = [&](ShaderNodeInfo info) { all.push_back(std::move(info)); };

	add({.Kind = K::Output,
		.Title = "Material Output",
		.Family = F::Output,
		.Note = "The look of the surface. Transparency, cutouts and two-sided rendering are set in the material itself",
		.Width = 226,
		.Inputs = {Color("Base Color", s_Light), Share("Metallic", 0),
			Share("Roughness", 0.5f, "0: smooth like a mirror; 1: matte"),
			Share("Alpha", 1, "Used if the material's Mode is Cutout or Transparent"),
			InGroup(1, Along("Normal", Source::Surface)),
			InGroup(1, Share("Ambient Occlusion", 1, "How much of the surrounding light reaches it")),
			InGroup(2, Color("Emission Color", s_White)), InGroup(2, Number("Emission Strength", 0, 0, 1000))},
		.Groups = {"Normal and Occlusion", "Emission"}});

	add({.Kind = K::TextureCoordinate,
		.Title = "Texture Coordinate",
		.Family = F::Input,
		.Note = "Coordinates of a point on the object or in the world",
		.Outputs = {Gives("UV", vector, "With the material's Tiling, Offset and Rotation"), Gives("Second UV", vector),
			Gives("Object", vector, "In meters, in the mesh's local space"),
			Gives("World", vector, "In meters, in the scene")}});
	add({.Kind = K::VertexColor,
		.Title = "Vertex Color",
		.Family = F::Input,
		.Note = "The colors painted on the mesh's vertices, white if there are none. For a particle also its own color",
		.Width = 150,
		.Outputs = {Gives("Color", color), Gives("Alpha", value)}});
	add({.Kind = K::Geometry,
		.Title = "Geometry",
		.Family = F::Input,
		.Note = "All values are in world space",
		.Width = 150,
		.Outputs = {Gives("Position", vector), Gives("Normal", vector), Gives("Tangent", vector),
			Gives("To Eye", vector), Gives("Backfacing", value, "1 on the back of a face")}});
	add({.Kind = K::Fresnel,
		.Title = "Fresnel",
		.Family = F::Input,
		.Note = "Stronger at grazing angles",
		.Width = 150,
		.Inputs = {Number("IOR", 1.45f, 1, 4), Along("Normal", Source::Surface)},
		.Outputs = {Gives("Factor", value)}});
	add({.Kind = K::Time,
		.Title = "Time",
		.Family = F::Input,
		.Note = "In a game, the game time: it stops while the game is paused",
		.Width = 150,
		.Inputs = {Number("Speed", 1)},
		.Outputs = {Gives("Seconds", value), Gives("Sine", value, "-1 to 1 and back"),
			Gives("Fraction", value, "0 to 1, repeating")}});
	add({.Kind = K::CameraData,
		.Title = "Camera Data",
		.Family = F::Input,
		.Width = 160,
		.Outputs = {
			Gives("View Vector", vector, "From the eye to the surface"), Gives("View Distance", value, "In meters")}});
	add({.Kind = K::ObjectInfo,
		.Title = "Object Info",
		.Family = F::Input,
		.Width = 150,
		.Outputs = {Gives("Location", vector), Gives("Random", value, "0 to 1, different for each object position")}});
	add({.Kind = K::MaterialValues,
		.Title = "Material Values",
		.Family = F::Input,
		.Note = "The values set in the material itself, so that several materials can share these nodes and still look "
				"different",
		.Width = 160,
		.Outputs = {Gives("Color", color), Gives("Alpha", value), Gives("Metallic", value), Gives("Roughness", value),
			Gives("Emission", color, "Multiplied by its strength")}});
	add({.Kind = K::Value,
		.Title = "Value",
		.Family = F::Input,
		.Width = 150,
		.Inputs = {WithoutPin(Number("Value", 0.5f))},
		.Outputs = {Gives("Value", value)}});
	add({.Kind = K::Color,
		.Title = "Color",
		.Family = F::Input,
		.Width = 170,
		.Inputs = {WithoutPin(Color("Color", s_Half))},
		.Outputs = {Gives("Color", color)}});
	add({.Kind = K::Vector,
		.Title = "Vector",
		.Family = F::Input,
		.Width = 200,
		.Inputs = {WithoutPin(Vector("Vector", s_Black))},
		.Outputs = {Gives("Vector", vector)}});

	add({.Kind = K::ImageTexture,
		.Title = "Image Texture",
		.Family = F::Texture,
		.Note = "An image from the project. Filtering and repetition are set in the asset itself",
		.Width = 196,
		.Inputs = {alongUv},
		.Outputs = {Gives("Color", color), Gives("Alpha", value)},
		.Choices = {Choice("Source", {"Image", "Color Texture", "Metal Rough Texture", "Normal Texture",
										 "Occlusion Texture", "Emission Texture", "Detail Texture", "Detail Mask"}),
			Choice("Meaning", {"Color", "Data"})},
		.HasImage = true});
	add({.Kind = K::NoiseTexture,
		.Title = "Noise Texture",
		.Family = F::Texture,
		.Inputs = {alongUv, Number("Scale", 5, 0, 0, 0.1), Number("Detail", 2, 0, 8, 0.1), Share("Roughness", 0.5f),
			Number("Distortion", 0)},
		.Outputs = {Gives("Factor", value), Gives("Color", color)}});
	add({.Kind = K::VoronoiTexture,
		.Title = "Voronoi Texture",
		.Family = F::Texture,
		.Inputs = {alongUv, Number("Scale", 5, 0, 0, 0.1), Share("Randomness", 1)},
		.Outputs = {Gives("Distance", value), Gives("Color", color, "A random value for each cell")},
		.Choices = {Choice("Feature", {"Cells", "Edges"}), Choice("Space", {"Flat", "Solid"})}});
	add({.Kind = K::CheckerTexture,
		.Title = "Checker Texture",
		.Family = F::Texture,
		.Inputs = {alongUv, Color("Color 1", s_Light), Color("Color 2", vec3(0.03f)), Number("Scale", 5, 0, 0, 0.1)},
		.Outputs = {Gives("Color", color), Gives("Factor", value)}});
	ShaderSocket parts = Number("Parts", 4, 1, 100, 1);
	parts.Title = "Subdivisions";
	parts.Note = "How many parts the thin lines divide each square into, along each side. 1: no thin lines";
	ShaderChoice follows = Choice("Follows", {"Thing", "World"});
	follows.Title = "Space";
	follows.Titles = {"Object", "World"};
	add({.Kind = K::GridTexture,
		.Title = "Grid Texture",
		.Family = F::Texture,
		.Note =
			"Lines of a set width that are sharp up close and do not flicker far away. Without a wire to Vector they "
			"are on every side of an object in real meters, no matter how it is rotated or scaled",
		.Width = 200,
		.Inputs = {Along("Vector", Source::Sides), Color("Color", s_Light), Color("Line Color", vec3(0.2f)),
			Metres("Size", 1, 0.001, 1000, "The size of a square"),
			Metres("Thickness", 0.035f, 0, 1000, "The width of the lines"), InGroup(1, std::move(parts)),
			InGroup(1, Metres("Thin Thickness", 0.015f, 0, 1000, "The width of the thin lines")),
			InGroup(1, Share("Thin Strength", 0.7f, "How much of the line color the thin lines have"))},
		.Outputs = {Gives("Color", color), Gives("Lines", value, "1 on a line, 0 between the lines")},
		.Choices = {std::move(follows)},
		.Groups = {"Thin Lines"}});
	add({.Kind = K::GradientTexture,
		.Title = "Gradient Texture",
		.Family = F::Texture,
		.Inputs = {alongUv},
		.Outputs = {Gives("Factor", value)},
		.Choices = {Choice("Shape", {"Linear", "Quadratic", "Eased", "Diagonal", "Radial", "Spherical"})}});
	add({.Kind = K::WaveTexture,
		.Title = "Wave Texture",
		.Family = F::Texture,
		.Inputs = {alongUv, Number("Scale", 5, 0, 0, 0.1), Number("Distortion", 0), Number("Phase", 0)},
		.Outputs = {Gives("Factor", value)},
		.Choices = {Choice("Shape", {"Bands", "Rings"}), Choice("Profile", {"Sine", "Saw", "Triangle"})}});

	add({.Kind = K::Mix,
		.Title = "Mix",
		.Family = F::Color,
		.Inputs = {Share("Factor", 0.5f), Color("A", s_Half), Color("B", s_Half)},
		.Outputs = {Gives("Color", color)},
		.Choices = {Choice(
			"Blend", {"Mix", "Multiply", "Add", "Subtract", "Soft Light", "Screen", "Overlay", "Darken", "Lighten",
						 "Color Dodge", "Color Burn", "Difference", "Divide", "Multiply 2x"})},
		.Switches = {Switch("Clamp"), Switch("As on Screen")}});
	add({.Kind = K::HueSaturation,
		.Title = "Hue and Saturation",
		.Family = F::Color,
		.Width = 186,
		.Inputs = {Share("Hue", 0.5f, "0.5 leaves it unchanged"), Number("Saturation", 1, 0, 2),
			Number("Brightness", 1, 0, 2), Share("Factor", 1), Color("Color", s_Light)},
		.Outputs = {Gives("Color", color)}});
	add({.Kind = K::BrightnessContrast,
		.Title = "Brightness and Contrast",
		.Family = F::Color,
		.Width = 196,
		.Inputs = {Color("Color", s_Light), Number("Brightness", 0), Number("Contrast", 0)},
		.Outputs = {Gives("Color", color)}});
	add({.Kind = K::Invert,
		.Title = "Invert Color",
		.Family = F::Color,
		.Width = 160,
		.Inputs = {Share("Factor", 1), Color("Color", s_Black)},
		.Outputs = {Gives("Color", color)}});
	add({.Kind = K::Gamma,
		.Title = "Gamma",
		.Family = F::Color,
		.Width = 150,
		.Inputs = {Color("Color", s_White), Number("Gamma", 1, 0.001, 10)},
		.Outputs = {Gives("Color", color)}});
	add({.Kind = K::ColorRamp,
		.Title = "Color Ramp",
		.Family = F::Color,
		.Width = 236,
		.Inputs = {Share("Factor", 0.5f)},
		.Outputs = {Gives("Color", color), Gives("Alpha", value)},
		.Choices = {Choice("Between", {"Linear", "Eased", "Constant"})},
		.HasStops = true});
	add({.Kind = K::ToGray,
		.Title = "Color to Gray",
		.Family = F::Color,
		.Width = 140,
		.Inputs = {Color("Color", s_Half)},
		.Outputs = {Gives("Value", value)}});
	add({.Kind = K::CombineColor,
		.Title = "Combine Color",
		.Family = F::Color,
		.Width = 150,
		.Inputs = {Share("Red", 0), Share("Green", 0), Share("Blue", 0)},
		.Outputs = {Gives("Color", color)}});
	add({.Kind = K::SeparateColor,
		.Title = "Separate Color",
		.Family = F::Color,
		.Width = 150,
		.Inputs = {Color("Color", s_Light)},
		.Outputs = {Gives("Red", value), Gives("Green", value), Gives("Blue", value)}});

	add({.Kind = K::NormalMap,
		.Title = "Normal Map",
		.Family = F::Vector,
		.Note = "Bumps from a normal map whose green channel points up",
		.Width = 196,
		.Inputs = {Number("Strength", 1, 0, 10), alongUv},
		.Outputs = {Gives("Normal", vector)},
		.Choices = {Choice("Source", {"Image", "Normal Texture"})},
		.Switches = {Switch("Flip Green")},
		.HasImage = true});
	add({.Kind = K::Bump,
		.Title = "Bump",
		.Family = F::Vector,
		.Note = "Bumps from a height value",
		.Inputs = {Share("Strength", 1), Number("Distance", 0.02f, 0, 10, 0.001, "m"), Number("Height", 0.5f),
			Along("Normal", Source::Surface)},
		.Outputs = {Gives("Normal", vector)},
		.Switches = {Switch("Invert")}});
	add({.Kind = K::Mapping,
		.Title = "Mapping",
		.Family = F::Vector,
		.Note = "Scales, then rotates around X, Y and Z, then moves",
		.Width = 200,
		.Inputs = {alongUv, Vector("Location", s_Black), Vector("Rotation", s_Black, 1, "\xC2\xB0"),
			Vector("Scale", s_White)},
		.Outputs = {Gives("Vector", vector)}});
	add({.Kind = K::Scroll,
		.Title = "Scroll",
		.Family = F::Vector,
		.Note = "Moves over time: water, smoke, signs",
		.Width = 200,
		.Inputs = {alongUv, Vector("Speed", vec3(0.1f, 0, 0))},
		.Outputs = {Gives("Vector", vector)}});
	add({.Kind = K::VectorMath,
		.Title = "Vector Math",
		.Family = F::Vector,
		.Width = 200,
		.Inputs = {Vector("A", s_Black), Vector("B", s_Black), Number("Scale", 1)},
		.Outputs = {Gives("Vector", vector), Gives("Value", value)},
		.Choices = {Choice("Operation",
			{"Add", "Subtract", "Multiply", "Divide", "Scale", "Cross Product", "Dot Product", "Distance", "Length",
				"Normalize", "Reflect", "Absolute", "Minimum", "Maximum", "Fraction", "Floor", "Sine"})}});
	add({.Kind = K::CombineXyz,
		.Title = "Combine XYZ",
		.Family = F::Vector,
		.Width = 150,
		.Inputs = {Number("X", 0), Number("Y", 0), Number("Z", 0)},
		.Outputs = {Gives("Vector", vector)}});
	add({.Kind = K::SeparateXyz,
		.Title = "Separate XYZ",
		.Family = F::Vector,
		.Width = 150,
		.Inputs = {alongUv},
		.Outputs = {Gives("X", value), Gives("Y", value), Gives("Z", value)}});

	add({.Kind = K::Math,
		.Title = "Math",
		.Family = F::Math,
		.Width = 160,
		.Inputs = {Number("A", 0.5f), Number("B", 0.5f), Number("C", 0.5f)},
		.Outputs = {Gives("Value", value)},
		.Choices = {Choice(
			"Operation", {"Add", "Subtract", "Multiply", "Divide", "Multiply Add", "Power", "Square Root", "Absolute",
							 "Minimum", "Maximum", "Less Than", "Greater Than", "One Minus", "Round", "Floor",
							 "Ceiling", "Fraction", "Modulo", "Sine", "Cosine", "Smooth Step"})},
		.Switches = {Switch("Clamp")}});
	add({.Kind = K::MapRange,
		.Title = "Map Range",
		.Family = F::Math,
		.Width = 160,
		.Inputs = {Number("Value", 1), Number("From Min", 0), Number("From Max", 1), Number("To Min", 0),
			Number("To Max", 1)},
		.Outputs = {Gives("Value", value)},
		.Switches = {Switch("Clamp", true)}});
	add({.Kind = K::Clamp,
		.Title = "Clamp",
		.Family = F::Math,
		.Width = 150,
		.Inputs = {Number("Value", 1), Number("Min", 0), Number("Max", 1)},
		.Outputs = {Gives("Value", value)}});
	add({.Kind = K::Expression,
		.Title = "Expression",
		.Family = F::Math,
		.Note = "Your own HLSL that returns a float3 from a, b and c, as in a * sin(b.x), or several lines that end "
				"with return. at.World, at.Uv and the rest of ShaderPoint are available as well",
		.Width = 236,
		.Inputs = {Vector("A", s_Black), Vector("B", s_Black), Vector("C", s_Black)},
		.Outputs = {Gives("Vector", vector), Gives("Value", value, "The X of the result")},
		.HasCode = true});
	return all;
}

std::optional<size_t> FindSocket(const std::vector<ShaderSocket>& sockets, std::string_view name)
{
	const auto found = std::ranges::find(sockets, name, &ShaderSocket::Name);
	return found == sockets.end() ? std::nullopt : std::optional<size_t>(found - sockets.begin());
}

bool IsFinite(const Json& value)
{
	return value.IsNumber() && std::isfinite(static_cast<float>(value.AsReal()));
}

} // namespace

const char* TitleOf(ShaderFamily family)
{
	constexpr const char* titles[] = {"Output", "Input", "Texture", "Color", "Vector", "Math"};
	return titles[static_cast<size_t>(family)];
}

const ShaderNodeInfo& InfoOf(ShaderNodeKind kind)
{
	static const std::vector<ShaderNodeInfo> s_All = MakeInfos(); // In the order of the kinds; a test looks after that.
	return s_All[static_cast<size_t>(kind)];
}

const char* NameOf(ShaderNodeKind kind)
{
	return TypeOf<ShaderNodeKind>().Values[static_cast<size_t>(kind)].Name.c_str();
}

std::string_view TitleOf(const ShaderNode& node)
{
	return node.Label.empty() ? std::string_view(InfoOf(node.Kind).Title) : std::string_view(node.Label);
}

std::optional<size_t> ShaderNodeInfo::FindInput(std::string_view name) const
{
	return FindSocket(Inputs, name);
}

std::optional<size_t> ShaderNodeInfo::FindOutput(std::string_view name) const
{
	return FindSocket(Outputs, name);
}

vec3 InputOf(const ShaderNode& node, size_t input)
{
	const ShaderSocket& socket = InfoOf(node.Kind).Inputs[input];
	const Json* value = node.Values.Find(socket.Name);
	if (!value)
		return socket.Standard;
	if (value->IsNumber())
		return vec3(static_cast<float>(value->AsReal()), 0, 0);
	const Json::Array& parts = value->AsArray();
	return vec3(parts[0].AsReal(), parts[1].AsReal(), parts[2].AsReal());
}

const std::string& ChosenOf(const ShaderNode& node, size_t choice)
{
	const ShaderChoice& about = InfoOf(node.Kind).Choices[choice];
	const Json* value = node.Values.Find(about.Name);
	return value ? value->AsString() : about.Names.front();
}

bool IsSwitchedOn(const ShaderNode& node, size_t which)
{
	const ShaderSwitch& about = InfoOf(node.Kind).Switches[which];
	const Json* value = node.Values.Find(about.Name);
	return value ? value->AsBool() : about.Standard;
}

Json ValueToJson(const ShaderSocket& socket, vec3 value)
{
	if (socket.Sort == ShaderSort::Value)
		return value.x;
	return Json::MakeArray({value.x, value.y, value.z});
}

Result<void> CheckShaderValue(const ShaderNode& node, const std::string& name, const Json& value)
{
	const ShaderNodeInfo& info = InfoOf(node.Kind);
	const auto wrong = [&](const std::string& valid)
	{
		return Error{
			std::format("{} of {} has to be {}, not {}", name, NameOf(node.Kind), valid, value.DescribeValue())};
	};
	if (const std::optional<size_t> input = info.FindInput(name); input && info.Inputs[*input].Field != Look::None)
	{
		const ShaderSocket& socket = info.Inputs[*input];
		const bool isNumber = socket.Sort == ShaderSort::Value;
		if (isNumber && socket.HasLimits() &&
			(!IsFinite(value) || value.AsReal() < socket.Min || value.AsReal() > socket.Max))
			return wrong(std::format("a number from {} to {}", socket.Min, socket.Max));
		if (isNumber && !IsFinite(value))
			return wrong("a number");
		if (!isNumber &&
			!(value.IsArray() && value.AsArray().size() == 3 && std::ranges::all_of(value.AsArray(), IsFinite)))
			return wrong(socket.Sort == ShaderSort::Color ? "three numbers: linear red, green and blue"
														  : "three numbers: X, Y and Z");
		if (socket.Sort == ShaderSort::Color &&
			std::ranges::any_of(value.AsArray(), [](const Json& part) { return part.AsReal() < 0; }))
			return wrong("three numbers of at least 0");
		return {};
	}
	if (const auto choice = std::ranges::find(info.Choices, name, &ShaderChoice::Name); choice != info.Choices.end())
	{
		if (!value.IsString() || std::ranges::find(choice->Names, value.AsString()) == choice->Names.end())
			return wrong("one of " + JoinWords(choice->Names, "or"));
		return {};
	}
	if (std::ranges::find(info.Switches, name, &ShaderSwitch::Name) != info.Switches.end())
	{
		if (!value.IsBool())
			return wrong("true or false");
		return {};
	}
	std::vector<std::string> known;
	for (const ShaderSocket& socket : info.Inputs)
		if (socket.Field != Look::None)
			known.push_back(socket.Name);
	for (const ShaderChoice& choice : info.Choices)
		known.push_back(choice.Name);
	for (const ShaderSwitch& one : info.Switches)
		known.push_back(one.Name);
	if (known.empty())
		return Error{std::format("{} has no settings, so there is no '{}'", NameOf(node.Kind), name)};
	return Error{std::format("{} has no setting '{}'.{} Its settings are {}", NameOf(node.Kind), name,
		Suggest(name, known), JoinWords(known))};
}

bool UsesInput(const ShaderNode& node, size_t input)
{
	const auto isOneOf = [&](std::initializer_list<std::string_view> names)
	{ return std::ranges::find(names, ChosenOf(node, 0)) != names.end(); };
	if (node.Kind == ShaderNodeKind::Math)
	{
		if (input == 1)
			return !isOneOf(
				{"SquareRoot", "Absolute", "OneMinus", "Round", "Floor", "Ceiling", "Fraction", "Sine", "Cosine"});
		if (input == 2)
			return isOneOf({"MultiplyAdd", "SmoothStep"});
	}
	if (node.Kind == ShaderNodeKind::VectorMath)
	{
		if (input == 1)
			return !isOneOf({"Scale", "Length", "Normalize", "Absolute", "Fraction", "Floor", "Sine"});
		if (input == 2)
			return isOneOf({"Scale"});
	}
	return true;
}

bool UsesChoice(const ShaderNode& node, size_t choice)
{
	// What the numbers of a material's texture mean is known.
	return InfoOf(node.Kind).Choices[choice].Name != "Meaning" || !MaterialTextureOf(node);
}

std::optional<MaterialTexture> MaterialTextureOf(const ShaderNode& node)
{
	const ShaderNodeInfo& info = InfoOf(node.Kind);
	if (!info.HasImage)
		return {};
	// In the order of the enum, but for the first.
	static const std::vector<std::string>& all = InfoOf(ShaderNodeKind::ImageTexture).Choices[0].Names;
	const auto found = std::ranges::find(all, ChosenOf(node, 0));
	if (found == all.begin() || found == all.end())
		return {};
	return static_cast<MaterialTexture>(found - all.begin() - 1);
}

std::optional<size_t> FittingSocket(std::span<const ShaderSocket> sockets, ShaderSort sort)
{
	std::optional<size_t> best;
	for (size_t i = 0; i < sockets.size(); i++)
	{
		if (!sockets[i].HasPin)
			continue;
		if (sockets[i].Sort == sort)
			return i;
		if (!best)
			best = i;
	}
	return best;
}

std::optional<size_t> InputInstead(const ShaderGraph& graph, const ShaderNode& node, size_t output)
{
	const ShaderNodeInfo& info = InfoOf(node.Kind);
	if (node.Kind == ShaderNodeKind::NormalMap) // Where on the picture is no normal.
		return {};
	if (node.Kind == ShaderNodeKind::Bump) // The normal it began with, not one of its numbers.
		return info.FindInput("Normal");
	std::optional<size_t> best;
	const auto isWired = [&](size_t input) { return graph.WireInto(node.Id, info.Inputs[input].Name) != nullptr; };
	for (size_t i = 0; i < info.Inputs.size(); i++)
		if (UsesInput(node, i) && info.Inputs[i].Sort == info.Outputs[output].Sort &&
			(!best || (isWired(i) && !isWired(*best))))
			best = i;
	return best;
}

} // namespace Engine
