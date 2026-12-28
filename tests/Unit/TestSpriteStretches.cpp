// Many sprites are read by several threads. What comes out has to be the same as if one had read them all.
#include "Engine/Assets/AssetDatabase.h"
#include "Engine/Game/EngineTypes.h"
#include "Engine/Render/RenderScene.h"
#include "Engine/World/Transform.h"
#include "Engine/World/World.h"

#include <doctest/doctest.h>

#include <cstring>
#include <format>
#include <random>

using namespace Engine;

TEST_SUITE_BEGIN("SpriteStretches");

namespace
{

struct Crowd
{
	Crowd()
		: Player(Assets)
	{
		AddEngineComponents(Components);
		Content = std::make_unique<World>(Components);
	}
	Entity Put(Entity parent, bool isSprite = true, bool hasPlace = true)
	{
		const Entity entity = Content->Create("Thing", parent);
		const auto share = [&] { return static_cast<float>(Random() % 1000) / 100 - 5; };
		if (hasPlace)
			Content->Add<Transform>(
				entity, {vec3(share(), share(), share()), FromEulerDegrees({share() * 9, share() * 9, share() * 20}),
							vec3(share(), share(), 1.5f)});
		if (isSprite)
			Content->Add<SpriteRenderer>(entity, {.Frame = static_cast<int>(Random() % 50)});
		return entity;
	}
	// Sprites in and beside each other, some of them only there to hold others.
	std::vector<Entity> PutMany(int count, Entity below = Entity::None)
	{
		std::vector<Entity> all;
		for (int i = 0; i < count; i++)
		{
			const size_t near = std::min<size_t>(all.size(), 6);
			const Entity parent = near == 0 || Random() % 3 == 0 ? below : all[all.size() - 1 - Random() % near];
			all.push_back(Put(parent, Random() % 5 != 0, Random() % 7 != 0));
		}
		return all;
	}
	// As one thread does it, one entity after the other. `at`: sprites until here, `order`: all that has a place in the
	// order of the outliner, which meshes and particles have as well.
	void Expect(
		const RenderScene& scene, Entity entity, const mat4& above, bool isRoot, size_t& at, uint32_t& order) const
	{
		mat4 place = above;
		if (const Transform* transform = Content->TryGet<Transform>(entity))
			place = isRoot ? LocalMatrix(*transform) : MultiplyPlaces(above, LocalMatrix(*transform));
		if (const auto* sprite = Content->TryGet<SpriteRenderer>(entity))
		{
			REQUIRE_LT(at, scene.Flats.size());
			const RenderFlat& flat = scene.Flats[at];
			const bool isSame = flat.Source == entity && flat.Sprite == sprite && !flat.Map && flat.Order == order &&
								std::memcmp(&flat.WorldFromLocal, &place, sizeof(mat4)) == 0;
			CHECK_MESSAGE(isSame, "the sprite ", at);
			at++;
			order++;
		}
		if (const auto* renderer = Content->TryGet<MeshRenderer>(entity); renderer && renderer->Mesh)
			order++;
		if (const auto* source = Content->TryGet<ParticleSource>(entity); source && source->Effect)
			order++;
		for (const Entity child : Content->ChildrenOf(entity))
			Expect(scene, child, place, false, at, order);
	}
	void Check(const RenderScene& scene) const
	{
		size_t count = 0;
		uint32_t order = 0;
		for (const Entity root : Content->ChildrenOf(Entity::None))
			Expect(scene, root, mat4(1), true, count, order);
		CHECK_EQ(scene.Flats.size(), count);
	}

	AssetDatabase Assets;
	ComponentRegistry Components;
	std::unique_ptr<World> Content;
	AnimationPlayer Player;
	std::minstd_rand Random{7};
};

} // namespace

TEST_CASE_FIXTURE(Crowd, "Thousands of sprites in each other are where they belong, and in their order")
{
	RenderScene scene;
	const auto gather = [&]
	{
		GatherScene(*Content, Player, scene);
		Check(scene);
	};
	std::vector<Entity> all = PutMany(5000);
	gather();
	CHECK_EQ(scene.Stretches.All().size(), 1);
	// Values are read anew each time, without anybody saying that they are others.
	Content->TryGet<Transform>(all[0]) ? void(Content->TryGet<Transform>(all[0])->Position.x += 3) : void();
	Content->TryGet<Transform>(all[4000]) ? void(Content->TryGet<Transform>(all[4000])->Scale.y = 7) : void();
	gather();
	// What comes, goes and moves in the tree is noticed.
	Content->SetParent(all[100], all[2500]);
	gather();
	Content->Destroy(all[2500]);
	gather();
	PutMany(700, Put(Entity::None));
	gather();
	// The same place in memory may hold another world.
	Crowd other;
	other.Random.seed(99);
	other.PutMany(3000);
	GatherScene(*other.Content, other.Player, scene);
	other.Check(scene);
	gather();
}

TEST_CASE_FIXTURE(Crowd, "Whatever else is among many sprites is found as well")
{
	// Every component there is, once alone and once in a crowd, below a sprite and with sprites below it.
	for (const ComponentType* type : Components.All())
	{
		CAPTURE(type->Name);
		const auto count = [&](bool isCrowded)
		{
			Crowd crowd;
			const std::vector<Entity> before = isCrowded ? crowd.PutMany(1500) : std::vector<Entity>();
			const Entity special = crowd.Put(isCrowded ? before.back() : Entity::None, false);
			if (!crowd.Content->TryGet(special, *crowd.Components.Find(type->Name)))
				crowd.Content->Add(special, *crowd.Components.Find(type->Name));
			if (auto* map = crowd.Content->TryGet<TileMap>(special))
				map->Put({0, 0}, 1);
			if (auto* renderer = crowd.Content->TryGet<MeshRenderer>(special))
				renderer->Mesh = AssetId{5};
			if (auto* source = crowd.Content->TryGet<ParticleSource>(special))
				source->Effect = AssetId{5};
			if (isCrowded)
				crowd.PutMany(1500, special);
			const RenderScene scene = GatherScene(*crowd.Content, crowd.Player);
			CHECK_EQ(scene.Stretches.All().size() >= 1, isCrowded);
			const auto maps = std::ranges::count_if(scene.Flats, [](const RenderFlat& flat) { return flat.Map; });
			if (isCrowded && maps == 0)
				crowd.Check(scene);
			const vec3 at(WorldMatrix(*crowd.Content, special)[3]);
			for (const RenderThing& thing : scene.Things)
				CHECK_LT(glm::distance(vec3(thing.WorldFromLocal[3]), at), 1e-2f * (1 + glm::length(at)));
			for (const RenderLight& light : scene.Lights)
				CHECK_LT(glm::distance(light.Position, at), 1e-2f * (1 + glm::length(at)));
			return std::format("{} {} {} {} {} {} {} {} {}", scene.Things.size(), maps, scene.Particles.size(),
				scene.Terrains.size(), scene.Characters.size(), scene.Lights.size(), scene.Bounces.size(),
				scene.Air.has_value(), WriteJson(ToJson(scene.Background)) + WriteJson(ToJson(scene.Effects)));
		};
		CHECK_EQ(count(true), count(false));
	}
}

TEST_SUITE_END();
