#include "Engine/Animation/Animator.h"

#include "Engine/Animation/Animation.h"
#include "Engine/Animation/AnimationGraph.h"
#include "Engine/World/ComponentRegistry.h"

#include <algorithm>
#include <cassert>
#include <cmath>

namespace Engine
{

void Describe(StructBuilder<MotionClip>& type)
{
	type.Name("MotionClip");
	type.Field("Clip", &MotionClip::Clip, {.AssetKind = Animation::s_AssetKind});
	type.Field("At", &MotionClip::At, {.Note = "The value of the motion's Blend at which only this clip is played"});
}

void Describe(StructBuilder<Motion>& type)
{
	type.Name("Motion");
	type.Field("Name", &Motion::Name, {.Note = "The name that Playing uses"});
	type.Field("Clips", &Motion::Clips,
		{.Note = "One clip, or several to blend between, such as walking At 1.5 and running At 5. They are "
				 "synchronised, so each has to be one cycle of the same movement"});
	type.Field("Blend", &Motion::Blend,
		{.Note = "The position between the clips, by their At values: a speed, for example. Meant to be changed while "
				 "the game is running"});
	type.Field("Speed", &Motion::Speed, {.Note = "1: the original speed of its clips", .Min = 0});
	type.Field("Loops", &Motion::Loops);
	type.Field("Next", &Motion::Next,
		{.Note = "The motion that follows when a motion that does not loop has ended. Empty: it holds its last pose"});
}

void Describe(StructBuilder<AnimatorParameter>& type)
{
	type.Name("AnimatorParameter")
		.Note("As in [\"Speed\", 1.4], for a Vec3 [\"LookAtTarget\", 0, 1.6, 2], or for a Quat its x, y, z and w: "
			  "[\"FootRotation\", 0, 0.7071, 0, 0.7071]")
		.Row();
	type.Field("Name", &AnimatorParameter::Name, {.Note = "The name of a parameter of the graph", .IsRequired = true});
	type.Field("Value", &AnimatorParameter::Value,
		{.Note = "For a switch or a trigger 1 for on and 0 for off. For a Vec3 or a Quat its X"});
	type.Field("Y", &AnimatorParameter::Y, {.Note = "For a Vec3 or a Quat"});
	type.Field("Z", &AnimatorParameter::Z, {.Note = "For a Vec3 or a Quat"});
	type.Field("W", &AnimatorParameter::W, {.Note = "For a Quat"});
}

quat AnimatorParameter::AsQuat() const
{
	const float length = glm::length(AsVec4());
	return std::isfinite(length) && length > 1e-6f ? quat(W, Value, Y, Z) / length : quat(1, 0, 0, 0);
}

void Describe(StructBuilder<Animator>& type)
{
	type.Name("Animator")
		.Note("Animates the joints of a skeleton. The meshes below it that are bound to joints follow");
	type.Field("Skeleton", &Animator::Skeleton, {.AssetKind = Skeleton::s_AssetKind});
	type.Field("Motions", &Animator::Motions, {.Note = "The animations it can play"});
	type.Field("Playing", &Animator::Playing,
		{.Note = "The name of the current motion. Another name fades to that motion. Empty: the rest pose of its "
				 "skeleton"});
	type.Field("FadeSeconds", &Animator::FadeSeconds,
		{.Note = "The duration of the fade from one motion to the next", .Unit = "s", .Min = 0});
	type.Field("Speed", &Animator::Speed, {.Note = "The speed of everything it plays. 0 pauses it", .Min = 0});
	type.Field("Start", &Animator::Start,
		{.Note = "The start time in the first motion, so that the characters of a crowd do not move in sync. Before "
				 "the game starts, this pose is shown",
			.Unit = "s",
			.Min = 0});
	type.Field("Graph", &Animator::Graph,
		{.Note = "Controls the animation by parameters, instead of Motions, Playing and FadeSeconds. Empty: those are "
				 "used",
			.AssetKind = AnimationGraph::s_AssetKind});
	type.Field("Parameters", &Animator::Parameters,
		{.Note = "The parameters of its Graph that differ from the graph's defaults. Meant to be changed while the "
				 "game is running",
			.KeyedBy = "Name",
			.IsSet = true});
}

const Motion* Animator::Find(std::string_view name) const
{
	const auto found = std::ranges::find(Motions, name, &Motion::Name);
	return found == Motions.end() || name.empty() ? nullptr : &*found;
}

void Animator::Play(std::string_view name)
{
	Playing = name;
	if (!Tracks.empty())
		Tracks.push_back({Playing, 0, 0});
}

void Describe(StructBuilder<JointAttachment>& type)
{
	type.Name("JointAttachment").Note("Attaches the entity to a joint of an Animator. This controls its Transform");
	type.Field("Target", &JointAttachment::Target,
		{.Note = "The entity whose Animator has the joint. None: the nearest parent that has one",
			.Having = "Animator"});
	type.Field("Joint", &JointAttachment::Joint, {.Note = "Its name in the skeleton"});
	type.Field("SkipRotation", &JointAttachment::SkipRotation,
		{.Note = "Only the position is taken from the joint. Rotation and Scale stay those of its own Transform"});
}

void AddAnimationComponents(ComponentRegistry& components)
{
	[[maybe_unused]] const bool isAdded = components.Add<Animator>().IsOk() && components.Add<JointAttachment>().IsOk();
	assert(isAdded);
}

} // namespace Engine
