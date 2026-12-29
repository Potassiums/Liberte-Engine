#include "Editor/Commands/AnimationCommands.h"

#include "Editor/Animation/ClipDoc.h"
#include "Editor/Commands/Answers.h"
#include "Editor/Session.h"
#include "Engine/Animation/AnimationCurves.h"
#include "Engine/Animation/AnimationGraph.h"
#include "Engine/Animation/AnimationPlayer.h"
#include "Engine/Core/Text.h"

#include <algorithm>
#include <format>

namespace Engine::Editor
{

namespace
{

struct ReadArguments
{
	AssetId Animation;
	std::string Joint = "*";
	int Max = 10;
};
void Describe(StructBuilder<ReadArguments>& type)
{
	type.Name("ReadArguments");
	type.Field("Animation", &ReadArguments::Animation, {.IsRequired = true, .AssetKind = Animation::s_AssetKind});
	type.Field("Joint", &ReadArguments::Joint, {.Note = "Only the keys of these joints. * stands for any text: Left*"});
	type.Field("Max", &ReadArguments::Max, {.Note = "The maximum number of joints to return", .Min = 0});
}

struct KeyToSet
{
	std::string Joint;
	std::string Curve;
	float Seconds = 0;
	float Value = 0;
	std::string Interpolation;
	std::string Ease;
};
void Describe(StructBuilder<KeyToSet>& type)
{
	type.Name("KeyToSet").Note("As in [\"LeftHand\", \"Rotation.X\", 0.5, 30] or [..., 30, \"Curve\"]").Row();
	type.Field("Joint", &KeyToSet::Joint, {.IsRequired = true});
	type.Field("Curve", &KeyToSet::Curve,
		{.Note = "Position, Rotation or Scale, each with .X, .Y or .Z. Position is in meters from the parent joint, "
				 "Rotation in degrees from the joint's rest pose",
			.IsRequired = true});
	type.Field("Seconds", &KeyToSet::Seconds, {.Unit = "s", .Min = 0, .IsRequired = true});
	type.Field("Value", &KeyToSet::Value, {.IsRequired = true});
	type.Field("Interpolation", &KeyToSet::Interpolation,
		{.Note = "The interpolation to the next key: Linear, Constant, Curve (smooth), Turn (the whole Rotation takes "
				 "the shortest way), or an easing: Sinusoidal, Quadratic, Cubic, Quartic, Quintic, Exponential, "
				 "Circular, Back, Bounce, Elastic. Empty: the same as the existing key, or as the previous one"});
	type.Field("Ease", &KeyToSet::Ease,
		{.Note = "For an easing: Automatic, In (slow at this key), Out (slow at the next one) or InOut. Empty: the "
				 "same as Interpolation"});
}

struct SetKeysArguments
{
	AssetId Animation;
	std::vector<KeyToSet> Keys;
};
void Describe(StructBuilder<SetKeysArguments>& type)
{
	type.Name("SetKeysArguments");
	type.Field("Animation", &SetKeysArguments::Animation, {.IsRequired = true, .AssetKind = Animation::s_AssetKind});
	type.Field("Keys", &SetKeysArguments::Keys, {.IsRequired = true});
}

struct CurveToSet
{
	std::string Joint;
	std::string Curve;
	Engine::Curve Keys;
};
void Describe(StructBuilder<CurveToSet>& type)
{
	type.Name("CurveToSet");
	type.Field("Joint", &CurveToSet::Joint, {.IsRequired = true});
	type.Field("Curve", &CurveToSet::Curve, {.Note = "As for Animation.SetKeys: Rotation.X", .IsRequired = true});
	type.Field("Keys", &CurveToSet::Keys,
		{.Note =
				"All keys of the curve, by time. A row is [Seconds, Value, Interpolation, In, Out, InSeconds, InValue, "
				"OutSeconds, OutValue, Ease], of which only the first two are required. None: the curve is removed. "
				"Keys after the end are kept but not played",
			.IsRequired = true});
}

struct SetCurvesArguments
{
	AssetId Animation;
	std::vector<CurveToSet> Curves;
};
void Describe(StructBuilder<SetCurvesArguments>& type)
{
	type.Name("SetCurvesArguments");
	type.Field("Animation", &SetCurvesArguments::Animation, {.IsRequired = true, .AssetKind = Animation::s_AssetKind});
	type.Field("Curves", &SetCurvesArguments::Curves, {.IsRequired = true});
}

struct RemoveKeysArguments
{
	AssetId Animation;
	std::string Joint;
	std::string Curve = "*";
	float From = 0;
	float To = 1e6f;
};
void Describe(StructBuilder<RemoveKeysArguments>& type)
{
	type.Name("RemoveKeysArguments");
	type.Field("Animation", &RemoveKeysArguments::Animation, {.IsRequired = true, .AssetKind = Animation::s_AssetKind});
	type.Field("Joint", &RemoveKeysArguments::Joint, {.Note = "* stands for any text", .IsRequired = true});
	type.Field("Curve", &RemoveKeysArguments::Curve, {.Note = "Rotation.X, or Rotation.* for all three axes"});
	type.Field("From", &RemoveKeysArguments::From, {.Unit = "s"});
	type.Field("To", &RemoveKeysArguments::To, {.Note = "Keys at this time are removed as well", .Unit = "s"});
}

struct AnimatorArguments
{
	EntityId Entity;
	std::string Joints;
};
void Describe(StructBuilder<AnimatorArguments>& type)
{
	type.Name("AnimatorArguments");
	type.Field("Entity", &AnimatorArguments::Entity, {.IsRequired = true});
	type.Field("Joints", &AnimatorArguments::Joints,
		{.Note = "Also returns where these joints are in the world. * stands for any text: *Foot. Empty: none"});
}

// ---------------------------------------------------------------------------------------------------------------------

Result<Json> ReadAnimation(AssetDatabase& assets, const ReadArguments& arguments)
{
	const Result<std::shared_ptr<const Animation>> clip = assets.Load<Animation>(arguments.Animation);
	if (!clip)
		return clip.GetError();
	AnimationCurves curves;
	const bool canBeChanged = assets.CanChange(arguments.Animation);
	if (canBeChanged)
	{
		Result<AnyValue> values = assets.ReadValues(arguments.Animation);
		if (!values)
			return values.GetError();
		curves = *static_cast<const AnimationCurves*>(values->Data());
	}
	else
	{
		curves = ToCurves(**clip);
		if (assets.EditableTypeOf(arguments.Animation)) // Its own file is locked, whatever is played.
			if (const Result<AnyValue> values = assets.ReadValues(arguments.Animation))
				curves.IsLocked = static_cast<const AnimationCurves*>(values->Data())->IsLocked;
	}

	Json joints = Json::MakeArray();
	int count = 0;
	for (const JointCurves& joint : curves.Joints)
		if (MatchesPattern(joint.Joint, arguments.Joint) && ++count <= arguments.Max)
			joints.Append(ToJson(joint));
	Json events = Json::MakeArray();
	for (const AnimationEvent& event : curves.Events)
		events.Append(ToJson(event));
	assets.CloseFiles();
	return Json::MakeObject({{"CanBeChanged", canBeChanged}, {"IsLocked", curves.IsLocked}, {"Seconds", curves.Seconds},
		{"FramesPerSecond", curves.FramesPerSecond}, {"Skeleton", ToJson(curves.Skeleton)},
		{"Events", std::move(events)}, {"Joints", std::move(joints)}, {"Count", count}});
}

// The curves of a joint in the clip, which it gets if the skeleton has the joint.
Result<JointCurves*> CurvesOf(AnimationCurves& curves, const std::string& joint, AssetDatabase& assets)
{
	if (JointCurves* there = curves.Find(joint))
		return there;
	std::vector<std::string> known;
	if (curves.Skeleton)
	{
		const Result<std::shared_ptr<const Skeleton>> skeleton = assets.Load<Skeleton>(curves.Skeleton);
		if (!skeleton)
			return skeleton.GetError();
		if (const int found = (*skeleton)->Find(joint); found >= 0)
		{
			const Placement& rest = (*skeleton)->Joints[static_cast<size_t>(found)].Rest;
			return &curves.Joints.emplace_back(JointCurves{
				.Joint = joint, .RestPosition = rest.Position, .RestRotation = rest.Rotation, .RestScale = rest.Scale});
		}
		for (const SkeletonJoint& one : (*skeleton)->Joints)
			known.push_back(one.Name);
	}
	else
		for (const JointCurves& one : curves.Joints)
			known.push_back(one.Joint);
	return Error{std::format("there is no joint '{}'.{}{}", joint, Suggest(joint, known),
		curves.Skeleton ? " Asset.Read lists those of a Skeleton"
						: " The animation has no Skeleton, so only its own joints can be named")};
}

Result<int> FindChannel(const std::string& curve)
{
	if (const std::optional<int> channel = ChannelOfCurve(curve))
		return *channel;
	return Error{std::format(
		"there is no curve '{}'. The curves are Position, Rotation and Scale, each with .X, .Y and .Z", curve)};
}

Result<void> CheckWay(int channel, std::optional<KeyWay> way)
{
	if (way == KeyWay::Turn && PartOf(channel) != JointPart::Rotation)
		return Error{std::format("{} cannot use Turn, only a Rotation can", CurveOfChannel(channel))};
	return {};
}

Result<void> SetOne(AnimationCurves& curves, const KeyToSet& key, AssetDatabase& assets)
{
	const Result<int> channel = FindChannel(key.Curve);
	if (!channel)
		return channel.GetError();
	std::optional<KeyWay> way;
	std::optional<KeyEase> ease;
	if (!key.Interpolation.empty())
	{
		const Result<KeyWay> read = FromJson<KeyWay>(Json(key.Interpolation), "Interpolation");
		if (!read)
			return read.GetError();
		way = *read;
	}
	if (!key.Ease.empty())
	{
		const Result<KeyEase> read = FromJson<KeyEase>(Json(key.Ease), "Ease");
		if (!read)
			return read.GetError();
		ease = *read;
	}
	if (const Result<void> good = CheckWay(*channel, way); !good)
		return good;
	if (key.Seconds > curves.Seconds + SameKeySeconds)
		return Error{
			std::format("a key at {} s would be after the end of the animation at {} s. Asset.Set changes its Seconds",
				key.Seconds, curves.Seconds)};
	const Result<JointCurves*> joint = CurvesOf(curves, key.Joint, assets);
	if (!joint)
		return joint.GetError();
	SetKey(PartOf(**joint, PartOf(*channel)), *channel % 3, key.Seconds, key.Value, way, ease);
	return {};
}

Result<void> SetWhole(AnimationCurves& curves, const CurveToSet& set, AssetDatabase& assets)
{
	const Result<int> channel = FindChannel(set.Curve);
	if (!channel)
		return channel.GetError();
	for (size_t i = 0; i < set.Keys.size(); i++)
	{
		const CurveKey& key = set.Keys[i];
		if (const Result<void> good = CheckWay(*channel, key.Interpolation); !good)
			return Error{std::format("Keys[{}]: {}", i, good.GetError().Message)};
		if (i > 0 && key.Seconds - set.Keys[i - 1].Seconds < SameKeySeconds)
			return Error{std::format(
				"Keys[{}] at {} s has to be at least {} s after the previous one", i, key.Seconds, SameKeySeconds)};
	}
	const Result<JointCurves*> joint = CurvesOf(curves, set.Joint, assets);
	if (!joint)
		return joint.GetError();
	PartOf(**joint, PartOf(*channel))[*channel % 3] = set.Keys;
	return {};
}

void DropStill(AnimationCurves& curves) // Joints without a key.
{
	std::erase_if(curves.Joints, [](const JointCurves& joint)
		{ return joint.Position.IsEmpty() && joint.Rotation.IsEmpty() && joint.Scale.IsEmpty(); });
}

Result<Json> SetKeys(EditContext& edit, const SetKeysArguments& arguments)
{
	return EmptyOr(edit.ChangeAsset(arguments.Animation, Animation::s_AssetKind,
		[&](const Type&, void* content) -> Result<void>
		{
			for (size_t i = 0; i < arguments.Keys.size(); i++)
				if (const Result<void> good =
						SetOne(*static_cast<AnimationCurves*>(content), arguments.Keys[i], edit.Assets());
					!good)
					return Error{std::format("Keys[{}]: {}", i, good.GetError().Message)};
			return {};
		}));
}

Result<Json> SetCurves(EditContext& edit, const SetCurvesArguments& arguments)
{
	return EmptyOr(edit.ChangeAsset(arguments.Animation, Animation::s_AssetKind,
		[&](const Type&, void* content) -> Result<void>
		{
			AnimationCurves& curves = *static_cast<AnimationCurves*>(content);
			for (size_t i = 0; i < arguments.Curves.size(); i++)
				if (const Result<void> good = SetWhole(curves, arguments.Curves[i], edit.Assets()); !good)
					return Error{std::format("Curves[{}]: {}", i, good.GetError().Message)};
			DropStill(curves);
			return {};
		}));
}

Result<Json> TakeKeys(EditContext& edit, const RemoveKeysArguments& arguments)
{
	size_t removed = 0;
	const Result<void> good = edit.ChangeAsset(arguments.Animation, Animation::s_AssetKind,
		[&](const Type&, void* content) -> Result<void>
		{
			AnimationCurves& curves = *static_cast<AnimationCurves*>(content);
			for (JointCurves& joint : curves.Joints)
				if (MatchesPattern(joint.Joint, arguments.Joint))
					for (int channel = 0; channel < s_ChannelCount; channel++)
						if (MatchesPattern(CurveOfChannel(channel), arguments.Curve))
							removed +=
								RemoveKeys(PartOf(joint, PartOf(channel))[channel % 3], arguments.From, arguments.To);
			DropStill(curves);
			return {};
		});
	if (!good)
		return good.GetError();
	return Json::MakeObject({{"Removed", removed}});
}

// ---------------------------------------------------------------------------------------------------------------------

// How an animation graph stands: the states its machines are in, and what is to be seen because of that.
Json DescribeGraph(const Animator& animator, const AnimationGraph& graph)
{
	const GraphPlay& play = animator.InGraph;
	Json parameters = Json::MakeObject(), states = Json::MakeArray(), clips = Json::MakeArray(),
		 aims = Json::MakeArray(), reaches = Json::MakeArray(), masks = Json::MakeArray();
	for (const GraphParameter& parameter : graph.Parameters)
	{
		if (parameter.Kind == ParameterKind::Vec3 || parameter.Kind == ParameterKind::Quat)
		{
			vec3 vector = parameter.StartVec3;
			quat turn = parameter.StartQuat;
			for (const AnimatorParameter& set : animator.Parameters)
				if (IsSameName(set.Name, parameter.Name))
				{
					vector = set.AsVec3();
					turn = set.AsQuat();
				}
			parameters.Set(parameter.Name, parameter.Kind == ParameterKind::Vec3 ? ToJson(vector) : ToJson(turn));
			continue;
		}
		float value = parameter.Start;
		for (const AnimatorParameter& set : animator.Parameters)
			if (IsSameName(set.Name, parameter.Name))
				value = set.Value;
		parameters.Set(parameter.Name, parameter.Kind == ParameterKind::Number ? Json(value) : Json(value > 0.5f));
	}
	for (const GraphMachinePlay& machine : play.Machines)
	{
		const GraphNodePlay* node = play.Find(machine.Node);
		if (!node || node->Weight <= 0)
			continue; // Nothing of it is to be seen.
		for (const GraphStay& stay : machine.Stays)
			if (const GraphState* state = graph.FindState(stay.State))
				states.Append(Json::MakeObject({{"Machine", machine.Node}, {"State", state->Name}, {"Id", state->Id},
					{"Transition", stay.Transition}, {"Seconds", stay.Seconds}, {"Share", stay.Share}}));
	}
	for (const GraphAimPlay& aim : play.Aims)
	{
		if (aim.IsOver)
			continue;     // A part of the one before it.
		float weight = 0; // Of one that goes into another as well: each of them is a part of the whole.
		for (const GraphShare& share : aim.Into)
			weight += share.Weight;
		const GraphNode* node = graph.Find(aim.Node);
		if (node && node->Kind == GraphNodeKind::TwoBoneIK)
			reaches.Append(Json::MakeObject({{"Node", aim.Node}, {"TargetPosition", ToJson(aim.Target)},
				{"TargetRotation", ToJson(aim.Turn)}, {"PoleTarget", ToJson(aim.Pole)},
				{"PositionWeight", aim.Strength}, {"RotationWeight", aim.TurnStrength}, {"Weight", weight}}));
		else if (node && node->Kind == GraphNodeKind::MaskedBlend)
			masks.Append(Json::MakeObject({{"Node", aim.Node}, {"Strength", aim.Strength}, {"Weight", weight}}));
		else
			aims.Append(Json::MakeObject(
				{{"Node", aim.Node}, {"Target", ToJson(aim.Target)}, {"Strength", aim.Strength}, {"Weight", weight}}));
	}
	for (const GraphClipPlay& clip : play.Clips)
		clips.Append(
			Json::MakeObject({{"Clip", ToJson(clip.Clip)}, {"Seconds", clip.Seconds}, {"Weight", clip.Weight}}));
	return Json::MakeObject(
		{{"Parameters", std::move(parameters)}, {"States", std::move(states)}, {"Clips", std::move(clips)},
			{"LooksAt", std::move(aims)}, {"Reaches", std::move(reaches)}, {"Masks", std::move(masks)}});
}

Result<Json> ReadAnimator(Session& session, const AnimatorArguments& arguments)
{
	const World& world = session.Shown();
	const Entity entity = world.Find(arguments.Entity);
	if (entity == Entity::None)
		return Error{std::format("there is no entity with the id {}", arguments.Entity.ToText())};
	const Animator* animator = world.TryGet<Animator>(entity);
	if (!animator)
		return Error{std::format("\"{}\" has no Animator", world.NameOf(entity))};

	AnimationPlayer player(session.Assets());
	std::vector<mat4> places;
	const mat4 own = WorldMatrix(world, entity, player);
	const std::shared_ptr<const Skeleton> skeleton = player.PlaceJoints(*animator, places, own);
	Json tracks = Json::MakeArray(), events = Json::MakeArray(), joints = Json::MakeArray();
	for (const MotionTrack& track : animator->Tracks)
	{
		const Motion* motion = animator->Find(track.Name);
		const float length = motion ? player.SecondsOf(*animator, *motion) : 0;
		tracks.Append(Json::MakeObject(
			{{"Motion", track.Name}, {"Seconds", track.Phase * length}, {"Length", length}, {"Faded", track.Faded}}));
	}
	for (const MotionEvent& event : animator->Events)
		events.Append(Json::MakeObject({{"Name", event.Name}, {"Motion", event.Motion}, {"Step", event.Step}}));
	if (skeleton && !arguments.Joints.empty())
	{
		for (size_t i = 0; i < places.size(); i++)
			if (MatchesPattern(skeleton->Joints[i].Name, arguments.Joints))
			{
				const Placement place = FromMatrix(own * places[i]);
				joints.Append(Json::MakeObject({{"Name", skeleton->Joints[i].Name},
					{"Position", ToJson(place.Position)}, {"Degrees", ToJson(ToEulerDegrees(place.Rotation))}}));
			}
	}
	Json out = Json::MakeObject({{"Playing", animator->Playing}, {"Tracks", std::move(tracks)},
		{"Events", std::move(events)}, {"Joints", std::move(joints)}});
	if (animator->Graph)
	{
		const Result<std::shared_ptr<const AnimationGraph>> graph =
			session.Assets().Load<AnimationGraph>(animator->Graph);
		if (!graph)
			return graph.GetError();
		out.Set("Graph", DescribeGraph(*animator, **graph));
	}
	session.Assets().CloseFiles();
	return out;
}

} // namespace

void AddAnimationCommands(CommandRegistry& commands, Session& session)
{
	commands.AddQuery<ReadArguments>(
		{"Animation.Read", "Read animation",
			"Returns the keys of an animation, joint by joint. This also works for animations inside a model's file. A "
			"key is a row: [Seconds, Value, Interpolation], where Interpolation leads to the next key and is left out "
			"if it is Linear; the rest of the row is explained at Animation.SetCurves. Count is the number of joints. "
			"Only an animation with its own file can be changed (CanBeChanged): Asset.Create makes one, "
			"Walk.animation, From the one in the model. An animation that IsLocked refuses every change until "
			"Asset.Set sets that to false: somebody wants it to stay as it is."},
		[&](const ReadArguments& arguments) { return ReadAnimation(session.Assets(), arguments); });
	commands.AddEdit<SetKeysArguments>(
		{"Animation.SetKeys", "Set keys",
			"Changes or adds keys of an animation. A joint without keys gets new curves. Animation.SetCurves sets "
			"whole curves with their tangent handles; Asset.Set sets the length and the Events, for example "
			"{\"Seconds\": 2, \"Events\": [{\"Seconds\": 0.4, \"Name\": \"Step\"}]}."},
		SetKeys);
	commands.AddEdit<SetCurvesArguments>(
		{"Animation.SetCurves", "Set curves",
			"Replaces whole curves of an animation, for example to move, scale, simplify or reshape many keys at once. "
			"Animation.Read returns them in the same format. Curves that are not named stay as they are. Rotations "
			"with \"Turn\" rotate evenly the shortest way, and need keys for X, Y and Z at the same times."},
		SetCurves);
	commands.AddEdit<RemoveKeysArguments>({"Animation.RemoveKeys", "Remove keys",
											  "Removes keys from an animation. A joint without keys is no longer "
											  "animated by it. Removed is the number of removed keys."},
		TakeKeys);
	commands.AddQuery<AnimatorArguments>(
		{"Animator.Read", "Read animator",
			"Returns what a character is currently playing. Tracks are the animations that are playing, the newest "
			"last, each with its time and how far it is Faded in (0 to 1). Events are the latest events of its clips, "
			"with the step of the game. Both are empty until the game is running. Render.Screenshot with Seconds shows "
			"the animation without running the game. An Animator with an animation graph has Graph instead of Tracks: "
			"its current Parameters; the active States of its state machines, the newest last, with their weights; and "
			"the Clips that are playing. LooksAt are the LookAt nodes that rotate a joint, with their Target in the "
			"world, their Strength and their weight; Reaches are the TwoBoneIK nodes that bend a limb, with their "
			"inputs and their Weight; Masks are the MaskedBlend nodes that layer one pose over another. The inputs of "
			"a MaskedBlend each have half of its Weight."},
		[&](const AnimatorArguments& arguments) { return ReadAnimator(session, arguments); });
}

} // namespace Engine::Editor
