#include "Engine/Animation/SpriteAnimator.h"

#include "Engine/Animation/MotionEvents.h"
#include "Engine/Assets/AssetDatabase.h"
#include "Engine/Assets/Texture.h"
#include "Engine/Core/Log.h"
#include "Engine/Render/SpriteComponents.h"
#include "Engine/World/World.h"

#include <cassert>
#include <cmath>

namespace Engine
{

void Describe(StructBuilder<SpriteAnimator>& type)
{
	type.Name("SpriteAnimator")
		.Note("Plays the clips of the texture of the SpriteRenderer on the same entity, while the game is running");
	type.Field("Playing", &SpriteAnimator::Playing,
		{.Note = "The name of a clip in the texture's Sheet. Another name starts that clip. Empty: no animation"});
	type.Field("Speed", &SpriteAnimator::Speed, {.Note = "1: the clip's Rate. 0 pauses it", .Min = 0});
	type.Field("Start", &SpriteAnimator::Start,
		{.Note = "The start time in the first clip, so that several torches do not flicker in sync",
			.Unit = "s",
			.Min = 0});
}

void AddSpriteAnimator(ComponentRegistry& components)
{
	[[maybe_unused]] const bool isAdded = components.Add<SpriteAnimator>().IsOk();
	assert(isAdded);
}

const Texture* SpritePlayer::GetTexture(AssetId id)
{
	const auto [found, isNew] = m_Textures.try_emplace(id);
	if (isNew)
		if (Result<std::shared_ptr<const Texture>> loaded = m_Assets.Load<Texture>(id))
			found->second = loaded.Take();
	return found->second.get();
}

// Up to this place of the clip, which may be several rounds ahead: a frame that is passed over counts as seen.
static void TellEvents(SpriteAnimator& animator, const SpriteClip& clip, int to, uint64_t step)
{
	const auto count = static_cast<int>(clip.Frames.size());
	if (!clip.Loops)
		to = std::min(to, count - 1);
	for (int place = std::max(animator.Told + 1, to - 1000); !clip.Events.empty() && place <= to; place++)
		for (const SpriteClipEvent& event : clip.Events)
			if (event.At == place % count)
				animator.Events.push_back({event.Name, clip.Name, step});
	ForgetOldEvents(animator.Events, step);
	animator.Told = to;
}

void SpritePlayer::Advance(World& world, float seconds, uint64_t step)
{
	if (m_Revision != m_Assets.Revision())
	{
		m_Revision = m_Assets.Revision();
		m_Textures.clear();
		m_Said.clear();
	}
	world.Each<SpriteAnimator>(
		[&](Entity entity, SpriteAnimator& animator)
		{
			auto* sprite = world.TryGet<SpriteRenderer>(entity);
			const Texture* texture = sprite && !animator.Playing.empty() ? GetTexture(sprite->Texture) : nullptr;
			if (!texture)
				return;
			const SpriteSheet& sheet = texture->Settings.Sheet;
			const SpriteClip* clip = sheet.Find(animator.Playing);
			if (!clip)
			{
				std::string said = std::format("{}: the Sheet of its texture has no clip with the name \"{}\"",
					world.NameOf(entity), animator.Playing);
				if (m_Said.insert(said).second)
					Log::Warning("Animation", "{}", said);
				return;
			}
			if (animator.Began != animator.Playing)
			{
				animator.Began = animator.Playing;
				animator.Seconds = animator.HasBegun ? 0 : animator.Start;
				animator.HasBegun = true;
				animator.HasEnded = false;
				animator.Told = clip->PlaceAt(animator.Seconds) - 1;
			}
			else
				animator.Seconds += seconds * animator.Speed;
			// What is left of the time counts for the next clip. A chain of clips that lead back to the first one may
			// be shorter than a step, so there is an end to it.
			for (int i = 0; i < 16 && !clip->Loops && animator.Seconds * clip->Rate + 1e-3f >= clip->Frames.size(); i++)
			{
				TellEvents(animator, *clip, clip->PlaceAt(animator.Seconds), step);
				const SpriteClip* next = sheet.Find(clip->Next);
				if (!next)
				{
					animator.HasEnded = true;
					break;
				}
				animator.Seconds = std::max(animator.Seconds - clip->Seconds(), 0.0f);
				animator.Playing = animator.Began = next->Name;
				animator.Told = -1;
				clip = next;
			}
			TellEvents(animator, *clip, clip->PlaceAt(animator.Seconds), step);
			if (clip->Loops)
			{
				const float left = std::fmod(animator.Seconds, clip->Seconds());
				animator.Told -= static_cast<int>(std::lround((animator.Seconds - left) * clip->Rate));
				animator.Seconds = left;
			}
			else
				animator.Seconds = std::min(animator.Seconds, clip->Seconds()); // Or it would grow for hours.
			sprite->Frame = clip->FrameAt(animator.Seconds);
		});
	// After an hour from the beginning, or its steps would get coarse.
	world.Each<TileMap>([&](Entity, TileMap& map) { map.Seconds = std::fmod(map.Seconds + seconds, 3600.0f); });
}

} // namespace Engine
