#include "Editor/CountedAssets.h"
#include "Engine/Assets/GltfWriter.h"
#include "Engine/Assets/Model.h"
#include "Engine/Assets/Pack.h"
#include "Engine/Assets/Texture.h"
#include "Engine/Core/File.h"
#include "Engine/Core/Log.h"
#include "Engine/Interface/TextLines.h"
#include "TemporaryFolder.h"
#include "Unit/GltfMaker.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <map>

using namespace Engine;
using Tests::CountedAssets;

namespace
{

// A project in which other files take the place of what lies in it and outside of it.
struct Place
{
	Tests::TemporaryFolder Folder;
	AssetDatabase Assets;

	Place() { REQUIRE(Assets.Open(Folder.Path()).empty()); }
	AssetId Picture(const char* path, uint8_t red)
	{
		Image image(1, 1);
		image.Pixels = {red, 0, 0, 255};
		const Result<AssetId> made = Assets.Create(path, EncodePng(image));
		REQUIRE(made.IsOk());
		return *made;
	}
	AssetId Paint(const char* path, float roughness)
	{
		const Material material{.Roughness = roughness};
		const Result<AssetId> made = Assets.Create(path, AnyValue(TypeOf<Material>(), &material));
		REQUIRE(made.IsOk());
		return *made;
	}
	int RedOf(AssetId id) { return (*Assets.Load<Texture>(id))->Picture.Pixels[0]; }
	float RoughnessOf(AssetId id) { return (*Assets.Load<Material>(id))->Roughness; }
	uint32_t VersionOf(AssetId id) const { return Assets.Find(id)->Version; }
};

// A model with the meshes "Box" and "Lid", each a triangle of another size, the lid above the box.
std::vector<std::byte> BoxWithLid(float size, const char* first = "Box", const char* second = "Lid")
{
	Tests::GltfMaker maker;
	for (const float side : {size, size * 2})
		maker.Add(std::vector<vec3>{{0, 0, 0}, {side, 0, 0}, {0, side, 0}}, "VEC3", 5126);
	maker.Set("materials", R"([{"name": "Wood"}])");
	maker.Set(
		"meshes", std::format(R"([{{"name": "{}", "primitives": [{{"attributes": {{"POSITION": 0}}, "material": 0}}]}},
			{{"name": "{}", "primitives": [{{"attributes": {{"POSITION": 1}}}}]}}])",
					  first, second));
	maker.Set("nodes", R"([{"mesh": 0}, {"mesh": 1, "translation": [0, 5, 0]}])");
	maker.Set("scenes", R"([{"nodes": [0, 1]}])");
	return maker.AsBinary();
}

} // namespace

TEST_SUITE_BEGIN("Assets");

TEST_CASE("An asset takes the place of another one, and follows its own file")
{
	Place place;
	const AssetId old = place.Picture("Old.png", 10), other = place.Picture("New.png", 20);
	CHECK_EQ(place.RedOf(old), 10);
	const uint32_t before = place.VersionOf(old);

	place.Assets.SetReplacements({{old, other}});
	CHECK_EQ(place.RedOf(old), 20);
	CHECK_EQ(place.Assets.Find(old)->ReplacedBy, other);
	CHECK_EQ(place.Assets.Find(old)->Name, "Old");
	const uint32_t replaced = place.VersionOf(old);
	CHECK_NE(replaced, before); // So whoever shows it looks again.
	CHECK_EQ(place.Assets.FileForThread(old), nullptr);

	// Nothing has changed, so nobody has to.
	CHECK(place.Assets.Refresh().empty());
	CHECK_EQ(place.VersionOf(old), replaced);

	Image image(1, 1);
	image.Pixels = {30, 0, 0, 255};
	REQUIRE(SavePng(place.Folder.Path() / "New.png", image).IsOk());
	CHECK(place.Assets.FollowFile(other));
	CHECK_NE(place.VersionOf(old), replaced);
	CHECK_EQ(place.RedOf(old), 30);

	place.Assets.SetReplacements({});
	CHECK_EQ(place.RedOf(old), 10);
	CHECK_FALSE(place.Assets.Find(old)->ReplacedBy);
}

TEST_CASE("Without the file that replaces it an asset is itself again")
{
	Place place;
	const AssetId old = place.Picture("Old.png", 10), other = place.Picture("New.png", 20);
	place.Assets.SetReplacements({{old, other}});
	for (const char* file : {"New.png", "New.png.asset"})
		std::filesystem::rename(place.Folder.Path() / file, place.Folder.Path() / (std::string(file) + ".gone"));
	place.Assets.Refresh();
	CHECK_EQ(place.RedOf(old), 10);
	for (const char* file : {"New.png", "New.png.asset"})
		std::filesystem::rename(place.Folder.Path() / (std::string(file) + ".gone"), place.Folder.Path() / file);
	place.Assets.Refresh();
	CHECK_EQ(place.RedOf(old), 20);
}

TEST_CASE("Of a chain of replacements the end counts, and a ring has no effect")
{
	Place place;
	const AssetId a = place.Picture("A.png", 1), b = place.Picture("B.png", 2), c = place.Picture("C.png", 3);
	place.Assets.SetReplacements({{a, b}, {b, c}});
	CHECK_EQ(place.RedOf(a), 3);
	CHECK_EQ(place.RedOf(b), 3);
	place.Assets.SetReplacements({{a, b}, {b, c}, {c, a}});
	CHECK_EQ(place.RedOf(a), 1);
	CHECK_EQ(place.RedOf(b), 2);
	CHECK_EQ(place.RedOf(c), 3);
	const AssetId paint = place.Paint("Paint.material", 0.25f);
	place.Assets.SetReplacements({{a, paint}, {b, b}, {c, AssetId{12345}}});
	CHECK_EQ(place.RedOf(a), 1);
	CHECK_EQ(place.RedOf(b), 2);
	CHECK_EQ(place.RedOf(c), 3);
}

TEST_CASE("What comes from outside of the project is replaced as well, also after it was listed anew")
{
	Place place;
	const auto counted = CountedAssets::AddTo(place.Assets);
	const AssetId paint = place.Paint("Paint.material", 0.25f);
	CHECK_EQ(place.RoughnessOf(CountedAssets::Paint()), 0.5f);
	place.Assets.SetReplacements({{CountedAssets::Paint(), paint}});
	CHECK_EQ(place.RoughnessOf(CountedAssets::Paint()), 0.25f);
	REQUIRE(place.Assets.RenewProviders("Tests").IsOk());
	CHECK_EQ(place.RoughnessOf(CountedAssets::Paint()), 0.25f);
	place.Assets.RemoveOwner("Tests");
	CHECK_EQ(place.Assets.Find(CountedAssets::Paint()), nullptr);
	CHECK_EQ(place.RoughnessOf(paint), 0.25f);
}

namespace
{

// A paint, and a darker one that is made from it.
class Shades final : public AssetProvider
{
public:
	static AssetId Id(const char* name) { return ProvidedId("Tests", "Shades", "Material", name); }
	std::string Name() const override { return "Shades"; }
	Result<std::vector<ProvidedAsset>> List() override
	{
		return std::vector<ProvidedAsset>{{"Light", "Material", "Shades/Light"},
			{.Key = "Dark", .Kind = "Material", .Path = "Shades/Dark", .MadeFrom = {Id("Light")}}};
	}
	Result<std::shared_ptr<const void>> Read(const ProvidedAsset&) override
	{
		return std::shared_ptr<const void>(std::make_shared<const Material>(Material{.Roughness = 0.5f}));
	}
	Result<std::shared_ptr<const void>> Read(const ProvidedAsset& asset, AssetView& assets) override
	{
		if (asset.Key == "Light")
			return Read(asset);
		const auto light = assets.Load<Material>(Id("Light"));
		if (!light)
			return light.GetError();
		return std::shared_ptr<const void>(
			std::make_shared<const Material>(Material{.Roughness = (*light)->Roughness / 2}));
	}
};

} // namespace

TEST_CASE("What a provider makes from others follows what replaces these")
{
	Place place;
	place.Assets.AddProvider(std::make_shared<Shades>(), "Tests");
	REQUIRE(place.Assets.RenewProviders("Tests").IsOk());
	const AssetId light = Shades::Id("Light"), dark = Shades::Id("Dark");
	CHECK_EQ(place.RoughnessOf(dark), 0.25f);
	const uint32_t first = place.VersionOf(dark);
	const AssetId paint = place.Paint("Paint.material", 1);
	place.Assets.SetReplacements({{light, paint}});
	CHECK_EQ(place.RoughnessOf(dark), 0.5f);
	const uint32_t second = place.VersionOf(dark);
	CHECK_NE(second, first);
	place.Assets.Refresh();
	CHECK_EQ(place.VersionOf(dark), second);

	const Material rougher{.Roughness = 0.75f};
	REQUIRE(place.Assets.WriteValues(paint, AnyValue(TypeOf<Material>(), &rougher)).IsOk());
	CHECK_EQ(place.RoughnessOf(dark), 0.375f);
	place.Assets.SetReplacements({});
	CHECK_EQ(place.RoughnessOf(dark), 0.25f);
	CHECK_NE(place.VersionOf(dark), first);
}

TEST_CASE("What is replaced by something that is made from others follows these as well")
{
	Place place;
	place.Assets.AddProvider(std::make_shared<Shades>(), "Tests");
	REQUIRE(place.Assets.RenewProviders("Tests").IsOk());
	const AssetId wall = place.Paint("Wall.material", 1), paint = place.Paint("Paint.material", 1),
				  other = place.Paint("Other.material", 1);
	place.Assets.SetReplacements({{wall, Shades::Id("Dark")}, {Shades::Id("Light"), paint}});
	const auto first = *place.Assets.Load<Material>(wall); // Whoever draws it holds it.
	CHECK_EQ(first->Roughness, 0.5f);
	const uint32_t version = place.VersionOf(wall);
	place.Assets.Refresh();
	CHECK_EQ(place.VersionOf(wall), version);
	const Material rougher{.Roughness = 0.75f}, smoother{.Roughness = 0.25f};
	REQUIRE(place.Assets.WriteValues(other, AnyValue(TypeOf<Material>(), &rougher)).IsOk());
	CHECK_EQ(place.VersionOf(wall), version);

	REQUIRE(place.Assets.WriteValues(paint, AnyValue(TypeOf<Material>(), &rougher)).IsOk());
	const auto second = *place.Assets.Load<Material>(wall);
	CHECK_EQ(second->Roughness, 0.375f);
	// Changed by another program.
	const std::filesystem::path file = place.Folder.Path() / "Paint.material";
	REQUIRE(place.Assets.ImporterFor("Paint.material")->WriteContent(file, &smoother).IsOk());
	place.Assets.Refresh();
	CHECK_EQ(place.RoughnessOf(wall), 0.125f);
}

TEST_CASE("A model takes the place of another one with its meshes")
{
	Place place;
	const AssetId old = *place.Assets.Create("Old.glb", BoxWithLid(1));
	const AssetId box = PartId(old, "Mesh", "Box"), lid = PartId(old, "Mesh", "Lid");
	const auto widthOf = [&](AssetId mesh) { return (*place.Assets.Load<Mesh>(mesh))->Box.Max.x; };
	SUBCASE("each by the one of the same name")
	{
		const AssetId other = *place.Assets.Create("New.glb", BoxWithLid(10, "Lid", "Box"));
		place.Assets.SetReplacements({{old, other}});
		CHECK_EQ(widthOf(box), 20);
		CHECK_EQ(widthOf(lid), 10);
		CHECK_EQ((*place.Assets.Load<Model>(old))->Nodes[0].Mesh, PartId(other, "Mesh", "Lid"));
	}
	SUBCASE("or the first by all of them")
	{
		const AssetId other = *place.Assets.Create("New.glb", BoxWithLid(10, "One", "Two"));
		place.Assets.SetReplacements({{old, other}});
		const auto mesh = *place.Assets.Load<Mesh>(box);
		CHECK_EQ(mesh->Parts.size(), 2);
		CHECK_EQ(mesh->Positions.size(), 6);
		CHECK_EQ(mesh->Box.Max, vec3(20, 25, 0)); // The second one stands above the first.
		CHECK_EQ(mesh->Parts[0].Material, PartId(other, "Material", "Wood"));
		CHECK_EQ(widthOf(lid), 2);
	}
	SUBCASE("which follows what replaces a part of it in turn")
	{
		const AssetId other = *place.Assets.Create("New.glb", BoxWithLid(10, "One", "Two")),
					  third = *place.Assets.Create("Third.glb", BoxWithLid(100));
		place.Assets.SetReplacements({{box, other}});
		CHECK_EQ(widthOf(box), 20);
		const uint32_t before = place.VersionOf(box);
		place.Assets.SetReplacements({{box, other}, {PartId(other, "Mesh", "Two"), PartId(third, "Mesh", "Lid")}});
		CHECK_EQ(widthOf(box), 200);
		const uint32_t after = place.VersionOf(box);
		CHECK_NE(after, before);
		place.Assets.Refresh();
		CHECK_EQ(place.VersionOf(box), after);
	}
	SUBCASE("but what is replaced by itself stays that way")
	{
		const AssetId other = *place.Assets.Create("New.glb", BoxWithLid(10)),
					  third = *place.Assets.Create("Third.glb", BoxWithLid(100));
		place.Assets.SetReplacements({{old, other}, {box, third}});
		CHECK_EQ(widthOf(box), 200);
		CHECK_EQ(widthOf(lid), 20);
	}
}

TEST_CASE("Nothing is replaced by what it is a part of, or what is made from it")
{
	Place place;
	const auto widthOf = [&](AssetId mesh) { return (*place.Assets.Load<Mesh>(mesh))->Box.Max.x; };
	const AssetId one = *place.Assets.Create("One.glb", BoxWithLid(1)),
				  other = *place.Assets.Create("Other.glb", BoxWithLid(10));
	const AssetId box = PartId(one, "Mesh", "Box"), otherBox = PartId(other, "Mesh", "Box");
	CHECK_EQ(WhyNotReplace(*place.Assets.Find(box), *place.Assets.Find(one)).value_or(""),
		"'One' cannot replace 'Box', which is a part of it");
	place.Assets.SetReplacements({{box, one}});
	CHECK_FALSE(place.Assets.Find(box)->ReplacedBy);
	CHECK_EQ(widthOf(box), 1);

	// Each by the model that the other one is in.
	place.Assets.SetReplacements({{box, other}, {otherBox, one}});
	CHECK_EQ(widthOf(box), 1);
	CHECK_EQ(widthOf(otherBox), 10);
	place.Assets.SetReplacements({{box, other}});
	CHECK_EQ(widthOf(box), 20);

	place.Assets.AddProvider(std::make_shared<Shades>(), "Tests");
	REQUIRE(place.Assets.RenewProviders("Tests").IsOk());
	const AssetId light = Shades::Id("Light"), dark = Shades::Id("Dark");
	place.Assets.SetReplacements({{light, dark}});
	CHECK_EQ(place.RoughnessOf(light), 0.5f);
	CHECK_EQ(place.RoughnessOf(dark), 0.25f);
	const uint32_t version = place.VersionOf(dark);
	place.Assets.Refresh();
	CHECK_EQ(place.VersionOf(dark), version);
}

namespace
{

// Two that each say they are made from the other one, but do not list it.
class Eggs final : public AssetProvider
{
public:
	static AssetId Id(const std::string& name) { return ProvidedId("Tests", "Eggs", "Material", name); }
	std::string Name() const override { return "Eggs"; }
	Result<std::vector<ProvidedAsset>> List() override
	{
		return std::vector<ProvidedAsset>{{"Hen", "Material", "Hen"}, {"Egg", "Material", "Egg"}};
	}
	Result<std::shared_ptr<const void>> Read(const ProvidedAsset&) override { return Error{"never asked for"}; }
	Result<std::shared_ptr<const void>> Read(const ProvidedAsset& asset, AssetView& assets) override
	{
		const auto from = assets.Load<Material>(Id(asset.Key == "Hen" ? "Egg" : "Hen"));
		return from ? Result(std::shared_ptr<const void>(*from)) : from.GetError();
	}
};

} // namespace

namespace
{

// Paints that are made from others, or from none. Each is half as rough as what it is made from.
class Halves final : public AssetProvider
{
public:
	std::map<std::string, std::string> MadeFrom;
	static AssetId Id(const std::string& name) { return ProvidedId("Tests", "Halves", "Material", name); }
	std::string Name() const override { return "Halves"; }
	Result<std::vector<ProvidedAsset>> List() override
	{
		std::vector<ProvidedAsset> all;
		for (const auto& [name, from] : MadeFrom)
			all.push_back({.Key = name,
				.Kind = "Material",
				.Path = name,
				.MadeFrom = from.empty() ? std::vector<AssetId>() : std::vector{Id(from)}});
		return all;
	}
	Result<std::shared_ptr<const void>> Read(const ProvidedAsset&) override { return Error{"never asked for"}; }
	Result<std::shared_ptr<const void>> Read(const ProvidedAsset& asset, AssetView& assets) override
	{
		Material material{.Roughness = 1};
		if (!asset.MadeFrom.empty())
		{
			const auto from = assets.Load<Material>(asset.MadeFrom.front());
			if (!from)
				return from.GetError();
			material.Roughness = (*from)->Roughness / 2;
		}
		return std::shared_ptr<const void>(std::make_shared<const Material>(material));
	}
};

} // namespace

TEST_CASE("Without what has no effect others lead elsewhere, but not back to themselves either")
{
	Place place;
	const auto halves = std::make_shared<Halves>();
	halves->MadeFrom = {{"X", "Y"}, {"Y", ""}, {"Z", "X"}, {"W", "X"}};
	place.Assets.AddProvider(halves, "Tests");
	REQUIRE(place.Assets.RenewProviders("Tests").IsOk());
	const AssetId x = Halves::Id("X"), y = Halves::Id("Y"), z = Halves::Id("Z"), w = Halves::Id("W"),
				  wall = place.Paint("Wall.material", 0);
	// The first of these is made from what it replaces. Only without it is the second one as well.
	const std::vector<AssetReplacement> both = {{x, z}, {y, w}};
	place.Assets.SetReplacements(both);
	CHECK_EQ(place.RoughnessOf(y), 1);
	CHECK_EQ(place.RoughnessOf(x), 0.5f);
	CHECK_EQ(place.RoughnessOf(z), 0.25f);
	CHECK_EQ(place.RoughnessOf(w), 0.25f);
	CHECK_EQ(place.Assets.FindCircular(both).size(), 2);
	// What leads through one of them ends there.
	place.Assets.SetReplacements({{wall, x}, {x, z}});
	CHECK_EQ(place.RoughnessOf(wall), 0.5f);
	CHECK_EQ(place.Assets.FindCircular({{wall, x}, {x, z}}), std::vector{x});
	CHECK(place.Assets.FindCircular({{wall, x}}).empty());
}

TEST_CASE("What is made from others by way of a third follows them as well")
{
	Place place;
	const auto halves = std::make_shared<Halves>();
	halves->MadeFrom = {{"Rock", ""}, {"Rocks", "Rock"}, {"Cliff", "Rocks"}};
	place.Assets.AddProvider(halves, "Tests");
	REQUIRE(place.Assets.RenewProviders("Tests").IsOk());
	const AssetId rock = Halves::Id("Rock"), cliff = Halves::Id("Cliff"), paint = place.Paint("Paint.material", 0.5f);
	auto held = *place.Assets.Load<Material>(cliff); // As whoever draws it does.
	CHECK_EQ(held->Roughness, 0.25f);
	const uint32_t first = place.VersionOf(cliff);
	place.Assets.SetReplacements({{rock, paint}});
	CHECK_NE(place.VersionOf(cliff), first);
	held = *place.Assets.Load<Material>(cliff);
	CHECK_EQ(held->Roughness, 0.125f);
	const uint32_t second = place.VersionOf(cliff);
	const Material rougher{.Roughness = 1};
	REQUIRE(place.Assets.WriteValues(paint, AnyValue(TypeOf<Material>(), &rougher)).IsOk());
	CHECK_NE(place.VersionOf(cliff), second);
	held = *place.Assets.Load<Material>(cliff);
	CHECK_EQ(held->Roughness, 0.25f);

	// What was made from it before does not have to follow, and what is made from it now does.
	halves->MadeFrom = {{"Rock", ""}, {"Rocks", "Rock"}, {"Cliff", ""}, {"Hill", "Rocks"}};
	REQUIRE(place.Assets.RenewProviders("Tests").IsOk());
	const AssetId hill = Halves::Id("Hill");
	const uint32_t third = place.VersionOf(cliff), before = place.VersionOf(hill);
	REQUIRE(place.Assets.WriteValues(paint, AnyValue(TypeOf<Material>(), &rougher)).IsOk());
	CHECK_EQ(place.VersionOf(cliff), third);
	CHECK_NE(place.VersionOf(hill), before);

	// Two that name each other come to an end as well.
	halves->MadeFrom = {{"Rock", ""}, {"Rocks", "Cliff"}, {"Cliff", "Rocks"}};
	REQUIRE(place.Assets.RenewProviders("Tests").IsOk());
	CHECK_EQ(place.RoughnessOf(rock), 1);
}

namespace
{

// A model that is made of a mesh from elsewhere, and says so.
class Shelf final : public AssetProvider
{
public:
	static AssetId Id() { return ProvidedId("Tests", "Shelf", "Model", "Shelf"); }
	std::string Name() const override { return "Shelf"; }
	bool MayExport() const override { return true; }
	Result<std::vector<ProvidedAsset>> List() override
	{
		return std::vector<ProvidedAsset>{
			{.Key = "Shelf", .Kind = "Model", .Path = "Shelf", .MadeFrom = {BuiltInMesh("Cube")}}};
	}
	Result<std::shared_ptr<const void>> Read(const ProvidedAsset&) override
	{
		const auto model = std::make_shared<Model>();
		model->Nodes.push_back({.Name = "Board", .Mesh = BuiltInMesh("Cube")});
		return std::shared_ptr<const void>(model);
	}
};

} // namespace

TEST_CASE("A model may be made of meshes from elsewhere")
{
	Place place;
	CountedAssets::AddTo(place.Assets);
	place.Assets.AddProvider(std::make_shared<Shelf>(), "Tests");
	REQUIRE(place.Assets.RenewProviders("Tests").IsOk());
	const AssetId cube = BuiltInMesh("Cube"), ball = BuiltInMesh("Sphere");
	CHECK_EQ(place.Assets.FindCircular({{cube, Shelf::Id()}}), std::vector{cube});

	place.Assets.SetReplacements({{ball, Shelf::Id()}});
	auto held = *place.Assets.Load<Mesh>(ball);
	CHECK_EQ(held->Positions.size(), (*place.Assets.Load<Mesh>(cube))->Positions.size());
	const uint32_t before = place.VersionOf(ball);
	place.Assets.SetReplacements({{ball, Shelf::Id()}, {cube, CountedAssets::Mesh()}});
	CHECK_NE(place.VersionOf(ball), before);
	held = *place.Assets.Load<Mesh>(ball);
	CHECK_EQ(held->Parts[0].Material, CountedAssets::Paint());
	// And a copy of it is one of that mesh.
	const AssetId copy = *place.Assets.Create("Copy.glb", BoxWithLid(1));
	REQUIRE(place.Assets.NoteOrigin(copy, {ball}).IsOk());
	REQUIRE(place.Assets.OriginOf(copy));
	CHECK_EQ(place.Assets.OriginOf(copy)->Asset, CountedAssets::Mesh());
}

TEST_CASE("What the engine brings along is always there, also if what replaces it cannot be used")
{
	Place place;
	const std::filesystem::path model = place.Folder.Path() / "Broken.glb", font = place.Folder.Path() / "Broken.ttf";
	REQUIRE(WriteTextFile(model, "no model").IsOk());
	REQUIRE(WriteTextFile(font, "no font").IsOk());
	place.Assets.Refresh();
	const AssetId cube = BuiltInMesh("Cube"), inter = BuiltInFont("Inter");
	const size_t corners = (*place.Assets.Load<Mesh>(cube))->Positions.size();
	const uint64_t log = Log::LastNumber();
	const auto complaints = [&]
	{
		return std::ranges::count_if(Log::ReadAfter(log),
			[](const LogEntry& entry) { return entry.Message.starts_with("What replaces 'Cube' cannot be used"); });
	};
	place.Assets.SetReplacements(
		{{cube, place.Assets.FindFile("Broken.glb")->Id}, {inter, place.Assets.FindFile("Broken.ttf")->Id}});
	REQUIRE(place.Assets.Find(cube)->ReplacedBy);
	for (int i = 0; i < 2; i++)
	{
		const auto mesh = place.Assets.Load<Mesh>(cube);
		REQUIRE(mesh.IsOk());
		CHECK_EQ((*mesh)->Positions.size(), corners);
		CHECK_EQ(complaints(), 1);
	}
	// Whoever writes with it finds letters.
	const std::shared_ptr<const TextLines> lines = place.Assets.Kept<TextBook>().Get({.Text = "Words"}, 1000);
	REQUIRE(lines);
	CHECK_EQ(lines->Lines.size(), 1);

	// In a model without triangles there is nothing to see.
	Tests::GltfMaker bones, wires;
	for (Tests::GltfMaker* const maker : {&bones, &wires})
	{
		maker->Add(std::vector<vec3>{{0, 0, 0}, {1, 0, 0}}, "VEC3", 5126);
		maker->Set("scenes", R"([{"nodes": [0]}])");
	}
	bones.Set("nodes", R"([{"name": "Spine"}])");
	wires.Set("meshes", R"([{"name": "Wire", "primitives": [{"attributes": {"POSITION": 0}, "mode": 1}]}])");
	wires.Set("nodes", R"([{"mesh": 0}])");
	int complained = 1;
	for (const Tests::GltfMaker* const maker : {&bones, &wires})
	{
		REQUIRE(WriteFile(model, maker->AsBinary()).IsOk());
		place.Assets.Refresh();
		CHECK(place.Assets.Load<Model>(place.Assets.FindFile("Broken.glb")->Id).IsOk());
		CHECK_EQ((*place.Assets.Load<Mesh>(cube))->Positions.size(), corners);
		CHECK_EQ(complaints(), ++complained);
	}

	REQUIRE(WriteFile(model, BoxWithLid(10)).IsOk());
	place.Assets.Refresh();
	CHECK_EQ((*place.Assets.Load<Mesh>(cube))->Box.Max.x, 20);
}

TEST_CASE("In a pack a provided asset is there without its provider, if what replaces it is")
{
	Place place;
	place.Assets.AddProvider(std::make_shared<Shades>(), "Tests");
	REQUIRE(place.Assets.RenewProviders("Tests").IsOk());
	const AssetId light = Shades::Id("Light"), paint = place.Paint("Paint.material", 0.75f);
	place.Assets.SetReplacements({{light, paint}});
	const std::filesystem::path path = place.Folder / "Game.pack";
	Result<std::unique_ptr<PackWriter>> writer = PackWriter::Begin(path);
	REQUIRE(writer);
	REQUIRE((*writer)->Add("Paint.material", *ReadFile(place.Folder / "Paint.material")));
	REQUIRE((*writer)->Finish(Json::MakeObject()));
	const std::shared_ptr<const Pack> pack = *Pack::Open(path);
	const Json known = place.Assets.NotesOf(paint), standIn = place.Assets.NotesOf(light);

	AssetDatabase game;
	const auto isListed = [&]
	{
		const std::vector<const AssetEntry*> all = game.All();
		REQUIRE_EQ(std::ranges::count(all, nullptr), 0);
		return std::ranges::find(all, light, &AssetEntry::Id) != all.end();
	};
	CHECK(game.OpenPack(pack, Json::MakeArray({known, standIn})).empty());
	for (const bool isSet : {false, true}) // Before the project's settings are read, and after that.
	{
		CAPTURE(isSet);
		if (isSet)
			game.SetReplacements({{light, paint}});
		CHECK(game.Expect(light, "Material").IsOk());
		CHECK(isListed());
		REQUIRE(game.Load<Material>(light).IsOk());
		CHECK_EQ((*game.Load<Material>(light))->Roughness, 0.75f);
	}
	// Without the other one it is missing, and whoever checks the game is told.
	CHECK(game.OpenPack(pack, Json::MakeArray({standIn})).empty());
	CHECK_FALSE(game.Expect(light, "Material").IsOk());
	CHECK_FALSE(isListed());
	game.AddProvider(std::make_shared<Shades>(), "Tests");
	REQUIRE(game.RenewProviders("Tests").IsOk());
	CHECK_EQ((*game.Load<Material>(light))->Roughness, 0.5f);
}

TEST_CASE("What cannot be made without itself is a mistake and not without end")
{
	Place place;
	place.Assets.AddProvider(std::make_shared<Eggs>(), "Tests");
	REQUIRE(place.Assets.RenewProviders("Tests").IsOk());
	for (int i = 0; i < 2; i++)
	{
		const auto hen = place.Assets.Load<Material>(Eggs::Id("Hen"));
		REQUIRE_FALSE(hen.IsOk());
		CHECK_NE(hen.GetError().Describe().find("'Hen' would contain itself"), std::string::npos);
	}
}

TEST_CASE("A copy of a part of a copied model knows where that came from")
{
	Place place;
	CountedAssets::AddTo(place.Assets);
	const AssetId model = *place.Assets.Create("Copy.glb", BoxWithLid(1)),
				  part = *place.Assets.Create("Part.glb", BoxWithLid(2)), own = place.Paint("Own.material", 1);
	REQUIRE(place.Assets.NoteOrigin(model, {CountedAssets::Mesh()}).IsOk());
	REQUIRE(place.Assets.NoteOrigin(part, {PartId(model, "Mesh", "Box")}).IsOk());
	REQUIRE(place.Assets.OriginOf(part));
	CHECK_EQ(place.Assets.OriginOf(part)->Asset, CountedAssets::Mesh());
	CHECK_FALSE(place.Assets.MayExport(PartId(part, "Mesh", "Box")));
	CHECK_FALSE(place.Assets.OriginOf(own));
}

TEST_CASE("A copy comes from what replaces the original, also if that is only a part of it")
{
	Place place;
	CountedAssets::AddTo(place.Assets);
	const AssetId own = place.Paint("Own.material", 1), copy = place.Paint("Copy.material", 1),
				  model = *place.Assets.Create("Box.glb", BoxWithLid(1)),
				  other = *place.Assets.Create("Other.glb", BoxWithLid(2, "One", "Two"));
	const AssetId box = PartId(model, "Mesh", "Box");
	const auto originOf = [&](const std::vector<AssetReplacement>& replacements, const std::vector<AssetId>& copied)
	{
		place.Assets.SetReplacements(replacements);
		const AssetId made = *place.Assets.Create("Made.glb", BoxWithLid(1));
		REQUIRE(place.Assets.NoteOrigin(made, copied).IsOk());
		const auto origin = place.Assets.OriginOf(made);
		for (const char* const file : {"Made.glb", "Made.glb.asset"})
			std::filesystem::remove(place.Folder.Path() / file);
		place.Assets.Refresh();
		return origin ? origin->Asset : AssetId();
	};
	CHECK_EQ(originOf({}, {own, CountedAssets::Paint()}), CountedAssets::Paint());
	CHECK_EQ(originOf({{own, CountedAssets::Paint()}}, {own}), CountedAssets::Paint());
	CHECK_EQ(originOf({{CountedAssets::Paint(), own}}, {CountedAssets::Paint()}), AssetId());

	const auto sourcesOf = [&](const std::vector<AssetReplacement>& replacements)
	{
		place.Assets.SetReplacements(replacements);
		const Result<GltfScene> scene = ToGltfScene(place.Assets, **place.Assets.Load<Model>(model));
		REQUIRE(scene.IsOk());
		return WriteGlb(place.Assets, *scene)->Sources;
	};
	CHECK_EQ(originOf({}, sourcesOf({})), AssetId());
	const std::pair<std::string, std::vector<AssetReplacement>> cases[] = {{"a mesh", {{box, CountedAssets::Mesh()}}},
		{"a mesh of what replaces a mesh", {{box, other}, {PartId(other, "Mesh", "Two"), CountedAssets::Mesh()}}}};
	for (const auto& [name, replacements] : cases)
	{
		INFO(name);
		CHECK_EQ(originOf(replacements, sourcesOf(replacements)).ToText(), CountedAssets::Mesh().ToText());
	}
	const std::vector<AssetReplacement> wood = {{PartId(model, "Material", "Wood"), CountedAssets::Paint()}};
	CHECK_EQ(originOf(wood, sourcesOf(wood)), CountedAssets::Paint());
	CHECK_FALSE(place.Assets.OriginOf(copy));
}

TEST_CASE("A material of a model is drawn with one from elsewhere, by its name in the file")
{
	Place place;
	const AssetId model = *place.Assets.Create("Box.glb", BoxWithLid(1)), box = PartId(model, "Mesh", "Box");
	CHECK_EQ((*place.Assets.Load<Mesh>(box))->Parts[0].Material, PartId(model, "Material", "Wood"));
	const AssetId paint = place.Paint("Paint.material", 0.25f);
	const ModelSettings settings{.Materials = {{"Stone", model}, {"Wood", paint}}};
	REQUIRE(place.Assets.WriteValues(model, AnyValue(TypeOf<ModelSettings>(), &settings)).IsOk());
	CHECK_EQ((*place.Assets.Load<Mesh>(box))->Parts[0].Material, paint);
}

namespace
{

// The same triangles, corner by corner, whatever the order of the vertices is.
void CheckSame(const Mesh& a, const Mesh& b)
{
	REQUIRE_EQ(a.Indices.size(), b.Indices.size());
	REQUIRE_EQ(a.Parts.size(), b.Parts.size());
	size_t wrong = 0;
	for (size_t i = 0; i < a.Indices.size(); i++)
	{
		const uint32_t one = a.Indices[i], other = b.Indices[i];
		const auto isSame = [&](const auto& all, const auto& others) { return all[one] == others[other]; };
		wrong += !isSame(a.Positions, b.Positions) || !isSame(a.Uvs, b.Uvs) || !isSame(a.Colors, b.Colors) ||
				 glm::distance(a.Normals[one], b.Normals[other]) > 1e-6f ||
				 glm::distance(a.Tangents[one], b.Tangents[other]) > 1e-6f;
		if (!a.Skin.empty())
			for (size_t influence = 0; influence < 4; influence++)
			{
				const VertexSkin &from = a.Skin[one], &to = b.Skin[other];
				wrong += from.Weights[influence] != to.Weights[influence];
				if (from.Weights[influence] > 0)
					wrong += a.SkinJoints[from.Joints[influence]].Name != b.SkinJoints[to.Joints[influence]].Name ||
							 a.SkinJoints[from.Joints[influence]].JointFromMesh !=
								 b.SkinJoints[to.Joints[influence]].JointFromMesh;
			}
	}
	CHECK_EQ(wrong, 0);
}

} // namespace

TEST_CASE("A model that is written comes back as it was")
{
	Place place;
	const std::filesystem::path assets = PathFromUtf8(TESTS_FOLDER) / "Assets";
	std::string name;
	SUBCASE("a character")
	{
		std::filesystem::copy(assets / "Mannequin", place.Folder.Path());
		name = "Mannequin.glb";
	}
	SUBCASE("a scene with all kinds of materials")
	{
		std::filesystem::copy(assets / "Showcase", place.Folder.Path());
		name = "Showcase.gltf";
	}
	place.Assets.Refresh();
	const AssetEntry* const file = place.Assets.FindFile(name);
	REQUIRE(file);
	const AssetId old = file->Id;
	const auto model = *place.Assets.Load<Model>(old);
	const Result<GltfScene> scene = ToGltfScene(place.Assets, *model);
	REQUIRE(scene.IsOk());
	const Result<WrittenGltf> written = WriteGlb(place.Assets, *scene);
	REQUIRE(written.IsOk());
	const Result<AssetId> copy = place.Assets.Create("Copy.glb", written->Bytes);
	REQUIRE(copy.IsOk());
	CHECK_EQ(place.Assets.Find(*copy)->Problem, "");
	const auto again = *place.Assets.Load<Model>(*copy);

	const auto placesOf = [&](const Model& of)
	{
		std::map<std::string, std::pair<mat4, AssetId>> places;
		std::vector<mat4> all;
		for (const ModelNode& node : of.Nodes)
		{
			all.push_back((node.Parent < 0 ? mat4(1) : all[static_cast<size_t>(node.Parent)]) * ToMatrix(node.Place));
			if (node.Mesh)
				places[node.Name] = {all.back(), node.Mesh};
		}
		return places;
	};
	const auto before = placesOf(*model), after = placesOf(*again);
	REQUIRE_EQ(before.size(), after.size());
	REQUIRE_FALSE(before.empty());
	for (const auto& [called, one] : before)
	{
		CAPTURE(called);
		REQUIRE(after.contains(called));
		const auto& [matrix, id] = after.at(called);
		const auto mesh = *place.Assets.Load<Mesh>(one.second), other = *place.Assets.Load<Mesh>(id);
		CHECK_EQ(place.Assets.Find(id)->Name, place.Assets.Find(one.second)->Name);
		CheckSame(*mesh, *other);
		if (mesh->Skin.empty())
			for (int column = 0; column < 4; column++)
				CHECK_LT(glm::distance(one.first[column], matrix[column]), 1e-5f);
		for (size_t part = 0; part < mesh->Parts.size(); part++)
		{
			const AssetId was = mesh->Parts[part].Material, is = other->Parts[part].Material;
			REQUIRE_EQ(bool(was), bool(is));
			if (!was)
				continue;
			const auto slot = std::ranges::find(written->Materials, place.Assets.Find(is)->Name, &MaterialSlot::Name);
			REQUIRE(slot != written->Materials.end());
			CHECK_EQ(slot->Material, was);
			Material a = **place.Assets.Load<Material>(was), b = **place.Assets.Load<Material>(is);
			for (AssetId Material::* texture : {&Material::ColorTexture, &Material::MetalRoughTexture,
					 &Material::NormalTexture, &Material::OcclusionTexture, &Material::EmissionTexture})
			{
				REQUIRE_EQ(bool(a.*texture), bool(b.*texture));
				if (!(a.*texture))
					continue;
				const auto first = *place.Assets.Load<Texture>(a.*texture),
						   second = *place.Assets.Load<Texture>(b.*texture);
				CHECK(first->Picture.Pixels == second->Picture.Pixels);
				CHECK_EQ(first->Settings.WrapU, second->Settings.WrapU);
				CHECK_EQ(first->Settings.Filter, second->Settings.Filter);
				a.*texture = b.*texture = {};
			}
			CHECK_EQ(a.Rotation, doctest::Approx(b.Rotation));
			a.Rotation = b.Rotation;
			CHECK_EQ(WriteJson(ToJson(a), JsonStyle::Compact), WriteJson(ToJson(b), JsonStyle::Compact));
		}
	}
	REQUIRE_EQ(bool(model->Skeleton), bool(again->Skeleton));
	if (model->Skeleton)
	{
		const auto joints = *place.Assets.Load<Skeleton>(model->Skeleton),
				   others = *place.Assets.Load<Skeleton>(again->Skeleton);
		REQUIRE_EQ(joints->Joints.size(), others->Joints.size());
		for (const SkeletonJoint& joint : joints->Joints)
		{
			CAPTURE(joint.Name);
			const int number = others->Find(joint.Name);
			REQUIRE_GE(number, 0);
			const SkeletonJoint& other = others->Joints[static_cast<size_t>(number)];
			CHECK_EQ(joint.Rest.Position, other.Rest.Position);
			CHECK_LT(
				glm::distance(
					vec4(joint.Rest.Rotation.x, joint.Rest.Rotation.y, joint.Rest.Rotation.z, joint.Rest.Rotation.w),
					vec4(other.Rest.Rotation.x, other.Rest.Rotation.y, other.Rest.Rotation.z, other.Rest.Rotation.w)),
				1e-6f);
			CHECK_EQ(joint.Parent < 0, other.Parent < 0);
			if (joint.Parent >= 0)
				CHECK_EQ(joints->Joints[static_cast<size_t>(joint.Parent)].Name,
					others->Joints[static_cast<size_t>(other.Parent)].Name);
		}
	}
}

TEST_CASE("Meshes that follow joints are written without a skeleton as well")
{
	Place place;
	std::filesystem::copy(PathFromUtf8(TESTS_FOLDER) / "Assets/Mannequin", place.Folder.Path());
	place.Assets.Refresh();
	const auto skinned = [&](const Model& model)
	{
		std::vector<AssetId> meshes;
		for (const ModelNode& node : model.Nodes)
			if (node.Mesh && !(*place.Assets.Load<Mesh>(node.Mesh))->Skin.empty())
				meshes.push_back(node.Mesh);
		return meshes;
	};
	const auto model = *place.Assets.Load<Model>(place.Assets.FindFile("Mannequin.glb")->Id);
	Result<GltfScene> scene = ToGltfScene(place.Assets, *model);
	REQUIRE(scene.IsOk());
	scene->Joints = nullptr;
	const Result<WrittenGltf> written = WriteGlb(place.Assets, *scene);
	REQUIRE(written.IsOk());
	const Result<AssetId> copy = place.Assets.Create("Copy.glb", written->Bytes);
	REQUIRE(copy.IsOk());
	CHECK_EQ(place.Assets.Find(*copy)->Problem, "");
	const auto again = *place.Assets.Load<Model>(*copy);
	const std::vector<AssetId> before = skinned(*model), after = skinned(*again);
	REQUIRE_FALSE(before.empty());
	REQUIRE_EQ(after.size(), before.size());
	for (size_t i = 0; i < before.size(); i++)
		CheckSame(**place.Assets.Load<Mesh>(before[i]), **place.Assets.Load<Mesh>(after[i]));
}

TEST_SUITE_END();
