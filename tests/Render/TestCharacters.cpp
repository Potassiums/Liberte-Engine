#include "Engine/Assets/BuiltIn.h"
#include "Engine/Core/Log.h"
#include "Engine/Game/Simulation.h"
#include "Engine/Physics/PhysicsWorld.h"
#include "Render/ReferenceImage.h"
#include "Render/Stage.h"
#include "Render/WindowStage.h"
#include "Unit/GltfMaker.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <format>
#include <limits>

using namespace Engine;
using Tests::CheckAgainstReference;
using Tests::Stage;

TEST_SUITE_BEGIN("Characters");

namespace
{

constexpr const char* s_Mannequin = "Mannequin/Mannequin.glb";

void SetGround(Stage& stage)
{
	stage.Put("Floor", "Plane", {.Color = vec4(0.5f, 0.5f, 0.5f, 1), .Roughness = 0.9f}, vec3(0), vec3(0), vec3(30));
	stage.Scene->Add<DirectionalLight>(stage.Put("Sun", vec3(0), vec3(-45, 40, 0)));
}

Animator& PutFigure(Stage& stage, vec3 position, const char* playing, float start = 0)
{
	const Entity figure = stage.PutModel(s_Mannequin);
	stage.Scene->TryGet<Transform>(figure)->Position = position;
	Animator& animator = *stage.Scene->TryGet<Animator>(figure);
	animator.Playing = playing;
	animator.Start = start;
	return animator;
}

} // namespace

TEST_CASE("Figures fall down")
{
	Stage stage({"Mannequin"});
	SetGround(stage);
	stage.Scene->Add<Collider>(stage.Put("Ground", vec3(0, -0.5f, 0)), {.Size = {30, 1, 30}});
	PhysicsWorld physics(*stage.Scene, stage.Assets, {});
	AnimationPlayer player(stage.Assets);
	const auto play = [&](int count)
	{
		for (int i = 0; i < count; i++)
		{
			player.Advance(*stage.Scene, 1.0f / 60, 0);
			physics.Step(1.0f / 60);
		}
	};
	// The same fall, each time seen a while later.
	for (int i = 0; i < 6; i++)
		PutFigure(stage, vec3(-3.4f + 1.4f * static_cast<float>(i), 0, 0), i % 2 ? "Run" : "Walk", 0.3f);
	std::vector<Entity> all;
	stage.Scene->Each<Animator>([&](Entity entity, Animator&) { all.push_back(entity); });
	std::ranges::sort(all, {}, [&](Entity entity) { return stage.Scene->TryGet<Transform>(entity)->Position.x; });
	play(2);
	for (size_t i = all.size(); i-- > 0;)
	{
		Ragdoll ragdoll{.IsOn = true};
		ragdoll.PushAt(
			{0, 20, i < 3 ? -160.0f : 160.0f}, stage.Scene->TryGet<Transform>(all[i])->Position + vec3(0.1f, 1.3f, 0));
		stage.Scene->Add(all[i], ragdoll);
		play(i == 0 ? 10 : 12);
	}
	stage.Look(vec3(0.8f, 3.2f, 7), vec3(0.2f, 0.3f, 0), 50);
	CHECK_EQ(CheckAgainstReference("Falling", stage.Picture({960, 400})), "");
	play(240);
	CHECK_EQ(CheckAgainstReference("Fallen", stage.Picture({960, 400})), "");
}

TEST_CASE("The parts of a figure that falls, as one works on them")
{
	Engine::Editor::WindowStage stage({1600, 1000});
	stage.MakeProject();
	const std::string source = PathToUtf8(PathFromUtf8(TESTS_FOLDER) / "Assets/Mannequin/Mannequin.glb");
	const Json imported =
		stage.Run("Asset.Import", WriteJson(Json::MakeObject({{"Files", Json::MakeArray({source})}})));
	const std::string model = imported.Find("Assets")->AsArray().at(0).Find("Asset")->AsString();
	stage.Run("Entity.Create", R"({"Name": "Sun", "Components": {"DirectionalLight": {},
		"Transform": {"Rotation": [-45, 40, 0]}}})");
	const std::string figure =
		stage.Run("Model.Place", stage.With(R"({"Model": $1})", {model})).Find("Entity")->AsString();
	stage.Run("Component.Add", stage.With(R"({"Entities": [$1], "Component": "Ragdoll"})", {figure}));
	stage.Run(
		"Ragdoll.SetPart", stage.With(R"({"Entity": $1, "Joint": "LeftHand", "Values": {"IsPart": false}})", {figure}));
	stage.Run("Ragdoll.SetPart",
		stage.With(R"({"Entity": $1, "Joint": "LeftUpperArm", "Values": {"Radius": 0.08}})", {figure}));
	stage.Run("Selection.Set", stage.With(R"({"Entities": [$1]})", {figure}));
	stage.Editor->View().LookAt({0.55f, 1.5f, 1.35f}, {0.12f, 1.2f, 0});
	stage.Rest();
	stage.Click("Details/Animator###section Animator");

	const ImRect details = ImGui::FindWindowByName(Engine::Editor::Ui::PanelName("Details").c_str())->Rect();
	const ImRect view(420, 80, 840, 80 + details.GetHeight());
	const uint32_t height = uint32_t(details.GetHeight()), wide = uint32_t(view.GetWidth() + details.GetWidth());
	Image sheet(wide * 2, height);
	for (uint32_t i = 0; i < 2; i++) // Its shape is moved, and what its joint can do is turned.
	{
		stage.Shared().ChoosePart(*EntityId::Parse(figure), "LeftUpperArm");
		stage.Shared().PartInUse()->IsBend = i == 1;
		stage.Shared().Settings().Tool = Engine::Editor::GizmoTool::Move;
		stage.MoveTo({5, 5});
		stage.Rest();
		const Image image = stage.Picture();
		const auto copy = [&](const ImRect& from, uint32_t to)
		{
			for (uint32_t y = 0; y < height; y++)
				std::copy_n(image.At(uint32_t(from.Min.x), uint32_t(from.Min.y) + y), size_t(from.GetWidth()) * 4,
					sheet.At(to, y));
		};
		copy(view, i * wide);
		copy(details, i * wide + uint32_t(view.GetWidth()));
	}
	CHECK_EQ(CheckAgainstReference("RagdollParts", sheet), "");
	CHECK_EQ(stage.Complaints(), "");
}

TEST_CASE("A figure walks and runs")
{
	Stage stage({"Mannequin"});
	SetGround(stage);
	for (int i = 0; i < 5; i++)
	{
		PutFigure(stage, vec3(-2.4f + 1.2f * static_cast<float>(i), 0, 0), "Walk", 0.2f * static_cast<float>(i));
		PutFigure(stage, vec3(-3 + 1.5f * static_cast<float>(i), 0, -2.5f), "Run", 0.14f * static_cast<float>(i));
	}
	stage.Look(vec3(3, 1.9f, 3.7f), vec3(0.1f, 0.75f, -0.7f));
	const Image first = stage.Picture();
	CHECK_EQ(CheckAgainstReference("Walking", first), "");
	CHECK_EQ(stage.Renderer->Statistics().Skinned, 10);
	CHECK_EQ(CheckAgainstReference("WalkingNormals", stage.Picture({640, 360}, RenderShow::Normals)), "");

	// More of them come and go, and the first are as they were.
	std::vector<Entity> more;
	for (int i = 0; i < 25; i++)
		more.push_back(stage.PutModel(s_Mannequin));
	CHECK_NE(stage.Picture().Pixels, first.Pixels);
	CHECK_EQ(stage.Renderer->Statistics().Skinned, 35);
	for (const Entity entity : more)
		stage.Scene->Destroy(entity);
	CHECK_EQ(stage.Picture().Pixels, first.Pixels);

	// Those that nobody sees cost nothing.
	stage.Scene->Remove<DirectionalLight>(stage.Find("Sun"));
	stage.Look(vec3(0, 1, 5), vec3(0, 1, 10));
	stage.Picture({64, 64});
	CHECK_EQ(stage.Renderer->Statistics().Skinned, 0);
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("Motions are blended by a speed and faded into each other")
{
	Stage stage({"Mannequin"});
	SetGround(stage);
	const auto clip = [&](const char* name) { return MotionClip{stage.Id(s_Mannequin, "Animation", name)}; };
	for (int i = 0; i < 3; i++)
	{
		Animator& animator = PutFigure(stage, vec3(-2.4f + 1.1f * static_cast<float>(i), 0, 0), "Move");
		Motion move{.Name = "Move", .Clips = {clip("Walk"), clip("Run")}, .Blend = 1.4f + 1.3f * static_cast<float>(i)};
		move.Clips[0].At = 1.4f;
		move.Clips[1].At = 4;
		animator.Motions.push_back(move);
	}
	// From standing to waving, at three times.
	for (int i = 0; i < 3; i++)
	{
		Animator& animator = PutFigure(stage, vec3(0.9f + 0.9f * static_cast<float>(i), 0, 0), "Idle");
		animator.FadeSeconds = 1;
		animator.Speed = 0.4f + 0.4f * static_cast<float>(i);
		animator.Motions.at(3).Loops = false;
		animator.Motions.at(3).Next = "Idle";
	}
	// A box that is held in a hand, below another entity to make it harder.
	Entity figure = Entity::None;
	stage.Scene->Each<Animator>([&](Entity entity, Animator&) { figure = entity; });
	const Entity turned = stage.Put("Turned", vec3(1, 2, 3), vec3(10, 20, 30), vec3(1), figure);
	const Entity hand = stage.Put("Hand", vec3(0), vec3(0), vec3(1), turned);
	stage.Scene->Add<JointAttachment>(hand, {"RightHand"});
	const Entity box = stage.Put("Box", "Cube", {.Color = vec4(0.7f, 0.1f, 0.05f, 1)}, vec3(-0.12f, -0.02f, 0.06f),
		vec3(0), vec3(0.05f, 0.05f, 0.4f));
	stage.Scene->SetParent(box, hand);

	std::vector<System> systems = MakeEngineSystems();
	systems.push_back({"Waver", "test", [](StepContext& context)
		{
			if (context.Step == 20)
				context.Content.Each<Animator>(
					[](Entity, Animator& animator)
					{
						if (animator.Playing == "Idle")
							animator.Playing = "Wave";
					});
		}});
	Simulation game(stage.Scene->Copy(), stage.Assets, ProjectSettings(), std::move(systems));
	for (int i = 0; i < 65; i++)
		game.Step();
	stage.Scene = game.Content().Copy();
	stage.Look(vec3(0.1f, 1.4f, 4.4f), vec3(0.1f, 0.9f, 0));
	CHECK_EQ(CheckAgainstReference("Motions", stage.Picture()), "");
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("Vertices that somebody sets look like what an entity moves")
{
	Stage stage({"Showcase"});
	stage.Scene->Add<DirectionalLight>(stage.Put("Sun", vec3(0), vec3(-20, 30, 0)));
	stage.Put("Wall", "Cube", {.Roughness = 1}, vec3(0, 0, -3), vec3(0), vec3(12, 12, 0.1f));
	stage.Look(vec3(0.5f, 0.5f, 5), vec3(0));
	const Entity thing = stage.Put("Thing", vec3(0));
	const auto different = [](const Image& one, const Image& other)
	{
		int count = 0;
		for (size_t i = 0; i < one.Pixels.size(); i++)
			count += std::abs(int(one.Pixels[i]) - int(other.Pixels[i])) > 3;
		return count;
	};
	const Placement placement{vec3(0.4f, 0.1f, -0.5f), FromEulerDegrees({-30, 50, 10}), vec3(1, 1.4f, 0.6f)};
	const mat4 moves = ToMatrix({placement.Position, placement.Rotation, placement.Scale});
	const mat3 turns = glm::transpose(glm::inverse(mat3(moves)));
	for (const char* name : {"Cube", "Sphere"})
		for (const MaterialMode mode : {MaterialMode::Opaque, MaterialMode::Cutout, MaterialMode::Transparent})
		{
			CAPTURE(name);
			CAPTURE(static_cast<int>(mode));
			Material material{.Color = vec4(1, 1, 1, 0.8f), .Roughness = 0.4f};
			material.Mode = mode;
			material.NormalTexture = stage.Id("Showcase/TileNormal.png"); // Which asks for the tangents.
			stage.Scene->Add<MeshRenderer>(thing, {BuiltInMesh(name), {stage.Add("Thing", material)}, true});
			*stage.Scene->TryGet<Transform>(thing) = {placement.Position, placement.Rotation, placement.Scale};
			const Image expected = stage.Picture();
			CHECK_EQ(stage.Renderer->Statistics().Skinned, 0);

			*stage.Scene->TryGet<Transform>(thing) = {};
			const std::shared_ptr<const Mesh> mesh = *stage.Assets.Load<Mesh>(BuiltInMesh(name));
			MeshShape& shape = stage.Scene->TryGet<MeshRenderer>(thing)->Shape;
			for (size_t i = 0; i < mesh->Positions.size(); i++)
			{
				shape.Positions.emplace_back(moves * vec4(mesh->Positions[i], 1));
				shape.Normals.push_back(turns * mesh->Normals[i]); // Of any length.
				shape.Tangents.emplace_back(mat3(moves) * vec3(mesh->Tangents[i]), mesh->Tangents[i].w);
			}
			CHECK_LT(different(stage.Picture(), expected), 100); // Of 920,000.
			CHECK_EQ(stage.Renderer->Statistics().Skinned, 1);

			// The entity's own place counts as well.
			*stage.Scene->TryGet<Transform>(thing) = {.Position = vec3(0.3f, -0.4f, 0.2f)};
			for (vec3& position : shape.Positions)
				position -= vec3(0.3f, -0.4f, 0.2f);
			CHECK_LT(different(stage.Picture(), expected), 100);

			// The mesh's own normals and tangents fit as long as it is not turned.
			*stage.Scene->TryGet<Transform>(thing) = {.Position = placement.Position};
			shape = {};
			const Image straight = stage.Picture();
			*stage.Scene->TryGet<Transform>(thing) = {};
			for (const vec3 position : mesh->Positions)
				shape.Positions.push_back(position + placement.Position);
			CHECK_LT(different(stage.Picture(), straight), 100);
			stage.Scene->Remove<MeshRenderer>(thing);
		}
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("Vertices that somebody sets count more than the joints of a character, and are drawn wherever they are")
{
	Stage stage({"Mannequin"});
	SetGround(stage);
	stage.Look(vec3(0, 1.4f, 4), vec3(0, 0.9f, 0));
	PutFigure(stage, vec3(0), "Run", 0.3f);
	const Image running = stage.Picture();
	Entity body = Entity::None;
	stage.Scene->Each<MeshRenderer>(
		[&](Entity entity, const MeshRenderer& renderer)
		{
			if (renderer.Mesh != BuiltInMesh("Plane"))
				body = entity;
		});
	REQUIRE_NE(body, Entity::None);
	MeshRenderer& renderer = *stage.Scene->TryGet<MeshRenderer>(body);
	const std::shared_ptr<const Mesh> mesh = *stage.Assets.Load<Mesh>(renderer.Mesh);
	REQUIRE_FALSE(mesh->Skin.empty());

	// As it was made, without the joints.
	const Entity figure = stage.Scene->ParentOf(body);
	const Animator animator = *stage.Scene->TryGet<Animator>(figure);
	stage.Scene->Remove<Animator>(figure);
	const Image still = stage.Picture();
	stage.Scene->Add<Animator>(figure, animator);
	CHECK_GT(Compare(running, still, 30).Share, 0.01);
	renderer.Shape.Positions = mesh->Positions;
	CHECK_LT(Compare(stage.Picture(), still, 8).Share, 0.0005);
	CHECK_EQ(stage.Renderer->Statistics().Skinned, 1);
	renderer.Shape = {};
	CHECK_EQ(Compare(stage.Picture(), running, 0).Share, 0);

	// Where the mesh itself is does not matter, neither for whether it is seen nor for its shadow.
	stage.Look(vec3(40, 1.4f, 4), vec3(40, 0.9f, 0));
	stage.Scene->TryGet<Transform>(stage.Find("Floor"))->Position = vec3(40, 0, 0);
	const Image empty = stage.Picture();
	CHECK_EQ(stage.Renderer->Statistics().Skinned, 0);
	renderer.Shape.Positions = mesh->Positions;
	for (vec3& position : renderer.Shape.Positions)
		position.x += 40;
	CHECK_LT(Compare(stage.Picture(), still, 8).Share, 0.001);
	renderer.CastsShadows = false;
	CHECK_GT(Compare(stage.Picture(), still, 8).Share, 0.005);
	CHECK_GT(Compare(empty, still, 8).Share, 0.01);
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("Vertices that do not fit their mesh leave it as it is, and the log says so once")
{
	Stage stage({"Mannequin"});
	SetGround(stage);
	stage.Look(vec3(0, 1.4f, 4), vec3(0, 0.9f, 0));
	PutFigure(stage, vec3(0), "Run", 0.3f);
	const Entity ball = stage.Put("Ball", "Sphere", {.Roughness = 0.5f}, vec3(1.2f, 0.5f, 0));
	const Image good = stage.Picture();
	const uint64_t before = Log::LastNumber();
	const auto complaints = [&]
	{
		std::vector<std::string> all;
		for (const LogEntry& entry : Log::ReadAfter(before))
			if (entry.Message.find("Shape") != std::string::npos)
				all.push_back(entry.Message);
		return all;
	};
	std::vector<Entity> all;
	stage.Scene->Each<MeshRenderer>([&](Entity entity, const MeshRenderer&) { all.push_back(entity); });
	for (const Entity entity : all)
		stage.Scene->TryGet<MeshRenderer>(entity)->Shape.Positions = std::vector(5, vec3(1));
	for (int i = 0; i < 3; i++)
		CHECK_EQ(Compare(stage.Picture(), good, 0).Share, 0);
	REQUIRE_EQ(complaints().size(), all.size());
	const std::vector<std::string> texts = complaints();
	const size_t count = (*stage.Assets.Load<Mesh>(BuiltInMesh("Sphere")))->Positions.size();
	CHECK(std::ranges::find(texts, std::format("The mesh 'Sphere' is drawn without its Shape: the mesh has {} "
											   "vertices, but the Shape has 5 Positions, 0 Normals and 0 Tangents",
									   count)) != texts.end());
	CHECK_EQ(stage.Renderer->Statistics().Skinned, 1);

	for (const Entity entity : all)
		stage.Scene->TryGet<MeshRenderer>(entity)->Shape = {};
	const Entity other = stage.Put("Other", "Cube", {.Roughness = 0.5f}, vec3(-1.2f, 0.5f, 0));
	const Image both = stage.Picture();
	const std::shared_ptr<const Mesh> cube = *stage.Assets.Load<Mesh>(BuiltInMesh("Cube"));
	MeshShape& shape = stage.Scene->TryGet<MeshRenderer>(other)->Shape;
	for (const float bad : {std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(), 1e30f})
	{
		shape.Positions = cube->Positions;
		shape.Positions[3].z = bad;
		CHECK_EQ(Compare(stage.Picture(), both, 0).Share, 0);
	}
	REQUIRE_EQ(complaints().size(), all.size() + 1);
	CHECK_EQ(complaints().back(),
		"The mesh 'Cube' is drawn without its Shape: some of its Positions are not finite numbers or are too large");
	// Directions that are none: those of the mesh.
	shape.Positions = cube->Positions;
	shape.Normals.assign(cube->Positions.size(), vec3(std::numeric_limits<float>::quiet_NaN()));
	shape.Tangents.assign(cube->Positions.size(), vec4(std::numeric_limits<float>::infinity()));
	shape.Normals[0] = vec3(0);
	CHECK_LT(Compare(stage.Picture(), both, 3).Share, 0.0002);
	CHECK_EQ(stage.Renderer->Statistics().Skinned, 2);

	// One that cannot be read has said so already.
	stage.Scene->TryGet<MeshRenderer>(ball)->Mesh = AssetId{12345};
	stage.Scene->TryGet<MeshRenderer>(ball)->Shape.Positions = std::vector(5, vec3(1));
	stage.Picture();
	CHECK_EQ(complaints().size(), all.size() + 1);
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("What joints move looks like what an entity moves")
{
	Stage stage({"Showcase"});
	Tests::GltfMaker plate;
	plate.Document.Set("extensionsUsed", Json::MakeArray({}));
	const mat4 bind = ToMatrix({vec3(0.3f, -0.2f, 0.1f), FromEulerDegrees({20, -35, 60}), vec3(1)});
	plate.Add(std::vector<vec3>{{-1, 1, 0}, {-1, -1, 0}, {1, -1, 0}, {1, 1, 0}}, "VEC3", 5126);
	plate.Add(std::vector<vec3>(4, vec3(0, 0, 1)), "VEC3", 5126);
	plate.Add(std::vector<vec2>{{0, 0}, {0, 1}, {1, 1}, {1, 0}}, "VEC2", 5126);
	plate.Add(std::vector<vec4>{{1, 1, 1, 1}, {1, 0, 0, 1}, {0, 1, 0, 1}, {0, 0, 1, 1}}, "VEC4", 5126);
	plate.Add(std::vector<uint8_t>(16, 0), "VEC4", 5121);
	plate.Add(std::vector<vec4>(4, vec4(1, 0, 0, 0)), "VEC4", 5126);
	plate.Add(std::vector<uint16_t>{0, 1, 2, 0, 2, 3}, "SCALAR", 5123);
	plate.Add(std::vector<mat4>{bind}, "MAT4", 5126);
	plate.Set("meshes", R"([{"name": "Plate", "primitives": [{"indices": 6, "attributes":
		{"POSITION": 0, "NORMAL": 1, "TEXCOORD_0": 2, "COLOR_0": 3, "JOINTS_0": 4, "WEIGHTS_0": 5}}]}])");
	plate.Set("skins", R"([{"joints": [1], "inverseBindMatrices": 7}])");
	plate.Set("scenes", R"([{"nodes": [0, 1]}])");
	const Placement rest{vec3(0.4f, 0.1f, -0.5f), FromEulerDegrees({-30, 50, 10}), vec3(1, 1.4f, 0.6f)};
	const quat& turn = rest.Rotation;
	plate.Set("nodes", std::format(R"([{{"name": "Plate", "mesh": 0, "skin": 0}}, {{"name": "Bone",
		"translation": [0.4, 0.1, -0.5], "rotation": [{}, {}, {}, {}], "scale": [1, 1.4, 0.6]}}])",
						   turn.x, turn.y, turn.z, turn.w));
	REQUIRE(WriteFile(stage.Folder / "Showcase/Plate.glb", plate.AsBinary()).IsOk());
	stage.Assets.Refresh();

	const Entity skinned = stage.PutModel("Showcase/Plate.glb");
	const Entity still = stage.Put("Still", rest.Position);
	*stage.Scene->TryGet<Transform>(still) = {rest.Position, rest.Rotation, rest.Scale};
	const Placement bound = FromMatrix(bind);
	const Entity mesh = stage.Scene->Create("Plate", still);
	stage.Scene->Add<Transform>(mesh, {bound.Position, bound.Rotation, bound.Scale});
	const AssetId plateMesh = stage.Id("Showcase/Plate.glb", "Mesh", "Plate");
	stage.Scene->Add<DirectionalLight>(stage.Put("Sun", vec3(0), vec3(-20, 30, 0)));
	stage.Put("Wall", "Cube", {.Roughness = 1}, vec3(0, 0, -3), vec3(0), vec3(12, 12, 0.1f));
	stage.Look(vec3(0.5f, 0.5f, 5), vec3(0));

	for (const MaterialMode mode : {MaterialMode::Opaque, MaterialMode::Cutout, MaterialMode::Transparent})
	{
		CAPTURE(static_cast<int>(mode));
		Material material{.Color = vec4(1, 1, 1, 0.8f), .Roughness = 0.4f};
		material.Mode = mode;
		material.NormalTexture = stage.Id("Showcase/TileNormal.png");
		material.IsTwoSided = true;
		const MeshRenderer renderer{plateMesh, {stage.Add("Plate", material)}, true};
		*stage.Scene->TryGet<MeshRenderer>(stage.Scene->ChildrenOf(skinned)[0]) = renderer;
		stage.Scene->Remove<Animator>(skinned);
		const Image unmoved = stage.Picture();
		stage.Scene->Add<Animator>(skinned, {.Skeleton = stage.Id("Showcase/Plate.glb", "Skeleton", "Skeleton")});
		const Image moved = stage.Picture();
		CHECK_EQ(stage.Renderer->Statistics().Skinned, 1);
		*stage.Scene->TryGet<MeshRenderer>(stage.Scene->ChildrenOf(skinned)[0]) = {};
		stage.Scene->Add<MeshRenderer>(mesh, renderer);
		const Image expected = stage.Picture();
		CHECK_EQ(stage.Renderer->Statistics().Skinned, 0);
		stage.Scene->Remove<MeshRenderer>(mesh);

		const auto different = [&](const Image& one)
		{
			int count = 0;
			for (size_t i = 0; i < one.Pixels.size(); i++)
				count += std::abs(int(one.Pixels[i]) - int(expected.Pixels[i])) > 3;
			return count;
		};
		CHECK_LT(different(moved), 100); // Of 920,000: an edge may fall a hair to the side.
		CHECK_GT(different(unmoved), 50000);
	}

	// The file changes: the mesh and the skeleton that are drawn are the new ones.
	*stage.Scene->TryGet<MeshRenderer>(stage.Scene->ChildrenOf(skinned)[0]) = {plateMesh, {}, true};
	const Image before = stage.Picture();
	plate.Set("nodes", R"([{"name": "Plate", "mesh": 0, "skin": 0}, {"name": "Bone", "translation": [0, 0, -9]}])");
	REQUIRE(WriteFile(stage.Folder / "Showcase/Plate.glb", plate.AsBinary()).IsOk());
	stage.Assets.Refresh();
	CHECK_NE(stage.Picture().Pixels, before.Pixels);
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("A mesh that lies about is not moved by the joints of a figure that has the same one")
{
	// As the weapons of a figure, of which more lie on the ground. In the outliner they are before it or after it.
	const auto draw = [](bool isFigureFirst)
	{
		Stage stage({"Mannequin"});
		SetGround(stage);
		const auto putStill = [&]
		{
			const Entity still = stage.PutModel(s_Mannequin);
			stage.Scene->TryGet<Transform>(still)->Position = vec3(1, 0, 0);
			stage.Scene->Remove<Animator>(still);
		};
		if (!isFigureFirst)
			putStill();
		PutFigure(stage, vec3(-1, 0, 0), "Run", 0.2f);
		if (isFigureFirst)
			putStill();
		stage.Look(vec3(0, 1.5f, 5), vec3(0, 0.9f, 0));
		const Image image = stage.Picture();
		CHECK_EQ(stage.Renderer->Statistics().Skinned, 1);
		CHECK_EQ(stage.Errors(), 0);
		return image;
	};
	CHECK_EQ(draw(true).Pixels, draw(false).Pixels);
}

TEST_SUITE_END();
