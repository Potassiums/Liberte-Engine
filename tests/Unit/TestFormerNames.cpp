// Files and scripts from before fields and values got other names still work.
#include "Engine/Animation/AnimationGraph.h"
#include "Engine/Assets/Material.h"
#include "Engine/Assets/Texture.h"
#include "Engine/Audio/AudioComponents.h"
#include "Engine/Audio/Sound.h"
#include "Engine/Core/Image.h"
#include "Engine/Interface/InterfaceComponents.h"
#include "Engine/Network/GameNetwork.h"
#include "Engine/Particles/ParticleModules.h"
#include "Engine/Particles/ParticleSource.h"
#include "Engine/Render/Components.h"
#include "Engine/Render/GlobalIllumination.h"
#include "Engine/Render/SpriteComponents.h"
#include "Engine/Terrain/Terrain.h"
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
		{TypeOf<RigidBody>(), "IsFast", "ContinuousCollision", "true"},
		{TypeOf<RigidBody>(), "CanTurn", "CanRotate", "false"},
		{TypeOf<Joint>(), "Other", "ConnectedBody", R"("0000000000000005")"},
		{TypeOf<Joint>(), "OtherPosition", "ConnectedAnchor", "[0, 1, 0]"},
		{TypeOf<Joint>(), "Least", "Min", "-20"},
		{TypeOf<Joint>(), "Most", "Max", "20"},
		{TypeOf<Joint>(), "Collides", "EnableCollision", "true"},
		{TypeOf<Box>(), "Fits", "SizeToContent", R"("Both")"},
		{TypeOf<Box>(), "Turn", "Rotation", "45"},
		{TypeOf<Stack>(), "Spread", "Distribute", R"("Apart")"},
		{TypeOf<Sky>(), "Turn", "Rotation", "45"},
		{TypeOf<Material>(), "Metalness", "Metallic", "1"},
		{TypeOf<Material>(), "CutoutLevel", "AlphaCutoff", "0.25"},
		{TypeOf<Material>(), "Turn", "Rotation", "45"},
		{TypeOf<Terrain>(), "Ground", "TerrainData", R"("0000000000000005")"},
		{TypeOf<SoundSettings>(), "Reading", "LoadType", R"("Streamed")"},
		{TypeOf<AudioSettings>(), "MostSounds", "MaxSounds", "16"},
		{TypeOf<NetworkSettings>(), "MostMembers", "MaxMembers", "16"},
		{TypeOf<Picture>(), "Part", "FillAmount", "0.25"},
		{TypeOf<Picture>(), "PartFrom", "FillOrigin", R"("Around")"},
		{TypeOf<Button>(), "IsFirst", "SelectedFirst", "true"},
		{TypeOf<Button>(), "ChosenColor", "HighlightedColor", "[2, 1, 1, 1]"},
		{TypeOf<Button>(), "ChosenScale", "HighlightedScale", "1.5"},
		{TypeOf<Button>(), "ChosenFrame", "HighlightedFrame", "3"},
		{TypeOf<ParticleSource>(), "RemovesEntity", "DestroyWhenFinished", "true"},
		{TypeOf<ParticleEmitter>(), "MovesAlong", "LocalSpace", "true"},
		{TypeOf<ParticleEmitter>(), "RatePerMetre", "RatePerMeter", "5"},
		{TypeOf<ParticleEmitter>(), "MostParticles", "MaxParticles", "5"},
		{TypeOf<ParticleNumber>(), "Most", "Max", "5"},
		{TypeOf<ParticleVector>(), "Most", "Max", "[0, 5, 0]"},
		{TypeOf<ParticleColor>(), "Most", "Max", "[0, 5, 0, 1]"},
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

// Whether a field or a component is, as opposed to a value: particles still collide with the "Ground".
bool HasField(const std::string& file, const std::string& name)
{
	return Contains(file, "\"" + name + "\":");
}

// `prefab`: fills the braces, if there are any.
std::string SceneText(const char* entities, const std::string& prefab = {})
{
	std::string text = R"({"format": 1, "kind": "Scene", "versions": {"Body": 1, "Box": 1, "Button": 1, "Camera": 1,
		"Canvas": 1, "Joint": 1, "Label": 1, "ParticleSource": 1, "Picture": 1, "PostEffects": 1, "SpriteRenderer": 1,
		"Transform": 1}, "entities": [)" +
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
	const auto rewritten = [](const Type& type, const char* field, const char* value)
	{ return ToJson(type, Read(type, field, std::format("\"{}\"", value).c_str()).Data()).Find(field)->AsString(); };
	CHECK_EQ(rewritten(TypeOf<CanvasLink>(), "Opens", "InItsPlace"), "Replace");
	CHECK_EQ(rewritten(TypeOf<CanvasLink>(), "Opens", "OnTop"), "Overlay");
	CHECK_EQ(rewritten(TypeOf<SoundSettings>(), "LoadType", "Held"), "InMemory");
	CHECK_EQ(rewritten(TypeOf<GlobalIllumination>(), "Mode", "Live"), "RealTime");
}

TEST_CASE_FIXTURE(Scripted, "An older scene is as it was, and is saved with the new names")
{
	const Result<LoadedScene> scene = LoadScene(Registry, *ReadJson(SceneText(R"(
		{"id": "0000000000000001", "name": "View", "components": {"Camera": {"PixelsPerMetre": 16}}},
		{"id": "0000000000000002", "name": "Glow", "components": {"SpriteRenderer": {"AddsLight": true}}},
		{"id": "0000000000000003", "name": "Menu", "components": {
			"Canvas": {"Links": [{"To": "0000000000000003", "Opens": "OnTop"}, {"Opens": "InItsPlace"}]},
			"Picture": {"Part": 0.25, "PartFrom": "Around"}, "Button": {"IsFirst": true, "ChosenScale": 1.5},
			"Label": {"Text": "Start"}, "Box": {"Fits": "Both", "Turn": 45}}},
		{"id": "0000000000000004", "name": "Look", "components": {"PostEffects": {"Bloom": 0.5}}},
		{"id": "0000000000000005", "name": "Door", "components": {
			"Body": {"Mass": 5, "CanTurn": false}, "Joint": {"HasLimits": true, "Least": -20, "Most": 30}}})")),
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
	CHECK_EQ(world.TryGet<Label>(menu)->Text, "Start");
	CHECK_EQ(world.TryGet<Box>(menu)->SizeToContent, BoxFit::Both);
	CHECK_EQ(world.TryGet<Box>(menu)->Rotation, 45);
	CHECK_EQ(world.TryGet<PostProcessing>(world.Find({4}))->Bloom, 0.5f);
	const Entity door = world.Find({5});
	CHECK_EQ(world.TryGet<RigidBody>(door)->Mass, 5);
	CHECK_FALSE(world.TryGet<RigidBody>(door)->CanRotate);
	CHECK_EQ(world.TryGet<Joint>(door)->Min, -20);
	CHECK_EQ(world.TryGet<Joint>(door)->Max, 30);

	const std::string saved = WriteJson(SaveScene(world));
	for (const Renamed& renamed : AllRenamed())
		CHECK_FALSE_MESSAGE(HasField(saved, renamed.Before), renamed.Before);
	for (const char* name : {"Overlay", "RigidBody", "Image", "Text", "PostProcessing"})
		CHECK_MESSAGE(Names(saved, name), name);
	for (const char* name : {"OnTop", "Body", "Picture", "Label", "PostEffects"})
		CHECK_FALSE_MESSAGE(Names(saved, name), name);
}

TEST_CASE_FIXTURE(Scripted, "What is different about an older copy of a prefab stays its own under the new names")
{
	World content(Registry);
	const Entity menu = content.Create("Menu", Entity::None, World::AtEnd, {0x10});
	content.Add(menu, Transform());
	content.Add(menu, Canvas{.Links = {{.To = {0x10}}}});
	content.Add(menu, Button());
	content.Add(menu, RigidBody{.ContinuousCollision = true});
	content.Add(menu, Picture());
	content.Add(menu, Label());
	const AssetId prefab = WritePrefab("Menu", content);
	PrefabBook prefabs(Registry, Assets);
	// The prefab says the same of the RigidBody: that this copy says it too is only remembered.
	const std::string text = SceneText(R"({"id": "00000000000a0000", "name": "Menu", "prefab": "$PREFAB", "changed": {
		"Canvas": {"Links[0].Opens": "OnTop"}, "Button": {"IsFirst": true, "ChosenColor": [2, 1, 1, 1]},
		"Body": {"IsFast": true, "CanTurn": false}, "Picture": {"Part": 0.25}, "Label": {"Text": "Start"}}})",
		prefab.ToText());
	const Result<LoadedScene> scene = LoadScene(Registry, *ReadJson(text), "Old.scene", &prefabs);
	REQUIRE_MESSAGE(scene.IsOk(), scene.GetError().Describe());
	CHECK(scene->Problems.empty());
	const World& world = *scene->Content;
	const Entity copy = world.Find({0xa0000});
	CHECK_EQ(world.TryGet<Canvas>(copy)->Links[0].Opens, CanvasOpening::Overlay);
	CHECK(world.TryGet<Button>(copy)->SelectedFirst);
	CHECK_EQ(world.TryGet<Button>(copy)->HighlightedColor, vec4(2, 1, 1, 1));
	CHECK(world.TryGet<RigidBody>(copy)->ContinuousCollision);
	CHECK_FALSE(world.TryGet<RigidBody>(copy)->CanRotate);
	CHECK_EQ(world.TryGet<Picture>(copy)->FillAmount, 0.25f);
	CHECK_EQ(world.TryGet<Label>(copy)->Text, "Start");

	const Json saved = SaveScene(world);
	const Json* const changed = saved.Find("entities")->AsArray()[0].Find("changed");
	REQUIRE(changed);
	CHECK_EQ(WriteJson(*changed->Find("Canvas"), JsonStyle::Compact), R"({"Links[0].Opens":"Overlay"})");
	CHECK_EQ(WriteJson(*changed->Find("Button"), JsonStyle::Compact),
		R"({"SelectedFirst":true,"HighlightedColor":[2,1,1,1]})");
	CHECK_EQ(WriteJson(*changed->Find("RigidBody"), JsonStyle::Compact),
		R"({"ContinuousCollision":true,"CanRotate":false})");
	CHECK_EQ(WriteJson(*changed->Find("Image"), JsonStyle::Compact), R"({"FillAmount":0.25})");
	CHECK_EQ(WriteJson(*changed->Find("Text"), JsonStyle::Compact), R"({"Text":"Start"})");
}

TEST_CASE_FIXTURE(Scripted, "Older effects and sheets are read, and saved with the new names")
{
	REQUIRE(WriteTextFile(Folder / "Old.particles",
		R"({"format": 1, "kind": "ParticleEffect", "version": 1, "particleeffect": {"Emitters": [{"Name": "Sparks",
			"MovesAlong": true, "RatePerMetre": 5, "MostParticles": 9, "Look": {"Kind": "Mesh", "LooksAhead": true},
			"Start": [{"Kind": "Inherit", "Values": {"Share": {"Kind": "Random", "Value": 0.5, "Most": 0.75}}}],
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
	CHECK_EQ(emitter.MaxParticles, 9);
	CHECK(emitter.Look.AlignToVelocity);
	// What the editor and the renderer look for in the values of a module are the new names.
	CHECK_EQ(
		WriteJson(emitter.Update.at(3).Values, JsonStyle::Compact), R"({"CollideWith":"Ground","OnCollision":"Stay"})");
	CHECK_EQ(WriteJson(emitter.Start.at(0).Values, JsonStyle::Compact),
		R"({"Amount":{"Kind":"Random","Value":0.5,"Max":0.75}})");
	REQUIRE(Assets.WriteValues(sparks, *effect));
	const std::string saved = *ReadTextFile(Folder / "Old.particles");
	for (const Renamed& renamed : AllRenamed())
		CHECK_FALSE_MESSAGE(HasField(saved, renamed.Before), renamed.Before);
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
			self.Entity:Add("Body", { CanTurn = false })
			self.Entity:Add("Joint"):Change{ HasLimits = true, Least = -20, Most = 30 }
			self.Entity.Body.Mass = 5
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
	REQUIRE(game.TryGet<RigidBody>(Playing(thing)));
	CHECK_FALSE(game.TryGet<RigidBody>(Playing(thing))->CanRotate);
	CHECK_EQ(game.TryGet<RigidBody>(Playing(thing))->Mass, 5);
	CHECK_EQ(game.TryGet<Joint>(Playing(thing))->Max, 30);
	CHECK_EQ(Run("return World.Find('Thing').Picture.Part").AsReal(), 0.25);
	CHECK_EQ(Run("return World.Find('Thing').Image.FillAmount").AsReal(), 0.25);
	CHECK(Run("return World.Find('Thing'):Has('Body') and World.Find('Thing'):Has('RigidBody')").AsBool());
}

TEST_SUITE_END();
