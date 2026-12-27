#include "Engine/Particles/ParticleSource.h"

#include "Engine/Assets/AssetDatabase.h"
#include "Engine/Particles/ParticleEffect.h"
#include "Engine/Particles/ParticleProgram.h"
#include "Engine/World/World.h"

#include <algorithm>

namespace Engine
{

void Describe(StructBuilder<ParticleParameterValue>& type)
{
	type.Name("ParticleParameterValue")
		.Note("As in [\"Rate\", 40], for a vector [\"Wind\", 1, 0, 2], and for a color [\"Tint\", 1, 0.5, 0, 1]")
		.Row();
	type.Field(
		"Name", &ParticleParameterValue::Name, {.Note = "The name of a parameter of the effect", .IsRequired = true});
	type.Field("X", &ParticleParameterValue::X, {.Note = "The value of a number, or the red of a color"});
	type.Field("Y", &ParticleParameterValue::Y, {.Note = "The green of a color"});
	type.Field("Z", &ParticleParameterValue::Z, {.Note = "The blue of a color"});
	type.Field("W", &ParticleParameterValue::W, {.Note = "The opacity of a color"});
}

void Describe(StructBuilder<ParticleSource>& type)
{
	type.Name("ParticleSource").Note("Plays a particle effect at the entity's position: fire, smoke, sparks");
	type.Field("Effect", &ParticleSource::Effect, {.AssetKind = ParticleEffect::s_AssetKind});
	type.Field("IsPlaying", &ParticleSource::IsPlaying,
		{.Note = "In a scene: it plays from the start of the game. In a game: turning it on starts the effect, and "
				 "turning it off stops new particles, while existing ones continue. When the whole effect is over, it "
				 "turns itself off"});
	type.Field("Speed", &ParticleSource::Speed, {.Note = "The playback speed. 0 pauses it", .Min = 0, .Max = 100});
	type.Field("Start", &ParticleSource::Start,
		{.Note = "The start time in the effect, so that a fire is already burning and several fires do not flicker in "
				 "sync",
			.Unit = "s",
			.Min = 0,
			.Max = 60});
	type.Field("Seed", &ParticleSource::Seed,
		{.Note = "The seed for random values: the same number gives the same particles. 0: a different one for each "
				 "entity"});
	type.Field("Layer", &ParticleSource::Layer,
		{.Note = "Among sprites: a higher one is drawn over a lower one, regardless of their positions"});
	type.Field("DestroyWhenFinished", &ParticleSource::DestroyWhenFinished,
		{.Note = "When the effect is over, the entity is removed with everything below it: for effects that are "
				 "spawned by a script",
			.FormerName = "RemovesEntity"});
	type.Field("Parameters", &ParticleSource::Parameters,
		{.Note = "The parameters of its Effect that differ from the effect's defaults. Meant to be changed while the "
				 "game is running",
			.KeyedBy = "Name",
			.IsSet = true});
}

void StepParticles(World& world, AssetDatabase& assets, double seconds)
{
	std::vector<Entity> over;
	world.Each<ParticleSource>(
		[&](Entity entity, ParticleSource& source)
		{
			if (source.Seconds < 0 || std::exchange(source.BeginsAgain, false))
			{
				source.Seconds = static_cast<double>(source.Start);
				source.BeganAt = 0;
				source.EndedAt = source.IsPlaying ? std::numeric_limits<double>::infinity() : 0;
				source.WasPlaying = source.IsPlaying;
				source.Round++;
			}
			else if (source.IsPlaying != source.WasPlaying)
			{
				(source.IsPlaying ? source.BeganAt : source.EndedAt) = source.Seconds;
				if (source.IsPlaying)
					source.EndedAt = std::numeric_limits<double>::infinity();
				source.WasPlaying = source.IsPlaying;
			}
			source.Seconds += seconds * static_cast<double>(source.Speed);
			if (!source.Effect || (!source.IsPlaying && !source.DestroyWhenFinished))
				return;
			const Result<std::shared_ptr<const ParticleEffect>> effect = assets.Load<ParticleEffect>(source.Effect);
			if (!effect) // The renderer says so.
				return;
			const ParticleSpan span = SpanOf(**effect, source.Parameters);
			const double madeUntil = std::min(source.EndedAt, source.BeganAt + span.Emission);
			if (source.Seconds < madeUntil + span.Life)
				return;
			source.IsPlaying = source.WasPlaying = false;
			source.EndedAt = madeUntil;
			// One that was never played is not over.
			if (source.DestroyWhenFinished && madeUntil > source.BeganAt)
				over.push_back(entity);
		});
	for (const Entity entity : over)
		if (world.IsAlive(entity)) // It may have been below another one.
			world.Destroy(entity);
}

} // namespace Engine
