#include "Engine/Animation/GraphNodes.h"

#include "Engine/Core/Text.h"
#include "Engine/Reflect/Value.h"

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

std::string WithoutSpaces(const std::string& text) // "After the Last" becomes "AfterTheLast".
{
	std::string out;
	for (size_t i = 0; i < text.size(); i++)
		if (text[i] != ' ')
			out += i > 0 && text[i - 1] == ' ' ? static_cast<char>(std::toupper(static_cast<unsigned char>(text[i])))
											   : text[i];
	return out;
}

GraphSocket Pose(const char* title, const char* note = "")
{
	GraphSocket socket;
	socket.Title = title;
	socket.Name = WithoutSpaces(title);
	socket.Note = note;
	return socket;
}

struct Range
{
	double Min = 0, Max = 0, Step = 0.01;
	const char* Unit = "";
};

GraphSocket Number(const char* title, float standard, const char* note, const Range& range = {})
{
	GraphSocket socket = Pose(title, note);
	socket.Sort = GraphSort::Number;
	socket.Standard = standard;
	socket.Min = range.Min;
	socket.Max = range.Max;
	socket.Step = range.Step;
	socket.Unit = range.Unit;
	return socket;
}

GraphSocket Fixed(GraphSocket socket)
{
	socket.HasPin = false;
	return socket;
}

GraphSocket OnOff(const char* title, const char* note)
{
	GraphSocket socket = Pose(title, note);
	socket.Sort = GraphSort::Switch;
	return socket;
}

GraphSocket Three(const char* title, const char* note)
{
	GraphSocket socket = Pose(title, note);
	socket.Sort = GraphSort::Vec3;
	return socket;
}

GraphSocket Turn(const char* title, const char* note)
{
	GraphSocket socket = Pose(title, note);
	socket.Sort = GraphSort::Quat;
	return socket;
}

GraphChoice Choice(const char* title, std::vector<std::string> titles, const char* note)
{
	GraphChoice choice{title, WithoutSpaces(title), std::move(titles), {}, note};
	for (const std::string& one : choice.Titles)
		choice.Names.push_back(WithoutSpaces(one));
	return choice;
}

std::vector<GraphNodeInfo> MakeInfos()
{
	using K = GraphNodeKind;
	using F = GraphFamily;
	constexpr Range fade{0, 60, 0.01, "s"}, speed{-100, 100, 0.01, "x"};
	const GraphChoice phase = Choice("Phase", {"Synced", "Free"},
		"Synced: the blended clips go through their cycles together, so that the feet stay in step, and the cycle has "
		"the blended length. Free: each clip keeps its own timing");
	std::vector<GraphNodeInfo> all;
	const auto add = [&](GraphNodeInfo info) { all.push_back(std::move(info)); };

	add({.Kind = K::Output,
		.Title = "Output Pose",
		.Family = F::Output,
		.Note = "The final pose of the character. Every graph and every state has exactly one",
		.Width = 150,
		.Inputs = {Pose("Pose")},
		.Gives = false});
	add({.Kind = K::Clip,
		.Title = "Clip",
		.Family = F::Pose,
		.Note = "Plays an animation. It restarts whenever it becomes visible again",
		.Width = 210,
		.Inputs = {Number("Speed", 1, "1: the original speed. Negative: backwards", speed),
			Fixed(Number("Offset", 0, "The start position, as a share of its length", {0, 1, 0.005}))},
		.Choices = {Choice("Play", {"Loop", "Once"}, "Loop: repeats. Once: holds the last pose")}});
	add({.Kind = K::Blend1D,
		.Title = "Blend 1D",
		.Family = F::Blend,
		.Note = "Blends between poses along a line, by a number: from standing to walking to running by speed. Its "
				"inputs are called 1, 2, ..., and Points sets where on the line each is played alone",
		.Width = 230,
		.Inputs = {Number("Position", 0, "The position on the line")},
		.Choices = {phase},
		.HasPoints = true});
	add({.Kind = K::Blend2D,
		.Title = "Blend 2D",
		.Family = F::Blend,
		.Note = "Blends between poses on a plane, by two numbers: walking in all directions by the sideways and "
				"forward speed. Its inputs are called 1, 2, ..., and Points sets where each is played alone",
		.Width = 230,
		.Inputs = {Number("X", 0, "The horizontal position on the plane"),
			Number("Y", 0, "The vertical position on the plane")},
		.Choices = {phase},
		.HasPoints = true});
	add({.Kind = K::MaskedBlend,
		.Title = "Masked Blend",
		.Family = F::Blend,
		.Note = "Plays another pose on a part of the body: aiming arms while the legs run. Its Mask names the joints "
				"that Over affects, each with everything below it",
		.Width = 230,
		.Inputs = {Pose("Pose", "The pose of the rest of the body"), Pose("Over", "The pose of the joints in the mask"),
			Number(
				"Weight", 1, "How strongly Over is blended in. 0: it has no effect, and it is paused", {0, 1, 0.005})},
		.Choices = {Choice("Direction", {"Of Body", "Of Over"},
			"Of Body: the joints of the mask rotate with their parent. Of Over: they keep their direction from Over, "
			"so that a weapon keeps aiming while the hips rotate under it")},
		.HasMask = true});
	add({.Kind = K::StateMachine,
		.Title = "State Machine",
		.Family = F::Pose,
		.Note = "Is in one of its states and changes to another when the condition of a transition is true. Each state "
				"has its own nodes",
		.Width = 200});
	add({.Kind = K::Switch,
		.Title = "Switch",
		.Family = F::Blend,
		.Note = "Plays one pose while a switch is off and another while it is on",
		.Inputs = {Pose("Off"), Pose("On"), OnOff("Switch", "On: the second pose"),
			Fixed(Number("Fade", 0.2f, "The duration of the blend", fade))}});
	add({.Kind = K::OneShot,
		.Title = "One Shot",
		.Family = F::Blend,
		.Note = "Plays a pose once when a trigger is activated, and then returns to the base pose",
		.Inputs = {Pose("Pose", "The pose that is played the rest of the time"), Pose("Once"),
			OnOff("Trigger", "Each time this turns on, Once is played from the start"),
			Fixed(Number("Fade In", 0.1f, "The duration of the fade in", fade)),
			Fixed(Number("Fade Out", 0.2f, "How long before its end the fade out starts", fade))}});
	add({.Kind = K::Sequence,
		.Title = "Sequence",
		.Family = F::Pose,
		.Note = "Plays its poses one after the other. They are called 1, 2, ..., and Count sets their number",
		.Inputs = {Fixed(Number("Fade", 0.2f, "The duration of the blend between them", fade))},
		.Choices = {Choice("Order", {"In Turn", "At Random"}, "At Random: never the same one twice in a row"),
			Choice("After the Last", {"Begin Again", "Hold"}, "Only used for In Turn")},
		.HasCount = true});
	add({.Kind = K::Speed,
		.Title = "Speed",
		.Family = F::Pose,
		.Note = "Speeds up or slows down its input",
		.Width = 160,
		.Inputs = {Pose("Pose"), Number("Factor", 1, "2: twice as fast. 0 pauses it", speed)}});
	add({.Kind = K::LookAt,
		.Title = "Look At",
		.Family = F::Pose,
		.Note = "Rotates one joint of the pose, the node's Joint, and everything attached to it, so that it points at "
				"a position in the world: a head that follows a person. Other joints stay as they are",
		.Width = 230,
		.Inputs = {Pose("Pose"),
			Three("Look At Target", "The target: a position in the world, such as the WorldPosition of an entity"),
			Number("Weight", 1,
				"How much of the rotation is applied. 0: the pose stays as it is. 1: it points at the target",
				{0, 1, 0.005})},
		.Choices =
			{Choice("Aim Axis", {"+Z", "-Z", "+X", "-X", "+Y", "-Y"},
				 "The axis of the joint that points at the target: for a head the one that points out of its face"),
				Choice("Up Axis", {"+Y", "-Y", "+Z", "-Z", "+X", "-X"},
					"The axis of the joint that points upwards, as far as the target allows: for a head the one that "
					"points out of its top")},
		.JointTitle = "Joint",
		.JointNote = "The joint that is rotated, with everything attached to it"});
	add({.Kind = K::TwoBoneIK,
		.Title = "Two Bone IK",
		.Family = F::Pose,
		.Note = "Bends a leg or an arm of the pose so that its end reaches a position in the world: a foot on a step, "
				"a hand on a railing. The node's Joint is the one where the limb starts, a thigh or an upper arm. The "
				"next two joints below it are where it bends, and its end. The bones keep their lengths",
		.Width = 250,
		.Inputs = {Pose("Pose"),
			Three("Target Position",
				"The target of the end of the limb: a position in the world, such as the WorldPosition of an entity. "
				"If it is too far away, the limb is stretched out towards it"),
			Turn("Target Rotation",
				"The rotation of the last joint in the world, such as the WorldRotation of an entity"),
			Three("Pole Target", "The direction of the knee or the elbow: a position in the world, ideally well in "
								 "front of the knee or behind the elbow"),
			Number("Position Weight", 1,
				"How far the end moves to the Target Position. 0: it stays where the pose has it. 1: it reaches the "
				"target",
				{0, 1, 0.005}),
			Number("Rotation Weight", 1,
				"How far the last joint is rotated to the Target Rotation. 0: it keeps its rotation from the pose. 1: "
				"it has the target's rotation",
				{0, 1, 0.005})},
		.JointTitle = "Start Bone",
		.JointNote =
			"The joint where the limb starts, such as a thigh or an upper arm. The two joints below it bend with it"});
	add({.Kind = K::Parameter,
		.Title = "Parameter",
		.Family = F::Value,
		.Note = "Returns the current value of a parameter of the graph",
		.Width = 150});
	add({.Kind = K::Expression,
		.Title = "Expression",
		.Family = F::Value,
		.Note = "Returns the result of its formula, which can use every parameter of the graph, as in Speed * 2 or in "
				"Speed > 1 and OnGround",
		.Width = 210});
	return all;
}

} // namespace

const char* TitleOf(GraphFamily family)
{
	constexpr const char* titles[] = {"Output", "Poses", "Blends", "Values"};
	static_assert(std::size(titles) == static_cast<size_t>(GraphFamily::Count));
	return titles[static_cast<size_t>(family)];
}

std::optional<size_t> GraphNodeInfo::FindInput(std::string_view name) const
{
	const auto found = std::ranges::find(Inputs, name, &GraphSocket::Name);
	return found == Inputs.end() ? std::optional<size_t>() : static_cast<size_t>(found - Inputs.begin());
}

const GraphNodeInfo& InfoOf(GraphNodeKind kind)
{
	static const std::vector<GraphNodeInfo> s_Infos = MakeInfos();
	assert(
		s_Infos.size() == static_cast<size_t>(GraphNodeKind::Count) && s_Infos[static_cast<size_t>(kind)].Kind == kind);
	return s_Infos[static_cast<size_t>(kind)];
}

const char* NameOf(GraphNodeKind kind)
{
	return TypeOf<GraphNodeKind>().Values[static_cast<size_t>(kind)].Name.c_str();
}

std::string TitleOf(const GraphNode& node)
{
	return !node.Label.empty()                                                ? node.Label
		   : node.Kind == GraphNodeKind::Parameter && !node.Parameter.empty() ? node.Parameter
																			  : InfoOf(node.Kind).Title;
}

size_t CountPoses(const GraphNode& node)
{
	const GraphNodeInfo& info = InfoOf(node.Kind);
	if (info.HasPoints)
		return node.Points.size();
	if (!info.HasCount)
		return 0;
	const Json* count = node.Values.Find("Count");
	return count && count->IsInteger() ? static_cast<size_t>(std::max<int64_t>(count->AsInteger(), 0)) : 2;
}

std::vector<GraphSocket> InputsOf(const GraphNode& node)
{
	std::vector<GraphSocket> all;
	for (size_t i = 0; i < CountPoses(node); i++)
		all.push_back(Pose(std::to_string(i + 1).c_str()));
	std::ranges::copy(InfoOf(node.Kind).Inputs, std::back_inserter(all));
	return all;
}

bool Fits(GraphSort gives, GraphSort takes)
{
	const auto isNumber = [](GraphSort sort) { return sort == GraphSort::Number || sort == GraphSort::Switch; };
	return gives == takes || (isNumber(gives) && isNumber(takes));
}

bool IsThreeNumbers(GraphSort sort)
{
	return sort == GraphSort::Vec3 || sort == GraphSort::Quat;
}

GraphSort SortOf(ParameterKind kind)
{
	return kind == ParameterKind::Number ? GraphSort::Number
		   : kind == ParameterKind::Vec3 ? GraphSort::Vec3
		   : kind == ParameterKind::Quat ? GraphSort::Quat
										 : GraphSort::Switch;
}

std::optional<GraphSort> SortOf(const AnimationGraph& graph, const GraphNode& node)
{
	if (!InfoOf(node.Kind).Gives)
		return {};
	if (node.Kind == GraphNodeKind::Parameter)
	{
		const GraphParameter* parameter = graph.FindParameter(node.Parameter);
		return parameter ? SortOf(parameter->Kind) : GraphSort::Number;
	}
	if (node.Kind == GraphNodeKind::Expression)
	{
		const Result<Formula> formula = Formula::Read(node.Code, FormulaNamesOf(graph, false));
		return formula && formula->Gives() == FormulaSort::Switch ? GraphSort::Switch : GraphSort::Number;
	}
	return GraphSort::Pose;
}

float NumberOf(const GraphNode& node, std::string_view input)
{
	const GraphNodeInfo& info = InfoOf(node.Kind);
	const std::optional<size_t> found = info.FindInput(input);
	assert(found);
	const Json* value = node.Values.Find(input);
	if (value && value->IsBool())
		return value->AsBool() ? 1.0f : 0.0f;
	return value && value->IsNumber() ? static_cast<float>(value->AsReal()) : info.Inputs[*found].Standard;
}

vec3 Vec3Of(const GraphNode& node, std::string_view input)
{
	vec3 out(0);
	if (const Json* value = node.Values.Find(input))
		if (const Result<vec3> read = FromJson<vec3>(*value, std::string(input)))
			out = *read;
	return out;
}

quat QuatOf(const GraphNode& node, std::string_view input)
{
	quat out(1, 0, 0, 0);
	if (const Json* value = node.Values.Find(input))
		if (const Result<quat> read = FromJson<quat>(*value, std::string(input)))
			out = *read;
	return out;
}

vec3 AxisNamed(std::string_view name)
{
	assert(name.size() == 2 && name[1] >= 'X' && name[1] <= 'Z');
	vec3 axis(0);
	axis[name[1] - 'X'] = name[0] == '-' ? -1.0f : 1.0f;
	return axis;
}

const std::string& ChosenOf(const GraphNode& node, size_t choice)
{
	const GraphChoice& all = InfoOf(node.Kind).Choices[choice];
	const Json* value = node.Values.Find(all.Name);
	const auto found = value && value->IsString() ? std::ranges::find(all.Names, value->AsString()) : all.Names.end();
	return found == all.Names.end() ? all.Names.front() : *found;
}

bool Chose(const GraphNode& node, std::string_view name)
{
	for (size_t i = 0; i < InfoOf(node.Kind).Choices.size(); i++)
		if (ChosenOf(node, i) == name)
			return true;
	return false;
}

Result<void> CheckGraphValue(const GraphNode& node, const std::string& name, const Json& value)
{
	const GraphNodeInfo& info = InfoOf(node.Kind);
	const auto wrong = [&](const std::string& valid)
	{
		return Error{
			std::format("{} of {} has to be {}, not {}", name, NameOf(node.Kind), valid, value.DescribeValue())};
	};
	if (const std::optional<size_t> input = info.FindInput(name); input && info.Inputs[*input].Sort != GraphSort::Pose)
	{
		const GraphSocket& socket = info.Inputs[*input];
		if (socket.Sort == GraphSort::Switch)
			return value.IsBool() ? Result<void>() : wrong("true or false");
		if (socket.Sort == GraphSort::Vec3)
			return FromJson<vec3>(value, name) ? Result<void>() : wrong("three numbers, as in [0, 1.6, 2]");
		if (socket.Sort == GraphSort::Quat)
			return FromJson<quat>(value, name)
					   ? Result<void>()
					   : wrong("three numbers, the degrees around X, Y and Z, as in [0, 90, 0], or four, x, y, z and w "
							   "of a quaternion");
		const bool isNumber = value.IsNumber() && std::isfinite(static_cast<float>(value.AsReal()));
		if (socket.HasLimits() && (!isNumber || value.AsReal() < socket.Min || value.AsReal() > socket.Max))
			return wrong(std::format("a number from {} to {}", socket.Min, socket.Max));
		return isNumber ? Result<void>() : wrong("a number");
	}
	if (const auto choice = std::ranges::find(info.Choices, name, &GraphChoice::Name); choice != info.Choices.end())
	{
		if (!value.IsString() || std::ranges::find(choice->Names, value.AsString()) == choice->Names.end())
			return wrong("one of " + JoinWords(choice->Names, "or"));
		return {};
	}
	if (info.HasCount && name == "Count")
	{
		if (!value.IsInteger() || value.AsInteger() < 1 ||
			value.AsInteger() > static_cast<int64_t>(AnimationGraph::s_MostPoints))
			return wrong(std::format("a whole number from 1 to {}", AnimationGraph::s_MostPoints));
		return {};
	}
	std::vector<std::string> known;
	for (const GraphSocket& socket : info.Inputs)
		if (socket.Sort != GraphSort::Pose)
			known.push_back(socket.Name);
	for (const GraphChoice& choice : info.Choices)
		known.push_back(choice.Name);
	if (info.HasCount)
		known.push_back("Count");
	if (known.empty())
		return Error{std::format("{} has no Values, so there is no '{}'", NameOf(node.Kind), name)};
	return Error{std::format(
		"{} has no value '{}'.{} Its values are {}", NameOf(node.Kind), name, Suggest(name, known), JoinWords(known))};
}

} // namespace Engine
