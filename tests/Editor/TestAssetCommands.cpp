#include "Editor/CountedAssets.h"
#include "Editor/SessionFixture.h"
#include "Engine/Assets/BuiltIn.h"
#include "Engine/Assets/Material.h"
#include "Engine/Assets/Mesh.h"
#include "Engine/Assets/Model.h"
#include "Engine/Core/File.h"
#include "Engine/Render/Components.h"
#include "TemporaryFolder.h"

#include <doctest/doctest.h>

#include <array>
#include <format>

using namespace Engine;
using namespace Engine::Editor;

namespace
{

struct AssetFixture : SessionFixture
{
	AssetFixture()
		: Game(std::filesystem::weakly_canonical(Temporary / "Game")),
		  Source(std::filesystem::weakly_canonical(Temporary / "Downloads"))
	{
		std::filesystem::create_directories(Source);
		std::filesystem::copy(PathFromUtf8(TESTS_FOLDER) / "Assets/Showcase", Source / "Showcase",
			std::filesystem::copy_options::recursive);
		REQUIRE(SavePng(Source / "Red.png", Image(2, 1)).IsOk());
		Run("Project.Create", Text({{"Folder", PathToUtf8(Game)}}));
	}
	static std::string Text(std::initializer_list<std::pair<const char*, Json>> members)
	{
		Json out = Json::MakeObject();
		for (const auto& [name, value] : members)
			out.Set(name, value);
		return WriteJson(out);
	}
	using SessionFixture::Text;
	std::string ImportArguments(std::string_view file, std::string_view folder = "", bool overwrite = false) const
	{
		return Text({{"Files", Json::MakeArray({PathToUtf8(Source / PathFromUtf8(file))})}, {"Folder", folder},
			{"Overwrite", overwrite}});
	}
	// The id of the first asset an answer names.
	static std::string First(const Json& answer)
	{
		return answer.Find("Assets")->AsArray().at(0).Find("Asset")->AsString();
	}
	std::string Listed(std::string_view arguments) { return First(Run("Asset.List", arguments)); }
	Json Values(const std::string& id)
	{
		return *Run("Asset.Read", With(R"({"Assets": [$1]})", {id})).Find("Assets")->AsArray()[0].Find("Values");
	}

	Tests::TemporaryFolder Temporary;
	std::filesystem::path Game, Source;
};

} // namespace

TEST_SUITE_BEGIN("AssetCommands");

TEST_CASE_FIXTURE(AssetFixture, "A model is imported with the files it needs, and placed as one step")
{
	const Json imported = Run("Asset.Import", ImportArguments("Showcase/Showcase.gltf", "Models/Showcase"));
	CHECK(imported.Find("Problems")->AsArray().empty());
	const Json& model = imported.Find("Assets")->AsArray()[0];
	CHECK_EQ(model.Find("Path")->AsString(), "Models/Showcase/Showcase.gltf");
	CHECK_GT(model.Find("Parts")->AsArray().size(), 20);
	CHECK(std::filesystem::exists(Game / "Models/Showcase/Showcase.bin"));
	CHECK(std::filesystem::exists(Game / "Models/Showcase/TileColor.png"));
	const std::string id = First(imported);

	const Json read = Run("Asset.Read", With(R"({"Assets": [$1]})", {id}));
	const Json& facts = *read.Find("Assets")->AsArray()[0].Find("Facts");
	const Json placed = Run("Model.Place", With(R"({"Model": $1, "Name": "Hall", "Position": [0, 2, 0]})", {id}));
	const std::string hall = placed.Find("Entity")->AsString();
	CHECK_EQ(facts.Find("Entities")->AsInteger(), Editor->Scene().Count());
	CHECK_LT(
		facts.Find("Box")->Find("Min")->AsArray()[0].AsReal(), facts.Find("Box")->Find("Max")->AsArray()[0].AsReal());
	CHECK_EQ(Get<Transform>(hall).Position, vec3(0, 2, 0));
	CHECK_EQ(Editor->Scene().ChildrenOf(Entity::None).size(), 1);
	CHECK_GT(Run("Entity.Find", R"({"Components": ["SpotLight"]})").Find("Count")->AsInteger(), 0);
	CHECK_GT(Run("Entity.Find", R"({"Components": ["MeshRenderer"]})").Find("Count")->AsInteger(), 10);
	Run("Edit.Undo");
	CHECK_EQ(Editor->Scene().Count(), 0);
	Run("Edit.Redo");

	// The same again changes nothing; another file of the same name needs a yes.
	CHECK_EQ(First(Run("Asset.Import", ImportArguments("Showcase/Showcase.gltf", "Models/Showcase"))), id);
	REQUIRE(WriteTextFile(Source / "Showcase/Showcase.bin", "other").IsOk());
	CHECK_EQ(FailureOf("Asset.Import", ImportArguments("Showcase/Showcase.gltf", "Models/Showcase")),
		"Models/Showcase/Showcase.bin: already exists and is a different file. Overwrite: true replaces it");
	CHECK_EQ(std::filesystem::file_size(Game / "Models/Showcase/Showcase.bin") > 100, true);
}

TEST_CASE_FIXTURE(AssetFixture, "What cannot be imported is explained, and nothing is copied")
{
	CHECK_EQ(FailureOf("Asset.Import", R"({"Files": ["C:/no/such.png"]})"), "C:/no/such.png: there is no such file");
	REQUIRE(WriteTextFile(Source / "Notes.txt", "hello").IsOk());
	CHECK(FailureOf("Asset.Import", ImportArguments("Notes.txt")).find("its name has to end in .gltf, .glb") !=
		  std::string::npos);
	CHECK(FailureOf("Asset.Import", ImportArguments("Red.png", "../Elsewhere")) != "no error");
	CHECK(
		FailureOf("Asset.Import", ImportArguments("Red.png", ".Hidden")).find("start with a dot") != std::string::npos);
	CHECK_FALSE(std::filesystem::exists(Game / ".Hidden"));
	Run("Asset.Import", ImportArguments("Red.png"));
	CHECK(FailureOf("Asset.Import", Text({{"Files", Json::MakeArray({PathToUtf8(Game / "Red.png")})}}))
			  .find("is already in the project") != std::string::npos);

	// One that lacks a picture comes nevertheless, and one that is broken as well: both are told.
	std::filesystem::remove(Source / "Showcase/TileColor.png");
	const Json imported = Run("Asset.Import", ImportArguments("Showcase/Showcase.gltf", "A"));
	CHECK(imported.Find("Problems")->AsArray()[0].Find("Message")->AsString().find("needs TileColor.png") !=
		  std::string::npos);
	REQUIRE(WriteTextFile(Source / "Broken.glb", "{").IsOk());
	CHECK(FailureOf("Asset.Import", ImportArguments("Broken.glb", "B")) != "no error");
	CHECK_FALSE(std::filesystem::exists(Game / "B"));
	SessionFixture withoutProject;
	CHECK(withoutProject.FailureOf("Asset.Import", ImportArguments("Red.png")).starts_with("no project is open"));
}

TEST_CASE_FIXTURE(AssetFixture, "A material is made, changed, undone and moved")
{
	const std::string picture = First(Run("Asset.Import", ImportArguments("Red.png", "Pictures")));
	const std::string material = Run("Asset.Create",
		With(R"({"Path": "Materials/Wall.material", "Values": {"ColorTexture": $1, "Roughness": 0.9}})", {picture}))
									 .Find("Asset")
									 ->AsString();
	const std::filesystem::path file = Game / "Materials/Wall.material";
	CHECK_EQ(LoadMaterialFile(file)->Roughness, 0.9f);

	Run("Asset.Set", With(R"({"Asset": $1, "Values": {"Color": [1, 0, 0, 1], "Tiling.x": 2}})", {material}));
	CHECK_EQ(LoadMaterialFile(file)->Tiling, vec2(2, 1));
	CHECK_FALSE(Editor->IsModified()); // The scene has nothing to do with it.
	Run("Edit.Undo");
	CHECK_EQ(LoadMaterialFile(file)->Tiling, vec2(1, 1));
	Run("Edit.Redo");
	CHECK_EQ(Values(material).Find("Color")->AsArray()[1].AsReal(), 0);

	// A copy, with something else about it.
	const std::string copy = Run("Asset.Create",
		With(R"({"Path": "Materials/Shiny.material", "From": $1, "Values": {"Roughness": 0}})", {material}))
								 .Find("Asset")
								 ->AsString();
	CHECK_EQ(Values(copy).Find("ColorTexture")->AsString(), picture);

	Run("Entity.Create", With(R"({"Name": "Box", "Components": {"MeshRenderer": {"Mesh": $1, "Materials": [$2]}}})",
							 {BuiltInMesh("Cube").ToText(), material}));
	Run("Asset.Move", With(R"({"Asset": $1, "Path": "Stone/Old wall.material"})", {material}));
	CHECK_FALSE(std::filesystem::exists(file));
	CHECK_EQ(Listed(R"({"Path": "Stone/*"})"), material);
	CHECK(FailureOf("Asset.Move", With(R"({"Asset": $1, "Path": "Materials/Shiny.material"})", {material}))
			  .find("already exists") != std::string::npos);
	CHECK(FailureOf("Asset.Move", With(R"({"Asset": $1, "Path": "Wall.png"})", {material})).find(".material") !=
		  std::string::npos);
	CHECK(FailureOf("Asset.Create", R"({"Path": "Stone/Old wall.material"})").find("already exists") !=
		  std::string::npos);
	CHECK(FailureOf("Asset.Create", R"({"Path": "Wall.png"})").find("has to end in .material") != std::string::npos);
	CHECK(FailureOf("Asset.Create", R"({"Path": "New.material", "Values": {"Ruoghness": 1}})").find("Roughness") !=
		  std::string::npos);
	CHECK_FALSE(std::filesystem::exists(Game / "New.material"));
}

TEST_CASE_FIXTURE(AssetFixture, "How a picture is imported can be set, and what is part of a model cannot")
{
	const std::string picture = First(Run("Asset.Import", ImportArguments("Red.png")));
	Run("Asset.Set", With(R"({"Asset": $1, "Values": {"Filter": "Pixelated"}})", {picture}));
	CHECK_EQ(Values(picture).Find("Filter")->AsString(), "Pixelated");
	CHECK(FailureOf("Asset.Set", With(R"({"Asset": $1, "Values": {"Filter": "Blurry"}})", {picture})).find("Smooth") !=
		  std::string::npos);
	const std::string model = First(Run("Asset.Import", ImportArguments("Showcase/Showcase.gltf", "Showcase")));
	const std::string part = Listed(R"({"Kind": "Material", "Path": "Showcase/*"})");
	CHECK(Values(part).Find("Roughness"));
	CHECK(FailureOf("Asset.Set", With(R"({"Asset": $1, "Values": {"Roughness": 1}})", {part}))
			  .find("is part of Showcase/Showcase.gltf") != std::string::npos);
	Run("Asset.Set",
		With(R"({"Asset": $1, "Values": {"Materials": [{"Name": "Tile", "Material": $2}]}})", {model, part}));
	CHECK_EQ(Values(model).Find("Materials")->AsArray()[0].Find("Material")->AsString(), part);
	CHECK(FailureOf("Asset.Set", With(R"({"Asset": $1, "Values": {}})", {BuiltInMesh("Cube").ToText()}))
			  .find("has no settings that can be changed") != std::string::npos);
	CHECK(FailureOf("Asset.Move", With(R"({"Asset": $1, "Path": "Other/Showcase.gltf"})", {model}))
			  .find("cannot be moved to another folder alone") != std::string::npos);
	Run("Asset.Move", With(R"({"Asset": $1, "Path": "Showcase/Hall.gltf"})", {model}));
	CHECK(FailureOf("Asset.List", R"({"Kind": "Smell"})").find("The types are") != std::string::npos);
}

TEST_CASE_FIXTURE(AssetFixture, "Components name only assets that are there, unless one went missing")
{
	const std::string picture = First(Run("Asset.Import", ImportArguments("Red.png")));
	const std::string sky =
		Run("Entity.Create", With(R"({"Name": "Sky", "Components": {"Sky": {"Texture": $1}}})", {picture}))
			.Find("Entity")
			->AsString();
	CHECK_EQ(FailureOf("Component.Set",
				 With(R"({"Entities": [$1], "Component": "Sky", "Values": {"Texture": "00000000000000aa"}})", {sky})),
		"Sky.Texture: there is no asset 00000000000000aa (type Texture is needed here)");
	CHECK(FailureOf("Entity.Create", With(R"({"Components": {"MeshRenderer": {"Mesh": $1}}})", {picture}))
			  .find("is an asset of type Texture, but type Mesh is needed here") != std::string::npos);
	Run("Scene.Save", R"({"Path": "Main.scene"})");

	std::filesystem::remove(Game / "Red.png");
	CHECK_EQ(Run("Asset.Refresh").Find("Problems")->AsArray().size(), 1);
	Run("Component.Set", With(R"({"Entities": [$1], "Component": "Sky", "Values": {"Intensity": 2}})", {sky}));
	const Json opened = Run("Scene.Open", R"({"Path": "Main.scene", "DiscardChanges": true})");
	REQUIRE_EQ(opened.Find("Problems")->AsArray().size(), 1);
	CHECK(opened.Find("Problems")->AsArray()[0].Find("Message")->AsString().find("missing: Red.png") !=
		  std::string::npos);
}

TEST_CASE_FIXTURE(AssetFixture, "Undoing leaves alone what another program wrote since")
{
	const std::string material = Run("Asset.Create", R"({"Path": "A.material"})").Find("Asset")->AsString();
	Run("Asset.Set", With(R"({"Asset": $1, "Values": {"Roughness": 0.25}})", {material}));
	REQUIRE(SaveMaterialFile(Game / "A.material", {.Roughness = 0.75f}).IsOk());
	Run("Asset.Refresh");
	Run("Edit.Undo");
	CHECK_EQ(LoadMaterialFile(Game / "A.material")->Roughness, 0.75f);

	// A group that is cancelled takes its files back as well.
	Run("Edit.BeginGroup", R"({"Label": "Try"})");
	Run("Asset.Set", With(R"({"Asset": $1, "Values": {"Metallic": 1}})", {material}));
	Run("Asset.Set", With(R"({"Asset": $1, "Values": {"Metallic": 0.5}})", {material}));
	Run("Edit.CancelGroup");
	CHECK_EQ(LoadMaterialFile(Game / "A.material")->Metallic, 0);
}

TEST_CASE_FIXTURE(AssetFixture, "What comes from outside is copied into the project and replaced by the copy")
{
	using Tests::CountedAssets;
	AssetDatabase& assets = Editor->Assets();
	Tests::CountedAssets::AddTo(assets);
	const std::string paint = CountedAssets::Paint().ToText(), cube = CountedAssets::Mesh().ToText(),
					  tone = CountedAssets::Tone().ToText();
	const auto roughness = [&] { return (*assets.Load<Material>(CountedAssets::Paint()))->Roughness; };
	const auto before = *assets.Load<Mesh>(CountedAssets::Mesh());

	const Json made = Run("Asset.MakeEditable", With(R"({"Assets": [$1, $2]})", {paint, cube}));
	const Json::Array& copies = made.Find("Assets")->AsArray();
	REQUIRE_EQ(copies.size(), 2);
	CHECK_EQ(copies[0].Find("Path")->AsString(), "Materials/Paint.material");
	CHECK_EQ(copies[0].Find("Original")->AsString(), paint);
	CHECK_EQ(copies[1].Find("Path")->AsString(), "Models/Cube.glb");
	const std::string copy = copies[0].Find("Asset")->AsString(), model = copies[1].Find("Asset")->AsString();
	Run("Asset.Set", With(R"({"Asset": $1, "Values": {"Roughness": 0.25}})", {copy}));
	CHECK_EQ(roughness(), 0.25f);
	CHECK_EQ(Run("Asset.Read", With(R"({"Assets": [$1]})", {paint}))
				 .Find("Assets")
				 ->AsArray()[0]
				 .Find("ReplacedBy")
				 ->AsString(),
		copy);
	// The mesh comes from the new file now, and is still drawn with the material it had.
	const auto after = *assets.Load<Mesh>(CountedAssets::Mesh());
	CHECK_NE(after, before);
	CHECK_EQ(after->Indices.size(), before->Indices.size());
	CHECK_EQ(after->Parts[0].Material, CountedAssets::Paint());

	// There is one copy, however often somebody asks for it.
	CHECK_EQ(First(Run("Asset.MakeEditable", With(R"({"Assets": [$1]})", {paint}))), copy);
	CHECK_EQ(FailureOf("Asset.MakeEditable", With(R"({"Assets": [$1]})", {copy})),
		"Materials/Paint.material is a file of the project and can be changed itself");
	CHECK_EQ(FailureOf("Asset.MakeEditable", With(R"({"Assets": [$1]})", {tone})),
		"there is no file that an asset of type Sound could be copied into");

	Run("Edit.Undo"); // Of what is in the material.
	CHECK_EQ(roughness(), 0.5f);
	Run("Edit.Undo");
	CHECK_FALSE(assets.Find(CountedAssets::Paint())->ReplacedBy);
	CHECK(std::filesystem::exists(Game / "Materials/Paint.material"));
	Run("Edit.Redo");
	CHECK_EQ(assets.Find(CountedAssets::Paint())->ReplacedBy.ToText(), copy);

	// It is saved with the project, and in effect before a scene is read.
	Run("Asset.Set", With(R"({"Asset": $1, "Values": {"Roughness": 0.75}})", {copy}));
	Run("Project.Save");
	Run("Project.Open", Text({{"Folder", PathToUtf8(Game)}}));
	CHECK_EQ(roughness(), 0.75f);

	// Both may not be given away: the original, and what was made of it.
	CHECK_FALSE(assets.MayExport(CountedAssets::Paint()));
	CHECK_FALSE(assets.MayExport(*AssetId::Parse(copy)));
	CHECK_FALSE(assets.MayExport(PartId(*AssetId::Parse(model), "Mesh", "Cube")));
	CHECK_EQ(assets.OriginOf(*AssetId::Parse(copy))->Provider, "Tests/Counted");

	Run("Asset.Replace", With(R"({"Assets": [$1, $2]})", {paint, cube}));
	CHECK_EQ(roughness(), 0.5f);
	CHECK(Editor->Project()->Replacements.empty());

	const Json loose =
		Run("Asset.MakeEditable", With(R"({"Assets": [$1], "Folder": "Mine", "Replaces": false})", {paint}));
	CHECK_EQ(loose.Find("Assets")->AsArray()[0].Find("Path")->AsString(), "Mine/Paint.material");
	CHECK(Editor->Project()->Replacements.empty());
}

TEST_CASE_FIXTURE(AssetFixture, "Whoever copies a model learns what of it the copy does not have")
{
	struct Stage : AssetProvider
	{
		std::string Name() const override { return "Stage"; }
		Result<std::vector<ProvidedAsset>> List() override
		{
			return std::vector<ProvidedAsset>{{"Lit", "Model", "Lit"}, {"Plain", "Model", "Plain"}};
		}
		Result<std::shared_ptr<const void>> Read(const ProvidedAsset& asset) override
		{
			const auto model = std::make_shared<Model>();
			model->Nodes.push_back({.Name = "Cube", .Mesh = BuiltInMesh("Cube")});
			if (asset.Key == "Lit")
			{
				model->Nodes.push_back({.Name = "Lamp", .Extra = PointLight()});
				model->Nodes.push_back({.Name = "Eye", .Extra = Camera()});
			}
			return std::shared_ptr<const void>(model);
		}
	};
	Editor->Assets().AddProvider(std::make_shared<Stage>(), "Tests");
	REQUIRE(Editor->Assets().RenewProviders("Tests").IsOk());
	const auto idOf = [](const char* name) { return ProvidedId("Tests", "Stage", "Model", name).ToText(); };
	const Json made = Run("Asset.MakeEditable", With(R"({"Assets": [$1, $2]})", {idOf("Lit"), idOf("Plain")}));
	const Json::Array& copies = made.Find("Assets")->AsArray();
	REQUIRE(copies[0].Find("LeftOut"));
	CHECK_EQ(WriteJson(*copies[0].Find("LeftOut"), JsonStyle::Compact), R"(["cameras","lights"])");
	CHECK_FALSE(copies[1].Find("LeftOut"));
}

TEST_CASE_FIXTURE(AssetFixture, "Replacements that cannot work are refused")
{
	const auto make = [&](const char* path)
	{ return Run("Asset.Create", Text({{"Path", path}})).Find("Asset")->AsString(); };
	const std::string a = make("A.material"), b = make("B.material"), clip = make("Walk.animation");
	const auto replace = [&](const std::string& asset, const std::string& by)
	{ return FailureOf("Asset.Replace", With(R"({"Assets": [$1], "By": $2})", {asset, by})); };
	CHECK_EQ(replace(a, a), "'A' cannot replace itself");
	CHECK_EQ(
		replace(a, clip), "'Walk' is an asset of type Animation and cannot replace 'A', which is of type Material");
	Run("Asset.Replace", With(R"({"Assets": [$1], "By": $2})", {a, b}));
	CHECK_EQ(replace(b, a), "'A' cannot replace 'B', because that already replaces it");
	CHECK_EQ(Editor->Project()->Replacements.size(), 1);

	// Two models of which each would contain the other one.
	std::array<AssetId, 2> models, meshes;
	for (const size_t i : {0, 1})
	{
		const char* const folder = i == 0 ? "One" : "Two";
		models[i] = *AssetId::Parse(First(Run("Asset.Import", ImportArguments("Showcase/Showcase.gltf", folder))));
		for (const AssetEntry* const entry : Editor->Assets().All())
			if (entry->Whole == models[i] && entry->Kind == "Mesh" && !meshes[i])
				meshes[i] = entry->Id;
	}
	const std::string name = Editor->Assets().Find(meshes[1])->Name;
	Run("Asset.Replace", With(R"({"Assets": [$1], "By": $2})", {meshes[0].ToText(), models[1].ToText()}));
	CHECK_EQ(replace(meshes[1].ToText(), models[0].ToText()),
		std::format("'Showcase' cannot replace '{0}', because it contains '{0}' or is made from it", name));
	CHECK_EQ(Editor->Assets().Find(meshes[0])->ReplacedBy, models[1]);
	CHECK_EQ(Editor->Project()->Replacements.size(), 2);
}

TEST_CASE_FIXTURE(
	AssetFixture, "What is replaced is not changed, since that would write what replaces it into its file")
{
	const auto make = [&](const char* path, const char* values)
	{
		return Run("Asset.Create", With(R"({"Path": $1, "Values": )" + std::string(values) + "}", {path}))
			.Find("Asset")
			->AsString();
	};
	const std::string a = make("A.material", R"({"Roughness": 0.25})"),
					  b = make("B.material", R"({"Roughness": 0.75})");
	const auto textOf = [&](const char* path) { return *ReadTextFile(Game / path); };
	const std::string before = textOf("A.material");
	Run("Asset.Replace", With(R"({"Assets": [$1], "By": $2})", {a, b}));
	const char* const change = R"({"Asset": $1, "Values": {"Metallic": 1}})";
	CHECK_EQ(FailureOf("Asset.Set", With(change, {a})),
		"'A' is replaced by 'B.material' and cannot be changed. Change that one, or remove the replacement");
	CHECK_EQ(textOf("A.material"), before);
	Run("Asset.Set", With(change, {b}));
	// A copy is made from what is seen.
	const std::string copy = Run("Asset.Create", Text({{"Path", "C.material"}, {"From", a}})).Find("Asset")->AsString();
	CHECK_EQ((*Editor->Assets().Load<Material>(*AssetId::Parse(copy)))->Roughness, 0.75f);
	const auto clip = [&](const char* path, float length)
	{ return make(path, std::format(R"({{"Seconds": {}}})", length).c_str()); };
	const std::string walk = clip("Walk.animation", 2), run = clip("Run.animation", 3);
	Run("Asset.Replace", With(R"({"Assets": [$1], "By": $2})", {walk, run}));
	const std::string other =
		Run("Asset.Create", Text({{"Path", "Other.animation"}, {"From", walk}})).Find("Asset")->AsString();
	CHECK_EQ(Values(other).Find("Seconds")->AsReal(), 3);

	Run("Asset.Replace", With(R"({"Assets": [$1]})", {a}));
	Run("Asset.Set", With(change, {a}));
}

TEST_CASE_FIXTURE(AssetFixture, "A copy of a model with a part from elsewhere may not be given away either")
{
	struct Stage : AssetProvider
	{
		std::string Name() const override { return "Stage"; }
		bool MayExport() const override { return true; }
		Result<std::vector<ProvidedAsset>> List() override
		{
			return std::vector<ProvidedAsset>{{"Plain", "Model", "Plain"}};
		}
		Result<std::shared_ptr<const void>> Read(const ProvidedAsset&) override
		{
			const auto model = std::make_shared<Model>();
			model->Nodes.push_back({.Name = "Cube", .Mesh = BuiltInMesh("Cube")});
			return std::shared_ptr<const void>(model);
		}
	};
	AssetDatabase& assets = Editor->Assets();
	Tests::CountedAssets::AddTo(assets);
	assets.AddProvider(std::make_shared<Stage>(), "Tests");
	REQUIRE(assets.RenewProviders("Tests").IsOk());
	const std::string model = ProvidedId("Tests", "Stage", "Model", "Plain").ToText();
	const auto copy = [&]
	{
		return *AssetId::Parse(
			First(Run("Asset.MakeEditable", With(R"({"Assets": [$1], "Replaces": false})", {model}))));
	};
	CHECK(assets.MayExport(copy()));
	Run("Asset.Replace",
		With(R"({"Assets": [$1], "By": $2})", {BuiltInMesh("Cube").ToText(), Tests::CountedAssets::Mesh().ToText()}));
	const AssetId second = copy();
	CHECK_FALSE(assets.MayExport(second));
	REQUIRE(assets.OriginOf(second));
	CHECK_EQ(assets.OriginOf(second)->Asset, Tests::CountedAssets::Mesh());
}

TEST_SUITE_END();
