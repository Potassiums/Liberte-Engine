// Files and scripts from before fields and values got other names still work.
#include "Engine/Animation/AnimationGraph.h"
#include "Engine/Assets/Texture.h"
#include "Engine/Core/Image.h"
#include "Engine/Interface/InterfaceComponents.h"
#include "Engine/Particles/ParticleModules.h"
#include "Engine/Particles/ParticleSource.h"
#include "Engine/Render/Components.h"
#include "Engine/Render/SpriteComponents.h"
#include "Engine/World/PrefabBook.h"
#include "Unit/ScriptFixture.h"

#include <algorithm>
#include <format>

using namespace Engine;

TEST_SUITE_BEGIN("FormerNames");

namespace
{

struct Renamed
{
	const Type& What;
	const char* Before;
	const char* Now;
	const char* Value; // Not what it is by itself.
};

const std::vector<Renamed>& AllRenamed()
{
	static const std::vector<Renamed> all = {
		{TypeOf<Camera>(), "PixelsPerMetre", "PixelsPerMeter", "16"},
		{TypeOf<SpriteSheet>(), "PixelsPerMetre", "PixelsPerMeter", "16"},
		{TypeOf<SpriteRenderer>(), "AddsLight", "Additive", "true"},
		{TypeOf<Body>(), "IsFast", "ContinuousCollision", "true"},
		{TypeOf<Picture>(), "Part", "FillAmount", "0.25"},
		{TypeOf<Picture>(), "PartFrom", "FillOrigin", R"("Around")"},
		{TypeOf<Button>(), "IsFirst", "SelectedFirst", "true"},
		{TypeOf<Button>(), "ChosenColor", "HighlightedColor", "[2, 1, 1, 1]"},
		{TypeOf<Button>(), "ChosenScale", "HighlightedScale", "1.5"},
		{TypeOf<Button>(), "ChosenFrame", "HighlightedFrame", "3"},
		{TypeOf<ParticleSource>(), "RemovesEntity", "DestroyWhenFinished", "true"},
		{TypeOf<ParticleEmitter>(), "MovesAlong", "LocalSpace", "true"},
		{TypeOf<ParticleEmitter>(), "RatePerMetre", "RatePerMeter", "5"},
		{TypeOf<ParticleLook>(), "LooksAhead", "AlignToVelocity", "true"},
		{TypeOf<InheritModule>(), "Share", "Amount", R"({"Value": 0.5})"},
		{TypeOf<NoiseModule>(), "Swirls", "SwirlSize", "2"},
		{TypeOf<AttractModule>(), "EndsWithin", "KillRadius", "0.5"},
		{TypeOf<FramesModule>(), "Rounds", "Loops", "4"},
		{TypeOf<CollideModule>(), "With", "CollideWith", R"("Ground")"},
		{TypeOf<CollideModule>(), "Then", "OnCollision", R"("Stay")"},
		{TypeOf<GraphState>(), "StartsAgain", "RestartOnEnter", "false"},
	};
	return all;
}

// With nothing but this field and those that have to be there.
AnyValue Read(const Type& type, const char* name, const char* value)
{
	AnyValue out(type);
	Json json = Json::MakeObject({{name, *ReadJson(value)}});
	for (const Field& field : type.Fields)
		if (field.IsRequired)
			json.Set(field.Name, ToJson(*field.ValueType, static_cast<const std::byte*>(out.Data()) + field.Offset));
	const Result<void> good = FromJson(type, out.Data(), json, type.Name);
	REQUIRE_MESSAGE(good.IsOk(), good.GetError().Describe());
	return out;
}

// Whether something is called that in a file. "Links[0].Opens" is not.
bool Names(const std::string& file, const std::string& name)
{
	return Contains(file, "\"" + name + "\"");
}

// `prefab`: fills the braces, if there are any.
std::string SceneText(const char* entities, const std::string& prefab = {})
{
	std::string text = R"({"format": 1, "kind": "Scene", "versions": {"Body": 1, "Button": 1, "Camera": 1, "Canvas": 1,
		"ParticleSource": 1, "Picture": 1, "SpriteRenderer": 1, "Transform": 1}, "entities": [)" +
					   std::string(entities) + "]}";
	if (const size_t at = text.find("$PREFAB"); at != std::string::npos)
		text.replace(at, 7, prefab);
	return text;
}

} // namespace

TEST_CASE("What has another name now is read by both and written with the new one")
{
	for (const Renamed& renamed : AllRenamed())
	{
		INFO(renamed.What.Name, ".", renamed.Before);
		const AnyValue before = Read(renamed.What, renamed.Before, renamed.Value),
					   now = Read(renamed.What, renamed.Now, renamed.Value);
		CHECK(AreEqual(renamed.What, before.Data(), now.Data()));
		CHECK_FALSE(AreEqual(renamed.What, now.Data(), AnyValue(renamed.What).Data()));
		const Json written = ToJson(renamed.What, before.Data());
		CHECK(written.Find(renamed.Now));
		CHECK_FALSE(written.Find(renamed.Before));
	}
	for (const auto& [before, now] : {std::pair("InItsPlace", "Replace"), {"OnTop", "Overlay"}})
	{
		const AnyValue read = Read(TypeOf<CanvasLink>(), "Opens", std::format("\"{}\"", before).c_str());
		CHECK_EQ(ToJson(TypeOf<CanvasLink>(), read.Data()).Find("Opens")->AsString(), now);
	}
}

TEST_CASE_FIXTURE(Scripted, "An older scene is as it was, and is saved with the new names")
{
	const Result<LoadedScene> scene = LoadScene(Registry, *ReadJson(SceneText(R"(
		{"id": "0000000000000001", "name": "View", "components": {"Camera": {"PixelsPerMetre": 16}}},
		{"id": "0000000000000002", "name": "Glow", "components": {"SpriteRenderer": {"AddsLight": true}}},
		{"id": "0000000000000003", "name": "Menu", "components": {
			"Canvas": {"Links": [{"To": "0000000000000003", "Opens": "OnTop"}, {"Opens": "InItsPlace"}]},
			"Picture": {"Part": 0.25, "PartFrom": "Around"}, "Button": {"IsFirst": true, "ChosenScale": 1.5}}})")),
		"Old.scene");
	REQUIRE_MESSAGE(scene.IsOk(), scene.GetError().Describe());
	CHECK(scene->Problems.empty());
	const World& world = *scene->Content;
	CHECK_EQ(world.TryGet<Camera>(world.Find({1}))->PixelsPerMeter, 16);
	CHECK(world.TryGet<SpriteRenderer>(world.Find({2}))->Additive);
	const Entity menu = world.Find({3});
	CHECK_EQ(world.TryGet<Canvas>(menu)->Links[0].Opens, CanvasOpening::Overlay);
	CHECK_EQ(world.TryGet<Canvas>(menu)->Links[1].Opens, CanvasOpening::Replace);
	CHECK_EQ(world.TryGet<Picture>(menu)->FillAmount, 0.25f);
	CHECK_EQ(world.TryGet<Picture>(menu)->FillOrigin, PicturePart::Around);
	CHECK(world.TryGet<Button>(menu)->SelectedFirst);
	CHECK_EQ(world.TryGet<Button>(menu)->HighlightedScale, 1.5f);

	const std::string saved = WriteJson(SaveScene(world));
	for (const Renamed& renamed : AllRenamed())
		CHECK_FALSE_MESSAGE(Names(saved, renamed.Before), renamed.Before);
	CHECK(Names(saved, "Overlay"));
	CHECK_FALSE(Names(saved, "OnTop"));
}

TEST_CASE_FIXTURE(Scripted, "What is different about an older copy of a prefab stays its own under the new names")
{
	World content(Registry);
	const Entity menu = content.Create("Menu", Entity::None, World::AtEnd, {0x10});
	content.Add(menu, Transform());
	content.Add(menu, Canvas{.Links = {{.To = {0x10}}}});
	content.Add(menu, Button());
	content.Add(menu, Body{.ContinuousCollision = true});
	const AssetId prefab = WritePrefab("Menu", content);
	PrefabBook prefabs(Registry, Assets);
	// The prefab says the same of the Body: that this copy says it too is only remembered.
	const std::string text = SceneText(R"({"id": "00000000000a0000", "name": "Menu", "prefab": "$PREFAB", "changed": {
		"Canvas": {"Links[0].Opens": "OnTop"}, "Button": {"IsFirst": true, "ChosenColor": [2, 1, 1, 1]},
		"Body": {"IsFast": true}}})",
		prefab.ToText());
	const Result<LoadedScene> scene = LoadScene(Registry, *ReadJson(text), "Old.scene", &prefabs);
	REQUIRE_MESSAGE(scene.IsOk(), scene.GetError().Describe());
	CHECK(scene->Problems.empty());
	const World& world = *scene->Content;
	const Entity copy = world.Find({0xa0000});
	CHECK_EQ(world.TryGet<Canvas>(copy)->Links[0].Opens, CanvasOpening::Overlay);
	CHECK(world.TryGet<Button>(copy)->SelectedFirst);
	CHECK_EQ(world.TryGet<Button>(copy)->HighlightedColor, vec4(2, 1, 1, 1));
	CHECK(world.TryGet<Body>(copy)->ContinuousCollision);

	const Json saved = SaveScene(world);
	const Json* const changed = saved.Find("entities")->AsArray()[0].Find("changed");
	REQUIRE(changed);
	CHECK_EQ(WriteJson(*changed->Find("Canvas"), JsonStyle::Compact), R"({"Links[0].Opens":"Overlay"})");
	CHECK_EQ(WriteJson(*changed->Find("Button"), JsonStyle::Compact),
		R"({"SelectedFirst":true,"HighlightedColor":[2,1,1,1]})");
	CHECK_EQ(WriteJson(*changed->Find("Body"), JsonStyle::Compact), R"({"ContinuousCollision":true})");
}

TEST_CASE_FIXTURE(Scripted, "Older effects and sheets are read, and saved with the new names")
{
	REQUIRE(WriteTextFile(Folder / "Old.particles",
		R"({"format": 1, "kind": "ParticleEffect", "version": 1, "particleeffect": {"Emitters": [{"Name": "Sparks",
			"MovesAlong": true, "RatePerMetre": 5, "Look": {"Kind": "Mesh", "LooksAhead": true},
			"Start": [{"Kind": "Inherit", "Values": {"Share": {"Value": 0.5}}}],
			"Update": [{"Kind": "Noise", "Values": {"Swirls": 2}}, {"Kind": "Attract", "Values": {"EndsWithin": 0.5}},
				{"Kind": "Frames", "Values": {"OverLife": true, "Rounds": 4}},
				{"Kind": "Collide", "Values": {"With": "Ground", "Then": "Stay"}}]}]}})"));
	REQUIRE(SavePng(Folder / "Tiles.png", Image(32, 16)));
	for (const Error& problem : Assets.Refresh())
		FAIL_CHECK(problem.Describe());

	const AssetId sparks = Assets.FindFile("Old.particles")->Id;
	const Result<AnyValue> effect = Assets.ReadValues(sparks);
	REQUIRE_MESSAGE(effect.IsOk(), effect.GetError().Describe());
	const ParticleEmitter& emitter = static_cast<const ParticleEffect*>(effect->Data())->Emitters.at(0);
	CHECK(emitter.LocalSpace);
	CHECK_EQ(emitter.RatePerMeter, 5);
	CHECK(emitter.Look.AlignToVelocity);
	// What the editor and the renderer look for in the values of a module are the new names.
	CHECK_EQ(
		WriteJson(emitter.Update.at(3).Values, JsonStyle::Compact), R"({"CollideWith":"Ground","OnCollision":"Stay"})");
	REQUIRE(Assets.WriteValues(sparks, *effect));
	const std::string saved = *ReadTextFile(Folder / "Old.particles");
	for (const Renamed& renamed : AllRenamed())
		CHECK_FALSE_MESSAGE(Names(saved, renamed.Before), renamed.Before);
	for (const char* name : {"Amount", "SwirlSize", "KillRadius", "CollideWith", "OnCollision", "AlignToVelocity"})
		CHECK_MESSAGE(Names(saved, name), name);

	const AssetId tiles = Assets.FindFile("Tiles.png")->Id;
	const auto perMeter = [&]
	{ return static_cast<const TextureSettings*>(Assets.ReadValues(tiles)->Data())->Sheet.PixelsPerMeter; };
	AnyValue settings = Assets.ReadValues(tiles).Take();
	static_cast<TextureSettings*>(settings.Data())->Sheet.PixelsPerMeter = 16;
	REQUIRE(Assets.WriteValues(tiles, settings));
	std::string notes = *ReadTextFile(Folder / "Tiles.png.asset");
	const size_t at = notes.find("PixelsPerMeter");
	REQUIRE_NE(at, std::string::npos);
	REQUIRE(WriteTextFile(Folder / "Tiles.png.asset", notes.replace(at, 14, "PixelsPerMetre")));
	CHECK(Assets.Refresh().empty());
	CHECK_EQ(perMeter(), 16);
}

TEST_CASE_FIXTURE(Scripted, "Older scripts reach fields by the names that these had")
{
	const Entity thing = PutText(R"(
		local Thing = {}
		function Thing:Create()
			self.Entity.Picture.Part = self.Entity.Picture.Part / 2
			self.Entity:Add("Button", { IsFirst = true, ChosenScale = 1.5 })
		end
		return Thing)");
	Scene.Add(thing, Picture{.FillAmount = 0.5f});
	Play();
	Step();
	ExpectNoProblems();
	const World& game = Game->Content();
	CHECK_EQ(game.TryGet<Picture>(Playing(thing))->FillAmount, 0.25f);
	REQUIRE(game.TryGet<Button>(Playing(thing)));
	CHECK(game.TryGet<Button>(Playing(thing))->SelectedFirst);
	CHECK_EQ(game.TryGet<Button>(Playing(thing))->HighlightedScale, 1.5f);
	CHECK_EQ(Run("return World.Find('Thing').Picture.Part").AsReal(), 0.25);
	CHECK_EQ(Run("return World.Find('Thing').Picture.FillAmount").AsReal(), 0.25);
}

TEST_SUITE_END();
