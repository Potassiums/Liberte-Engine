#include "Engine/Render/BetweenSteps.h"

#include "Engine/Core/Parallel.h"
#include "Engine/Render/SceneRenderer.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstring>
#include <span>
#include <utility>

namespace Engine
{

namespace
{

constexpr size_t BatchSize = 4096; // Things that one thread takes at a time.

size_t SlotOf(Entity entity)
{
	return static_cast<uint32_t>(entity);
}

// A light as a place, whose Z is where it shines.
mat4 PlaceOf(const RenderLight& light)
{
	mat4 place(1.0f);
	place[2] = vec4(light.Direction, 0);
	place[3] = vec4(light.Position, 1);
	return place;
}

// In one step.
vec3 WayBetween(const vec4& from, const vec4& to, float steps)
{
	return (vec3(to) - vec3(from)) / steps;
}

// Something that was put elsewhere has not gone there, and must not be seen on the way. It is known by its getting far
// all at once, whereas what falls or is driven gets faster little by little. Or by its coming back farther than it
// went, like ground that begins anew again and again; what bounces comes back slower. Whoever is taken for that and has
// only started quickly is seen without a way for one step.
bool HasJumped(const std::optional<vec3>& before, vec3 now)
{
	if (!before)
		return false;
	const float was = glm::length(*before), is = glm::length(now);
	return glm::dot(*before, now) < 0 ? is > 0.1f && is > 1.5f * was : is > 0.25f && is > 4 * was;
}

// A game that keeps things on the pixels of its pictures keeps them there on their way too, or their edges would
// flicker between the pixels of the screen. `pixelsPerMetre` = 0: it does not.
vec3 Between(vec3 from, vec3 to, float share, float pixelsPerMetre)
{
	vec3 place = glm::mix(from, to, share);
	for (int axis = 0; axis < 2 && pixelsPerMetre > 0; axis++)
	{
		const vec2 pixels = vec2(from[axis], to[axis]) * pixelsPerMetre, whole = glm::round(pixels);
		// From where it was, so that all that goes along with something else makes each pixel in the same picture.
		if (glm::all(glm::lessThan(glm::abs(pixels - whole), vec2(0.01f))))
			place[axis] = (whole.x + std::round((whole.y - whole.x) * share)) / pixelsPerMetre;
	}
	return place;
}

mat4 Between(const mat4& from, const mat4& to, float share)
{
	mat4 place = from + (to - from) * share;
	for (int axis = 0; axis < 3; axis++)
	{
		const vec3 a(from[axis]), b(to[axis]);
		if (glm::dot(a, b) <= 0 && glm::dot(b, b) > 0 && glm::dot(a, a) > 0) // Turned round, or mirrored.
		{
			for (int all = 0; all < 3; all++)
				place[all] = to[all];
			return place;
		}
		// The straight way between two directions leads through the inside of the circle, where it would be smaller.
		const float length = glm::length(vec3(place[axis]));
		if (length > 0)
			place[axis] *= glm::mix(glm::length(a), glm::length(b), share) / length;
	}
	return place;
}

// Where something that is `at` one place was a step ago, if it goes on as it went `from` there `to` here.
mat4 Earlier(const mat4& at, const mat4& from, const mat4& to)
{
	mat4 place = at;
	place[3] += from[3] - to[3];
	std::array<vec3, 3> axes;
	for (int axis = 0; axis < 3; axis++)
	{
		const vec3 a(from[axis]), b(to[axis]), now(at[axis]);
		const float was = glm::length(a), is = glm::length(b);
		axes[axis] = now + a - b;
		if (!(was > 0) || !(is > 0))
			continue;            // It is flat.
		if (glm::dot(a, b) <= 0) // As in Between.
			return place;
		// Round the circle: straight on, a wheel would hardly have turned, and would have been larger.
		if (const float length = glm::length(now); length > 0)
			axes[axis] = quat(b / is, a / was) * now * (std::max(length + was - is, 0.0f) / length);
	}
	for (int axis = 0; axis < 3; axis++)
		place[axis] = vec4(axes[axis], 0);
	return place;
}

// Lists of the same length. Another one: `to`, because nobody knows which belongs to which.
template <class T>
void MixInto(std::vector<T>& out, const std::vector<T>& from, const std::vector<T>& to, float share)
{
	out = to;
	if (from.size() == to.size())
		for (size_t i = 0; i < out.size(); i++)
			out[i] = glm::mix(from[i], to[i], share);
}

} // namespace

// `last`: the one with the highest slot. What is still in a slot from before does no harm: Find looks whose it is.
void BetweenSteps::Places::Begin(size_t count, Entity last)
{
	All.resize(count);
	if (last != Entity::None && SlotOf(last) >= Slots.size())
		Slots.resize(SlotOf(last) + SlotOf(last) / 2 + 64);
}

void BetweenSteps::Places::Set(size_t index, const Seen& seen)
{
	All[index] = seen;
	if (seen.Of != Entity::None) // Else nobody will ask for it.
		// One entity may be there twice, as a sprite and a map, in the same place.
		std::atomic_ref(Slots[SlotOf(seen.Of)]).store(static_cast<uint32_t>(index + 1), std::memory_order_relaxed);
}

const BetweenSteps::Seen* BetweenSteps::Places::Find(Entity entity) const
{
	const size_t slot = SlotOf(entity);
	if (entity == Entity::None || slot >= Slots.size() || Slots[slot] == 0 || Slots[slot] > All.size())
		return nullptr;
	const Seen& seen = All[Slots[slot] - 1];
	return seen.Of == entity ? &seen : nullptr; // Else its slot has another one now.
}

bool BetweenSteps::HasMoved(const Seen& seen, const mat4& place, float steps)
{
	return std::memcmp(&seen.Place, &place, sizeof(mat4)) != 0 &&
		   !HasJumped(seen.Way, WayBetween(seen.Place[3], place[3], steps));
}

void BetweenSteps::Remember(const RenderScene& scene, const RenderView& view, const Moment& moment)
{
	std::swap(m_Before, m_Now);
	m_Before.IsValid = m_Before.IsValid && m_Before.World == moment.World && m_Before.Step < moment.Step;
	const float steps = m_Before.IsValid ? static_cast<float>(moment.Step - m_Before.Step) : 1;
	const auto fill = [&](Places& now, const Places& before, auto&& all, const auto& placeOf)
	{
		Entity last = Entity::None;
		for (const auto& one : all)
			if (one.Source != Entity::None && (last == Entity::None || SlotOf(one.Source) > SlotOf(last)))
				last = one.Source;
		now.Begin(all.size(), last);
		ForEachBatchInParallel(all.size(), BatchSize,
			[&](size_t first, size_t end)
			{
				for (size_t i = first; i < end; i++)
				{
					Seen here{all[i].Source, placeOf(all[i]), {}};
					if (const Seen* seen = m_Before.IsValid ? before.Find(here.Of) : nullptr)
						here.Way = WayBetween(seen->Place[3], here.Place[3], steps);
					now.Set(i, here);
				}
			});
	};
	const auto placed = [](const auto& one) { return one.WorldFromLocal; };
	fill(m_Now.Things, m_Before.Things, scene.Things, placed);
	fill(m_Now.Flats, m_Before.Flats, scene.Flats, placed);
	fill(m_Now.Terrains, m_Before.Terrains, scene.Terrains, placed);
	fill(m_Now.Decals, m_Before.Decals, scene.Decals, placed);
	fill(m_Now.Clouds, m_Before.Clouds, scene.Clouds, placed);
	fill(m_Now.Bounces, m_Before.Bounces, scene.Bounces, placed);
	fill(m_Now.Volumes, m_Before.Volumes, scene.Volumes, placed);
	fill(m_Now.Particles, m_Before.Particles, scene.Particles, placed);
	std::vector<RenderLight> lights = scene.Lights;
	for (const RenderVolume& volume : scene.Volumes)
		if (volume.Sun)
			lights.push_back(*volume.Sun);
	fill(m_Now.Lights, m_Before.Lights, lights, [](const RenderLight& light) { return PlaceOf(light); });
	fill(m_Now.Characters, m_Before.Characters, scene.Characters,
		[](const RenderCharacter& character) { return character.WorldFromModel; });
	m_Now.Poses.resize(scene.Characters.size());
	for (size_t i = 0; i < scene.Characters.size(); i++)
	{
		m_Now.Poses[i].Joints = scene.Characters[i].Joints.get();
		m_Now.Poses[i].Places = scene.Characters[i].Places;
	}
	size_t forms = 0;
	for (const RenderThing& thing : scene.Things)
	{
		if (!thing.Shape || thing.ShapeBox.IsEmpty())
			continue;
		if (forms == m_Now.Forms.size())
			m_Now.Forms.emplace_back();
		Form& form = m_Now.Forms[forms++];
		form.Source = thing.Source;
		form.Mesh = thing.Renderer->Mesh;
		form.Shape = *thing.Shape; // Into the memory that it has already.
		form.Box = thing.ShapeBox;
		vec3 middle(0.0f);
		for (const vec3 place : form.Shape.Positions)
			middle += place / static_cast<float>(form.Shape.Positions.size());
		form.Middle = vec3(thing.WorldFromLocal * vec4(middle, 1));
	}
	fill(m_Now.Middles, m_Before.Middles, std::span(m_Now.Forms).first(forms),
		[](const Form& form) { return glm::translate(mat4(1.0f), form.Middle); });
	m_Now.Times.clear();
	for (const RenderParticles& source : scene.Particles)
		m_Now.Times.push_back({source.Seconds, source.Component->Round});
	m_Now.Eye = moment.Eye;
	m_Now.Camera = view.Eye;
	m_Now.EyeWay.reset();
	if (m_Before.IsValid && m_Before.Eye == moment.Eye)
		m_Now.EyeWay = (view.Eye.Position - m_Before.Camera.Position) / steps;
	m_Now.Clock = view.Clock;
	m_Now.WindWay = view.WindWay;
	m_Now.World = moment.World;
	m_Now.Step = moment.Step;
	m_Now.IsValid = true;
}

// What somebody works out moves in each step, as joints do.
void BetweenSteps::PlaceShapes(RenderScene& scene, float share, float steps)
{
	m_Shapes.resize(std::max(m_Shapes.size(), m_Before.Middles.All.size())); // Before anything points into it.
	const auto hasJumped = [&](const Places& before, const Places& now, Entity entity)
	{
		const Seen *const was = before.Find(entity), *const is = now.Find(entity);
		return !was || !is || HasJumped(was->Way, WayBetween(was->Place[3], is->Place[3], steps));
	};
	for (RenderThing& thing : scene.Things)
	{
		const Seen* const seen = thing.Shape ? m_Before.Middles.Find(thing.Source) : nullptr;
		// The thing may be elsewhere at once, or stay where it is and only its vertices are.
		if (!seen || hasJumped(m_Before.Things, m_Now.Things, thing.Source) ||
			hasJumped(m_Before.Middles, m_Now.Middles, thing.Source))
			continue;
		const size_t number = static_cast<size_t>(seen - m_Before.Middles.All.data());
		const Form& before = m_Before.Forms[number];
		const MeshShape& now = *thing.Shape;
		if (before.Mesh != thing.Renderer->Mesh || before.Shape.Positions.size() != now.Positions.size() ||
			thing.ShapeBox.IsEmpty() ||
			(before.Shape.Positions == now.Positions && before.Shape.Normals == now.Normals &&
				before.Shape.Tangents == now.Tangents)) // At rest it stays exactly as it is.
			continue;
		MeshShape& shown = m_Shapes[number];
		MixInto(shown.Positions, before.Shape.Positions, now.Positions, share);
		MixInto(shown.Normals, before.Shape.Normals, now.Normals, share);
		MixInto(shown.Tangents, before.Shape.Tangents, now.Tangents, share);
		for (size_t i = 0; i < shown.Tangents.size(); i++)
			shown.Tangents[i].w = now.Tangents[i].w; // Which way round, not how far.
		thing.Shape = &shown;
		thing.ShapeBox.Add(before.Box); // On the way between the two it leaves neither.
	}
}

void BetweenSteps::Place(RenderScene& scene, RenderView& view, const Moment& moment)
{
	if (!m_Now.IsValid || m_Now.World != moment.World || m_Now.Step != moment.Step)
		Remember(scene, view, moment);
	// Where few pictures are drawn there are several steps from one to the next, of which only the last is seen.
	const double steps = static_cast<double>(m_Now.Step - m_Before.Step);
	if (!m_Before.IsValid || moment.Share >= 1)
		return;
	const double exact = (steps - 1 + std::max(moment.Share, 0.0)) / steps;
	const float share = static_cast<float>(exact);

	const auto move = [&](const Places& before, Entity entity, mat4& place)
	{
		const Seen* const seen = before.Find(entity);
		if (!seen || !HasMoved(*seen, place, static_cast<float>(steps)))
			return false;
		place = Between(seen->Place, place, share);
		return true;
	};
	for (RenderThing& thing : scene.Things)
		move(m_Before.Things, thing.Source, thing.WorldFromLocal);
	PlaceShapes(scene, share, static_cast<float>(steps));
	for (RenderTerrain& terrain : scene.Terrains)
		move(m_Before.Terrains, terrain.Source, terrain.WorldFromLocal);
	for (RenderDecal& decal : scene.Decals)
		move(m_Before.Decals, decal.Source, decal.WorldFromLocal);
	for (RenderCloud& cloud : scene.Clouds)
		move(m_Before.Clouds, cloud.Source, cloud.WorldFromLocal);
	for (RenderBounces& box : scene.Bounces)
		move(m_Before.Bounces, box.Source, box.WorldFromLocal);
	const auto moveLight = [&](RenderLight& light)
	{
		if (mat4 place = PlaceOf(light); move(m_Before.Lights, light.Source, place))
		{
			light.Position = vec3(place[3]);
			light.Direction = glm::normalize(vec3(place[2]));
		}
	};
	for (RenderLight& light : scene.Lights)
		moveLight(light);
	for (RenderVolume& volume : scene.Volumes)
	{
		move(m_Before.Volumes, volume.Source, volume.WorldFromLocal);
		if (volume.Sun)
			moveLight(*volume.Sun);
	}
	const float pixelsPerMetre =
		view.Eye.Lens.Kind == Projection::Orthographic ? std::max(view.Eye.Lens.PixelsPerMeter, 0.0f) : 0;
	ForEachBatchInParallel(scene.Flats.size(), BatchSize,
		[&](size_t first, size_t end)
		{
			for (size_t i = first; i < end; i++)
			{
				RenderFlat& flat = scene.Flats[i];
				const vec3 now(flat.WorldFromLocal[3]);
				if (move(m_Before.Flats, flat.Source, flat.WorldFromLocal))
					flat.WorldFromLocal[3] =
						vec4(Between(vec3(m_Before.Flats.Find(flat.Source)->Place[3]), now, share, pixelsPerMetre), 1);
			}
		});
	for (RenderParticles& source : scene.Particles)
	{
		move(m_Before.Particles, source.Source, source.WorldFromLocal);
		const Seen* const seen = m_Before.Particles.Find(source.Source);
		if (!seen)
			continue;
		const Time& time = m_Before.Times[static_cast<size_t>(seen - m_Before.Particles.All.data())];
		if (time.Seconds >= 0 && source.Seconds >= 0 && time.Round == source.Component->Round)
			source.Seconds = glm::mix(time.Seconds, source.Seconds, exact);
	}
	for (RenderCharacter& character : scene.Characters)
	{
		move(m_Before.Characters, character.Source, character.WorldFromModel);
		const Seen* const seen = m_Before.Characters.Find(character.Source);
		if (!seen)
			continue;
		const Pose& pose = m_Before.Poses[static_cast<size_t>(seen - m_Before.Characters.All.data())];
		if (pose.Joints != character.Joints.get() || pose.Places.size() != character.Places.size())
			continue;
		for (size_t i = 0; i < pose.Places.size(); i++)
			character.Places[i] = Between(pose.Places[i], character.Places[i], share);
	}
	view.Clock = glm::mix(m_Before.Clock, view.Clock, exact);
	if (m_Before.WindWay && view.WindWay)
		view.WindWay = glm::mix(*m_Before.WindWay, *view.WindWay, exact);
	const RenderCamera& eye = m_Before.Camera;
	const auto isTurned = [&](vec3 axis)
	{ return glm::dot(eye.Rotation * axis, view.Eye.Rotation * axis) <= 0; }; // As for things.
	if (moment.Eye == Entity::None || m_Before.Eye != moment.Eye || isTurned(vec3(0, 0, 1)) ||
		isTurned(vec3(0, 1, 0)) ||
		HasJumped(m_Before.EyeWay, (view.Eye.Position - eye.Position) / static_cast<float>(steps)))
		return;
	view.Eye.Position = Between(eye.Position, view.Eye.Position, share, pixelsPerMetre);
	view.Eye.Rotation = glm::slerp(eye.Rotation, view.Eye.Rotation, share);
	view.Eye.Lens.FieldOfView = glm::mix(eye.Lens.FieldOfView, view.Eye.Lens.FieldOfView, share);
	view.Eye.Lens.Height = glm::mix(eye.Lens.Height, view.Eye.Lens.Height, share);
	view.Eye.Lens.FocusDistance = glm::mix(eye.Lens.FocusDistance, view.Eye.Lens.FocusDistance, share);
	view.Eye.Lens.FocusRange = glm::mix(eye.Lens.FocusRange, view.Eye.Lens.FocusRange, share);
	if (view.Eye.Lens.MotionBlur > 0)
		LookBack(scene, view, steps * moment.StepSeconds);
}

// Things that were put elsewhere have not gone there, so they are where they were.
void BetweenSteps::LookBack(RenderScene& scene, const RenderView& view, double seconds) const
{
	const auto steps = static_cast<float>(m_Now.Step - m_Before.Step);
	const auto earlier = [&](const Places& before, const Places& now, Entity entity, const mat4& place)
	{
		const Seen *const from = before.Find(entity), *const to = now.Find(entity);
		return from && to && HasMoved(*from, to->Place, steps) ? Earlier(place, from->Place, to->Place) : place;
	};
	RenderMotion& motion = scene.Motion.emplace();
	motion.Seconds = seconds;
	motion.Eye = view.Eye;
	motion.Eye.Position += m_Before.Camera.Position - m_Now.Camera.Position;
	motion.Eye.Rotation =
		glm::normalize(m_Before.Camera.Rotation * glm::inverse(m_Now.Camera.Rotation) * view.Eye.Rotation);
	const Camera &before = m_Before.Camera.Lens, &now = m_Now.Camera.Lens;
	Camera& lens = motion.Eye.Lens;
	lens.FieldOfView = std::clamp(lens.FieldOfView + before.FieldOfView - now.FieldOfView, 1.0f, 179.0f);
	lens.Height = std::max(lens.Height + before.Height - now.Height, 0.001f);
	for (const RenderThing& thing : scene.Things)
		motion.Things.push_back(earlier(m_Before.Things, m_Now.Things, thing.Source, thing.WorldFromLocal));
	for (size_t number = 0; number < scene.Things.size(); number++)
	{
		const RenderThing& thing = scene.Things[number];
		const Seen* const from = thing.Shape ? m_Before.Middles.Find(thing.Source) : nullptr;
		const Seen* const to = from ? m_Now.Middles.Find(thing.Source) : nullptr;
		if (!to)
			continue;
		const auto form = static_cast<size_t>(from - m_Before.Middles.All.data());
		if (thing.Shape != &m_Shapes[form]) // PlaceShapes has left it as it is.
			continue;
		const std::vector<vec3>& was = m_Before.Forms[form].Shape.Positions;
		const std::vector<vec3>& is = m_Now.Forms[static_cast<size_t>(to - m_Now.Middles.All.data())].Shape.Positions;
		std::vector<vec3>& places = motion.Shapes[number] = thing.Shape->Positions;
		for (size_t i = 0; i < places.size(); i++)
			places[i] += was[i] - is[i];
	}
	for (const RenderTerrain& terrain : scene.Terrains)
		motion.Terrains.push_back(earlier(m_Before.Terrains, m_Now.Terrains, terrain.Source, terrain.WorldFromLocal));
	for (RenderParticles& source : scene.Particles)
	{
		// Its particles fly by its own time, which Speed changes and which stands still behind a Pause Menu.
		source.Before = {earlier(m_Before.Particles, m_Now.Particles, source.Source, source.WorldFromLocal), 0};
		const Seen *const from = m_Before.Particles.Find(source.Source), *const to =
																			 m_Now.Particles.Find(source.Source);
		if (!from || !to)
			continue;
		const Time& was = m_Before.Times[static_cast<size_t>(from - m_Before.Particles.All.data())];
		const Time& is = m_Now.Times[static_cast<size_t>(to - m_Now.Particles.All.data())];
		if (was.Round == is.Round && is.Seconds >= 0)
			source.Before.Seconds = is.Seconds - std::max(was.Seconds, 0.0);
	}
	for (const RenderCharacter& character : scene.Characters)
	{
		motion.Characters.push_back(
			earlier(m_Before.Characters, m_Now.Characters, character.Source, character.WorldFromModel));
		std::vector<mat4>& places = motion.Poses.emplace_back(character.Places);
		const Seen *const from = m_Before.Characters.Find(character.Source), *const to = m_Now.Characters.Find(
																				 character.Source);
		if (!from || !to)
			continue;
		const Pose& was = m_Before.Poses[static_cast<size_t>(from - m_Before.Characters.All.data())];
		const Pose& is = m_Now.Poses[static_cast<size_t>(to - m_Now.Characters.All.data())];
		if (was.Joints != is.Joints || was.Places.size() != places.size() || is.Places.size() != places.size())
			continue;
		for (size_t i = 0; i < places.size(); i++)
			places[i] = Earlier(places[i], was.Places[i], is.Places[i]);
	}
}

} // namespace Engine
