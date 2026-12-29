#include "Editor/CountedAssets.h"
#include "Engine/Assets/GltfWriter.h"
#include "Engine/Assets/Model.h"
#include "Engine/Assets/Texture.h"
#include "Engine/Core/File.h"
#include "TemporaryFolder.h"
#include "Unit/GltfMaker.h"

#include <doctest/doctest.h>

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
	SUBCASE("but what is replaced by itself stays that way")
	{
		const AssetId other = *place.Assets.Create("New.glb", BoxWithLid(10)),
					  third = *place.Assets.Create("Third.glb", BoxWithLid(100));
		place.Assets.SetReplacements({{old, other}, {box, third}});
		CHECK_EQ(widthOf(box), 200);
		CHECK_EQ(widthOf(lid), 20);
	}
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

TEST_SUITE_END();
