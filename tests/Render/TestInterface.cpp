// What the editor's window is made of, drawn into a texture.
#include "AutoTilePicture.h"
#include "Editor/CountedAssets.h"
#include "Editor/WalkingGraph.h"
#include "Editor/Window/InterfaceRenderer.h"
#include "Editor/Window/Tiles/TileTools.h"
#include "Editor/Window/Widgets.h"
#include "Engine/Assets/BuiltIn.h"
#include "Engine/Core/File.h"
#include "Render/Stage.h"
#include "Render/WindowStage.h"
#include "Unit/SoundMaker.h"

#include <doctest/doctest.h>

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <iostream>
#include <map>

namespace
{

using namespace Engine;
using namespace Engine::Editor;

// The interface at this size and scale, after as many pictures as it takes to come to rest.
Image DrawInterface(GraphicsDevice& card, uvec2 size, float scale, const std::function<void()>& contents)
{
	nvrhi::IDevice* device = card.Nvrhi();
	const nvrhi::TextureHandle texture = device->createTexture(nvrhi::TextureDesc()
			.setWidth(size.x)
			.setHeight(size.y)
			.setFormat(nvrhi::Format::RGBA8_UNORM)
			.setIsRenderTarget(true)
			.enableAutomaticStateTracking(nvrhi::ResourceStates::RenderTarget));
	const nvrhi::FramebufferHandle target =
		device->createFramebuffer(nvrhi::FramebufferDesc().addColorAttachment(texture));
	Result<std::unique_ptr<Ui::InterfaceRenderer>> renderer = Ui::InterfaceRenderer::Create(device);
	REQUIRE(renderer);
	Ui::Interface interface;
	const nvrhi::CommandListHandle commands = device->createCommandList();
	for (int i = 0; i < 4; i++)
	{
		interface.MakeCurrent();
		ImGuiIO& io = ImGui::GetIO();
		io.DisplaySize = ImVec2(float(size.x), float(size.y));
		io.DeltaTime = 1.0f / 60;
		interface.Begin(scale);
		contents();
		interface.End();
		commands->open();
		commands->clearTextureFloat(texture, nvrhi::AllSubresources, nvrhi::Color(0, 0, 0, 1));
		(*renderer)->Draw(commands, target, interface.Picture());
		commands->close();
		device->executeCommandList(commands);
	}
	Result<Image> image = card.ReadBack(texture);
	REQUIRE(image);
	return image.Take();
}

void ShowWidgets()
{
	using namespace Ui;
	const ImGuiViewport* screen = ImGui::GetMainViewport();
	ImGui::SetNextWindowPos(screen->Pos);
	ImGui::SetNextWindowSize(screen->Size);
	ImGui::Begin("Widgets", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove);
	Ui::Button("Save", Icon::Save);
	ImGui::SameLine();
	Ui::Button("Modelling", Icon::Cube, {.IsOn = true});
	ImGui::SameLine();
	Ui::Button("Create", Icon::Plus, {.IsFlat = false, .Opens = true});
	ImGui::SameLine();
	Ui::Button("Errors", Icon::Error, {.IsOn = true, .IsQuiet = true, .IconColor = s_Colors.Bad, .Count = "12"});
	ImGui::SameLine();
	Ui::Button("Cannot", Icon::Undo, {.IsEnabled = false, .IsFlat = false});
	ToolGap();
	Pill("view", Icon::Perspective, "View", {.Opens = true}, "");
	ImGui::SameLine();
	Pill("snap", Icon::Magnet, "", {.IsOn = true, .Corners = ImDrawFlags_RoundLeft}, "");
	ImGui::SameLine(0, 0);
	Pill("snap to", Icon::Grid, "", {.Opens = true, .Corners = ImDrawFlags_RoundRight}, "");

	static std::string search, words = "Wall by the gate";
	static double x = -12.5, y = 0.25, share = 0.35;
	static bool isOn = true, isOff = false, isOpen = true;
	static int choice = 1;
	static vec4 color(1.0f, 0.45f, 0.1f, 1);
	const std::string choices[] = {"Point", "Spot", "Sun"};
	Section("Transform", isOpen, Icon::Move, "changed");
	constexpr const char* names[] = {"##x", "##y", "##z"};
	constexpr const char* letters[] = {"X", "Y", "Z"};
	double* numbers[] = {&x, &y, &x};
	for (int i = 0; i < 3; i++)
	{
		NumberField(names[i], *numbers[i],
			{.Unit = "m", .IsMixed = i == 2, .Axis = s_Colors.Axis(i), .Letter = letters[i]}, Pixels(120));
		ImGui::SameLine();
	}
	ImGui::NewLine();
	NumberField("##share", share, {.Low = 0, .High = 1}, Pixels(180));
	ImGui::SameLine();
	CheckBox("##on", isOn);
	ImGui::SameLine();
	CheckBox("##off", isOff);
	ImGui::SameLine();
	CheckBox("##some", isOff, true);
	ImGui::SameLine();
	ChoiceField("##choice", choice, choices, Pixels(140));
	ImGui::SameLine();
	ColorField("##color", color, false, Pixels(120));
	SearchField("search", "Search", search, Pixels(240));
	ImGui::SameLine();
	TextField("##words", words, Pixels(240));

	const float size = Pixels(20), step = Pixels(30);
	ImVec2 at = ImGui::GetCursorScreenPos();
	const float left = at.x;
	for (int i = 1; i < int(Icon::Count); i++)
	{
		if (at.x + step > screen->Size.x)
			at = ImVec2(left, at.y + step);
		DrawIcon(ImGui::GetWindowDrawList(), Icon(i), at, size, s_Colors.Text);
		at.x += step;
	}
	at = ImVec2(left, at.y + step);
	const FolderLook looks[] = {
		{}, {.IsOpen = true}, {.Mark = Icon::Sphere}, {.Mark = Icon::Sun, .Color = IM_COL32(190, 90, 60, 255)}};
	for (const FolderLook& look : looks)
	{
		DrawFolder(ImGui::GetWindowDrawList(), at, Pixels(72), look);
		at.x += Pixels(84);
	}
	ImGui::End();
}

// Something to look at: a few shapes on a floor, a lamp, a camera and the sky.
void FillScene(WindowStage& stage)
{
	const auto put = [&](const char* name, const char* shape, vec3 position, vec3 scale, vec4 color, float roughness)
	{
		const std::string material =
			stage
				.Run("Asset.Create",
					WriteJson(Json::MakeObject({{"Path", std::string("Materials/") + name + ".material"},
						{"Values", Json::MakeObject({{"Color", ToJson(color)}, {"Roughness", roughness}})}})))
				.Find("Asset")
				->AsString();
		return stage
			.Run("Entity.Create",
				WriteJson(Json::MakeObject({{"Name", name},
					{"Components", Json::MakeObject({{"Transform", Json::MakeObject({{"Position", ToJson(position)},
																	   {"Scale", ToJson(scale)}})},
									   {"MeshRenderer", Json::MakeObject({{"Mesh", BuiltInMesh(shape).ToText()},
															{"Materials", Json::MakeArray({material})}})}})}})))
			.Find("Entity")
			->AsString();
	};
	put("Floor", "Plane", vec3(0), vec3(20, 1, 20), vec4(0.35f, 0.36f, 0.38f, 1), 0.8f);
	const std::string crate = put("Crate", "Cube", vec3(-1.4f, 0.5f, 0), vec3(1), vec4(0.7f, 0.32f, 0.12f, 1), 0.6f);
	put("Ball", "Sphere", vec3(0.4f, 0.6f, 0.6f), vec3(1.2f), vec4(0.12f, 0.35f, 0.7f, 1), 0.25f);
	put("Pillar", "Cylinder", vec3(2, 1.5f, -1), vec3(0.8f, 3, 0.8f), vec4(0.6f, 0.6f, 0.55f, 1), 0.5f);
	stage.Run("Entity.Create",
		R"({"Name": "Sun", "Components": {"Transform": {"Rotation": [-42, 35, 0]}, "DirectionalLight": {}}})");
	stage.Run("Entity.Create", R"({"Name": "Sky", "Components": {"Atmosphere": {}}})");
	stage.Run("Entity.Create",
		R"({"Name": "Lamp", "Components": {"Transform": {"Position": [-2.6, 2, 1.2]}, "PointLight": {"Color": [1, 0.6, 0.2], "Intensity": 12}}})");
	stage.Run("Entity.Create",
		R"({"Name": "Camera", "Components": {"Transform": {"Position": [3.4, 1.7, 3], "Rotation": [-12, 40, 0]}, "Camera": {}}})");
	stage.Run("View.Set", R"({"From": [4.5, 3.4, 6.5], "At": [0, 0.7, 0]})");
	stage.Run("Selection.Set", WriteJson(Json::MakeObject({{"Entities", Json::MakeArray({crate})}})));
	stage.Shared().Settings().Tool = GizmoTool::Move;
}

struct Edge // For a panel of a plugin.
{
	float Width = 0.3f;
	bool IsRaised = true;
	vec3 Color{0.55f, 0.5f, 0.42f};
};
void Describe(StructBuilder<Edge>& type)
{
	type.Name("Edge").Field("Width", &Edge::Width, {.Unit = "m", .Min = 0, .Max = 2});
	type.Field("IsRaised", &Edge::IsRaised);
	type.Field("Color", &Edge::Color, {.IsColor = true});
}

} // namespace

TEST_SUITE_BEGIN("Interface");

TEST_CASE("The whole window")
{
	WindowStage stage;
	stage.MakeProject();
	FillScene(stage);
	const Image image = stage.Picture();
	CHECK(Tests::CheckAgainstReference("Window", image) == "");
	CHECK_EQ(stage.Complaints(), "");
}

TEST_CASE("What the selected camera sees, in the corner of the viewport")
{
	WindowStage stage;
	stage.MakeProject();
	FillScene(stage);
	for (const World::OutlineEntry& entry : stage.Editor->Scene().Outline())
		if (stage.Editor->Scene().Has<Camera>(entry.At))
			stage.Shared().Select({stage.Editor->Scene().IdOf(entry.At)});
	CHECK(Tests::CheckAgainstReference("WindowCameraPreview", stage.Picture()) == "");
	// In the shape somebody pulled it to, which the camera's lines have as well.
	stage.Shared().Settings().Overlays.CameraPreviewWidth = 0.2f;
	stage.Shared().Settings().Overlays.CameraPreviewShape = 0.7f;
	CHECK(Tests::CheckAgainstReference("WindowCameraPreviewTall", stage.Picture()) == "");
	// Which they keep without the picture, and where several cameras are selected.
	stage.Run("Entity.Create", R"({"Name": "Second", "Components": {"Transform": {"Position": [-2, 1.5, 2]},
		"Camera": {}}})");
	std::vector<EntityId> cameras;
	for (const World::OutlineEntry& entry : stage.Editor->Scene().Outline())
		if (stage.Editor->Scene().Has<Camera>(entry.At))
			cameras.push_back(stage.Editor->Scene().IdOf(entry.At));
	stage.Shared().Select(cameras);
	stage.Shared().Settings().Overlays.CameraPreview = false;
	CHECK(Tests::CheckAgainstReference("WindowCameraLines", stage.Picture()) == "");
	CHECK_EQ(stage.Complaints(), "");
}

TEST_CASE("Light that bounces comes to rest although a selected camera shows it a second time")
{
	WindowStage stage;
	stage.MakeProject();
	FillScene(stage);
	if (!stage.Card->Adapter().RayTracing)
	{
		MESSAGE("not tried: this card traces no rays");
		return;
	}
	// So many places that one picture does not compute their light from nothing.
	stage.Run("Entity.Create", R"({"Name": "Light", "Components": {"Transform": {"Position": [0, 1, 0]},
		"GlobalIllumination": {"Size": [16, 4, 16], "Spacing": 0.9}}})");
	for (const World::OutlineEntry& entry : stage.Editor->Scene().Outline())
		if (stage.Editor->Scene().Has<Camera>(entry.At))
			stage.Shared().Select({stage.Editor->Scene().IdOf(entry.At)});
	stage.Rest();
	stage.FinishPictures();
	int pictures = 0;
	do
	{
		stage.Shared().IsAwake = false;
		stage.Step();
	} while (stage.Shared().IsAwake && ++pictures < 300);
	CHECK_LT(pictures, 300);
	CHECK_EQ(stage.Complaints(), "");
}

TEST_CASE("The scene as lines, chosen in the viewport's menu or by its keys")
{
	WindowStage stage;
	stage.MakeProject();
	FillScene(stage);
	stage.Rest();
	// How much of the viewport is the plain ground on which lines are drawn.
	const ImRect place = stage.Item("Viewport/picture").Place;
	const auto shareOfGround = [&](const Image& image)
	{
		int count = 0, all = 0;
		for (auto y = uint32_t(place.Min.y); y < uint32_t(place.Max.y); y++)
			for (auto x = uint32_t(place.Min.x); x < uint32_t(place.Max.x); x++, all++)
			{
				const uint8_t* pixel = image.At(x, y);
				count += std::abs(pixel[0] - 33) <= 2 && std::abs(pixel[1] - 35) <= 2 && std::abs(pixel[2] - 39) <= 2;
			}
		return static_cast<float>(count) / static_cast<float>(all);
	};
	CHECK_LT(shareOfGround(stage.Picture()), 0.1f);
	stage.Click("Viewport/view mode");
	stage.Rest();
	stage.Click("Wireframe");
	stage.MoveTo({800, 890}); // Where it opens no hint over the picture.
	const Image lines = stage.Picture();
	CHECK_GT(shareOfGround(lines), 0.4f);
	// The grid, the gizmo and the line around what is selected are as they are over the finished picture.
	CHECK(Tests::CheckAgainstReference("WindowWireframe", lines) == "");
	stage.Press(ImGuiMod_Alt | ImGuiKey_1);
	CHECK_LT(shareOfGround(stage.Picture()), 0.1f);
	stage.Press(ImGuiMod_Alt | ImGuiKey_4);
	CHECK_GT(shareOfGround(stage.Picture()), 0.4f);
	CHECK_EQ(stage.Complaints(), "");
}

TEST_CASE("The lighting in its few settings, and the sun as something to grab")
{
	WindowStage stage;
	stage.MakeProject();
	FillScene(stage);
	for (const World::OutlineEntry& entry : stage.Editor->Scene().Outline())
		if (stage.Editor->Scene().Has<Atmosphere>(entry.At))
			stage.Shared().Select({stage.Editor->Scene().IdOf(entry.At)});
	stage.Shared().Settings().Tool = GizmoTool::Rotate;
	stage.Shared().Show(Ui::PanelId::Lighting);
	stage.Rest();
	CHECK(Tests::CheckAgainstReference("WindowLighting", stage.Picture()) == "");
	CHECK_EQ(stage.Complaints(), "");
}

TEST_CASE("Light that bounces: its box in the viewport, and its few settings")
{
	WindowStage stage;
	stage.MakeProject();
	const auto put = [&](const char* name, vec3 position, vec3 size, vec4 color)
	{
		const Json made = stage.Run("Asset.Create",
			std::format(R"({{"Path": "{}.material", "Values": {{"Color": [{}, {}, {}, 1], "Roughness": 1}}}})", name,
				color.x, color.y, color.z));
		stage.Run("Entity.Create",
			std::format(R"({{"Name": "{}", "Parent": null, "Components": {{"Transform": {{"Position": [{}, {}, {}],
				"Scale": [{}, {}, {}]}}, "MeshRenderer": {{"Mesh": "{}", "Materials": ["{}"]}}}}}})",
				name, position.x, position.y, position.z, size.x, size.y, size.z, BuiltInMesh("Cube").ToText(),
				made.Find("Asset")->AsString()));
	};
	put("Floor", vec3(0, -0.1f, 0), vec3(5, 0.2f, 4), vec4(0.75f));
	put("Back", vec3(0, 1.4f, -1.9f), vec3(4.6f, 2.8f, 0.2f), vec4(0.75f));
	put("Red", vec3(-2.4f, 1.4f, 0), vec3(0.2f, 2.8f, 4), vec4(0.75f, 0.06f, 0.05f, 1));
	put("Green", vec3(2.4f, 1.4f, 0), vec3(0.2f, 2.8f, 4), vec4(0.08f, 0.55f, 0.08f, 1));
	put("Block", vec3(0.6f, 0.5f, -0.4f), vec3(1), vec4(0.75f));
	stage.Run("Entity.Create", R"({"Name": "Lamp", "Parent": null, "Components": {
		"Transform": {"Position": [-0.6, 2.2, 0.4]}, "PointLight": {"Intensity": 4, "Range": 20}}})");
	stage.Run("View.Set", R"({"From": [0, 2.4, 6.5], "At": [0, 1.2, 0]})");
	stage.Shared().Show(Ui::PanelId::Lighting);
	stage.Rest();
	stage.Click("Lighting/Add Global Illumination");
	stage.MoveTo({800, 890}); // Where it opens no hint over the picture.
	if (!stage.Card->Adapter().RayTracing)
	{
		CHECK_EQ(stage.Complaints(), "");
		MESSAGE("without ray tracing there is no light to look at");
		return;
	}
	for (int i = 0; i < 220; i++) // Until the light has settled.
		stage.Step();
	CHECK(Tests::CheckAgainstReference("WindowBounces", stage.Picture()) == "");
	CHECK_EQ(stage.Complaints(), "");
}

TEST_CASE("The settings of the project: what the keys, the mouse and a gamepad mean")
{
	WindowStage stage;
	stage.MakeProject();
	stage.Run("Project.Set", R"({"Values": {"Input.Actions": [
		{"Name": "Move", "Kind": "Vector", "Bindings": [{"Control": "W", "Part": "Y"},
			{"Control": "A", "Scale": -1}, {"Control": "S", "Part": "Y", "Scale": -1}, {"Control": "D"},
			{"Control": "GamepadLeftX"}, {"Control": "GamepadLeftY", "Part": "Y"}]},
		{"Name": "Look", "Kind": "Vector", "Bindings": [{"Control": "MouseX", "Scale": 0.1},
			{"Control": "MouseY", "Part": "Y", "Scale": 0.1}]},
		{"Name": "Jump", "Bindings": [{"Control": "Space"}, {"Control": "GamepadSouth"}]},
		{"Name": "Wave"}]}})");
	stage.Shared().Actions.Run(Ui::ActionId::ProjectSettings);
	stage.Rest();
	stage.Click("Project Settings/Input##page");
	stage.Rest();
	stage.Click("Project Settings/##action 0");
	const Image image = stage.Picture();
	CHECK(Tests::CheckAgainstReference("ProjectSettings", image) == "");
	stage.Click("Project Settings/Window##page");
	stage.Rest();
	CHECK_EQ(Tests::CheckAgainstReference("ProjectSettingsWindow", stage.Picture()), "");
	CHECK_EQ(stage.Complaints(), "");
}

TEST_CASE("The question before a game is exported")
{
	WindowStage stage;
	stage.MakeProject();
	stage.Shared().Known()->ExportFolder = "C:/Games/Courtyard";
	stage.Run("Project.Set", R"({"Values": {"StartScene": "Scenes/Main.scene"}})");
	stage.Shared().Actions.Run(Ui::ActionId::Export);
	stage.Rest();
	CHECK_EQ(Tests::CheckAgainstReference("ExportQuestion", stage.Picture()), "");
	CHECK_EQ(stage.Complaints(), "");
}

TEST_CASE("A sound in the scene, with its distances and the row to listen to it")
{
	WindowStage stage;
	stage.MakeProject();
	FillScene(stage);
	const std::filesystem::path sounds = stage.Folder / "Courtyard/Sounds";
	std::filesystem::create_directories(sounds);
	REQUIRE(WriteFile(sounds / "Brook.wav", Tests::MakeWav(Tests::Tone(200, 48000 * 4))));
	stage.Run("Asset.Refresh");
	const std::string brook =
		stage.Run("Asset.List", R"({"Kind": "Sound"})").Find("Assets")->AsArray()[0].Find("Asset")->AsString();
	const std::string source =
		stage
			.Run("Entity.Create",
				R"({"Name": "Brook", "Components": {"Transform": {"Position": [0.4, 0.3, 0.6]}, "SoundSource":
				{"Loops": true, "Near": 1, "Far": 3, "Sound": ")" +
					brook + "\"}}}")
			.Find("Entity")
			->AsString();
	stage.Run("Entity.Create",
		R"({"Name": "Ears", "Components": {"Transform": {"Position": [-2, 1.6, -1]}, "SoundListener": {}}})");
	stage.Run("Selection.Set", R"({"Entities": [")" + source + "\"]}");
	const Image image = stage.Picture();
	CHECK(Tests::CheckAgainstReference("WindowSound", image) == "");
	CHECK_EQ(stage.Complaints(), "");
}

TEST_CASE("An effect of particles in the scene, and on the page VFX while it is made")
{
	WindowStage stage;
	stage.MakeProject();
	FillScene(stage);
	const auto turnToPage = [&]
	{
		stage.Shared().Show(Ui::PanelId::Effects);
		stage.Rest();
		stage.MoveTo({600, 300});
		for (int i = 0; i < 60; i++)
			stage.Step();
	};
	turnToPage();
	CHECK(Tests::CheckAgainstReference("WindowEffectNone", stage.Picture()) == "");

	const std::string effect =
		stage.Run("Asset.Create", R"({"Path": "Effects/Campfire.particles"})").Find("Asset")->AsString();
	stage.Run("Asset.Set", std::format(R"({{"Asset": "{}", "Values": {{"Emitters": []}}}})", effect));
	for (const char* emitter : {"Fire", "Smoke", "Sparks"})
		stage.Run("Particles.AddEmitter", std::format(R"({{"Effect": "{}", "From": "{}"}})", effect, emitter));
	stage.Run("Entity.Create",
		std::format(R"({{"Name": "Campfire", "Components": {{"Transform": {{"Position": [-1.4, 0.1, 1.2]}},
				"ParticleSource": {{"Effect": "{}", "Seed": 1}}}}}})",
			effect));
	stage.Rest();
	stage.Shared().SelectedAssets = {*AssetId::Parse(effect)};
	stage.Shared().IsAssetInDetails = true;
	turnToPage();
	stage.Click("emitter 1 Start 2");
	turnToPage();
	CHECK(Tests::CheckAgainstReference("WindowEffect", stage.Picture()) == "");

	// With more room, and an emitter that begins later, ends, and has a burst.
	stage.Run("Asset.Set",
		std::format(R"({{"Asset": "{}", "Values": {{"Emitters[0].Loops": false, "Emitters[0].Duration": 1.5,
				"Emitters[1].Loops": false, "Emitters[1].Delay": 0.8, "Emitters[1].IsOn": false,
				"Emitters[2].Loops": false, "Emitters[2].Delay": 1, "Emitters[2].Bursts": [{{"At": 0.2, "Times": 3}}]}}}})",
			effect));
	stage.HalveBelowViewport();
	stage.Click("emitter 2");
	turnToPage();
	CHECK(Tests::CheckAgainstReference("WindowEffectTall", stage.Picture()) == "");
	CHECK_EQ(stage.Complaints(), "");
}

TEST_CASE("Scripts of a thing, with their values and a mistake")
{
	WindowStage stage;
	stage.MakeProject();
	FillScene(stage);
	const auto make = [&](const char* path, const char* text)
	{ stage.Run("Script.Create", WriteJson(Json::MakeObject({{"Path", path}, {"Text", text}}))); };
	make("Scripts/Player.lua", R"(-- Walks about and collects lamps.
local Player = {}
Player.Values = {
	{"Speed", 4, Min = 0, Max = 20, Unit = "m/s", Note = "On the ground"},
	{"Lives", 3, Whole = true},
	{"CanFly", false},
	{"Start", Vec3(1, 0, 3)},
	{"Colour", Color(0.9, 0.35, 0.1)},
	{"Level", "Easy", Choices = {"Easy", "Hard"}},
	{"Follows", Kind = "Entity"},
}

function Player:Update(seconds)
	self.Entity.Transform.Position = self.Entity.Transform.Position + Vec3(0, 0, -self.Speed * seconds)
end

return Player
)");
	make("Scripts/Lamp.lua", "local Lamp = {}\n\nfunction Lamp:Update(\nend\n\nreturn Lamp\n");
	stage.Shared().Dialogs.OpenText = [](const std::filesystem::path&, int) {};
	const std::string player =
		stage.Run("Entity.Create", R"({"Name": "Player", "Components": {"Transform": {}}})").Find("Entity")->AsString();
	for (const char* script : {"Scripts/Player.lua", "Scripts/Lamp.lua"})
		stage.Run("Script.Attach", std::format(R"({{"Entities": ["{}"], "Script": "{}"}})", player, script));
	stage.Run("Script.SetValues",
		std::format(
			R"({{"Entities": ["{}"], "Script": "Scripts/Player.lua", "Values": {{"Speed": 7, "Level": "Hard"}}}})",
			player));
	stage.Run("Selection.Set", R"({"Entities": [")" + player + "\"]}");
	CHECK(Tests::CheckAgainstReference("WindowScripts", stage.Picture()) == "");
	for (const AssetEntry* entry : stage.Editor->Assets().All())
		if (entry->Name == "Player" && entry->Kind == "Script")
			stage.Shared().ShowAsset(entry->Id);
	stage.Rest();
	stage.Click("Content Browser/Player");
	CHECK(Tests::CheckAgainstReference("WindowScriptText", stage.Picture()) == "");
	CHECK_EQ(stage.Complaints(), "");
}

TEST_CASE("Copies of a prefab, what is different about one of them, and the prefab when it is open")
{
	WindowStage stage;
	stage.MakeProject();
	FillScene(stage);
	stage.Run("Scene.Save", R"({"Path": "Scenes/Yard.scene"})");
	const auto make = [&](const char* name, const std::string& parent, const std::string& components)
	{
		return stage
			.Run("Entity.Create", std::format(R"({{"Name": "{}", "Parent": {}, "Components": {}}})", name,
									  parent.empty() ? "null" : "\"" + parent + "\"", components))
			.Find("Entity")
			->AsString();
	};
	const auto shape = [](const char* mesh, const char* place)
	{
		return std::format(
			R"({{"Transform": {}, "MeshRenderer": {{"Mesh": "{}"}}}})", place, BuiltInMesh(mesh).ToText());
	};
	const std::string lamp = make("Garden Lamp", "", R"({"Transform": {"Position": [-0.6, 0, 1.6]}})");
	make("Post", lamp, shape("Cylinder", R"({"Position": [0, 0.5, 0], "Scale": [0.08, 1, 0.08]})"));
	const std::string bulb =
		make("Bulb", lamp, shape("Sphere", R"({"Position": [0, 1.1, 0], "Scale": [0.25, 0.25, 0.25]})"));
	stage.Run("Component.Add",
		std::format(R"({{"Entities": ["{}"], "Component": "PointLight", "Fields": {{"Intensity": 5}}}})", bulb));
	stage.Run("Prefab.Create", std::format(R"({{"Entity": "{}", "Path": "Prefabs/Garden Lamp.prefab"}})", lamp));
	const std::string prefab =
		stage.Run("Asset.List", R"({"Kind": "Prefab"})").Find("Assets")->AsArray()[0].Find("Asset")->AsString();
	for (const char* place :
		{R"("Garden Lamp 2", "Position": [1, 0, 2])", R"("Garden Lamp 3", "Position": [-2, 0, 0.8])"})
		stage.Run("Prefab.Place", std::format(R"({{"Prefab": "{}", "Name": {}}})", prefab, place));

	// The second one shines blue and has lost its post's mesh.
	const World& world = stage.Editor->Scene();
	const std::vector<Entity>& tops = world.ChildrenOf(Entity::None);
	const std::vector<Entity>& parts = world.ChildrenOf(tops[tops.size() - 2]);
	const std::string post = world.IdOf(parts[0]).ToText(), other = world.IdOf(parts[1]).ToText();
	stage.Run("Component.Set",
		std::format(
			R"({{"Entities": ["{}"], "Component": "PointLight", "Values": {{"Color": [0.3, 0.5, 1], "Range": 4}}}})",
			other));
	stage.Run("Component.Add", std::format(R"({{"Entities": ["{}"], "Component": "Collider"}})", other));
	stage.Run("Component.Remove", std::format(R"({{"Entities": ["{}"], "Component": "MeshRenderer"}})", post));
	stage.Run("Selection.Set", std::format(R"({{"Entities": ["{}"]}})", other));
	CHECK(Tests::CheckAgainstReference("WindowPrefabs", stage.Picture()) == "");
	stage.Click("Details/changes");
	CHECK(Tests::CheckAgainstReference("WindowPrefabChanges", stage.Picture()) == "");
	stage.Press(ImGuiKey_Escape);

	stage.Run("Scene.Save");
	stage.Rest();
	stage.Click("Details/Open");
	CHECK(Tests::CheckAgainstReference("WindowPrefabOpen", stage.Picture()) == "");
	CHECK_EQ(stage.Complaints(), "");
}

// What is seen while one plays, and a menu.
struct GameInterface
{
	explicit GameInterface(WindowStage& stage)
		: Stage(stage)
	{
		Play = Make(R"({"Kind": "Canvas", "Name": "Play", "Size": [1280, 720]})");
		const std::string life =
			Make(R"({"Kind": "Panel", "Name": "Life", "Parent": "$", "TopLeft": [32, 32], "Size": [360, 92]})", Play);
		Make(R"({"Kind": "Text", "Name": "Name", "Parent": "$", "TopLeft": [20, 12], "Text": "Wanderer"})", life);
		Make(R"({"Kind": "Bar", "Name": "Health", "Parent": "$", "TopLeft": [20, 56], "Size": [320, 18]})", life);
		Slots = Make(
			R"({"Kind": "Row", "Name": "Slots", "Parent": "$", "TopLeft": [440, 616], "Size": [400, 72], "Anchor": "Bottom"})",
			Play);
		for (int i = 0; i < 4; i++)
			Make(R"({"Kind": "Panel", "Name": "Slot", "Parent": "$", "Size": [72, 72]})", Slots);
		Make(
			R"({"Kind": "Text", "Name": "Score", "Parent": "$", "TopLeft": [1130, 36], "Text": "12 450", "Anchor": "TopRight"})",
			Play);

		Menu = Make(R"({"Kind": "Canvas", "Name": "Pause", "Size": [1280, 720]})");
		List = Make(
			R"({"Kind": "Column", "Name": "List", "Parent": "$", "TopLeft": [480, 220], "Size": [320, 280], "Anchor": "Middle"})",
			Menu);
		for (const char* text : {"Continue", "Settings", "Leave"})
			Buttons.push_back(
				Make(std::format(R"({{"Kind": "Button", "Name": "{0}", "Parent": "$", "Text": "{0}"}})", text), List));
	}
	std::string Make(std::string arguments, const std::string& parent = {})
	{
		if (const size_t at = arguments.find('$'); at != std::string::npos)
			arguments.replace(at, 1, parent);
		return Stage.Run("Interface.Create", arguments).Find("Entity")->AsString();
	}

	WindowStage& Stage;
	std::string Play, Slots, Menu, List;
	std::vector<std::string> Buttons;
};

TEST_CASE("The Interface page of a scene that has no Canvas yet")
{
	WindowStage stage;
	stage.MakeProject();
	FillScene(stage);
	stage.Shared().Show(Ui::PanelId::GameInterface);
	CHECK(Tests::CheckAgainstReference("InterfacePageNone", stage.Picture()) == "");
	CHECK_EQ(stage.Complaints(), "");
}

TEST_CASE("The Interface page: the Canvases of a game with one thing selected")
{
	WindowStage stage;
	stage.MakeProject();
	stage.HalveBelowViewport();
	FillScene(stage);
	GameInterface made(stage);
	const std::string small = made.Make(R"({"Kind": "Canvas", "Name": "Shop", "Size": [640, 360]})");
	made.Make(R"({"Kind": "Panel", "Name": "Goods", "Parent": "$", "TopLeft": [40, 40], "Size": [560, 100]})", small);
	stage.Run("Interface.Wrap",
		R"({"Entities": [")" + made.Menu + R"(", ")" + small + R"("], "Kind": "Folder", "Name": "Menus"})");
	stage.Run("Selection.Set", R"({"Entities": [")" + made.Slots + "\"]}");
	stage.Shared().Show(Ui::PanelId::GameInterface);
	stage.Rest();
	stage.Click("Interface/##camera Play"); // Behind this one the game is seen, and behind the others it is dark.
	stage.MoveTo({400, 300});
	stage.Rest();
	const Image image = stage.Picture();
	CHECK(Tests::CheckAgainstReference("InterfacePage", image) == "");
	CHECK_EQ(stage.Complaints(), "");
}

TEST_CASE("Light that bounces comes to rest although the game is seen behind a Canvas as well")
{
	WindowStage stage;
	stage.MakeProject();
	stage.HalveBelowViewport();
	FillScene(stage);
	if (!stage.Card->Adapter().RayTracing)
	{
		MESSAGE("not tried: this card traces no rays");
		return;
	}
	stage.Run("Entity.Create", R"({"Name": "Light", "Components": {"Transform": {"Position": [0, 1, 0]},
		"GlobalIllumination": {"Size": [16, 4, 16], "Spacing": 0.9}}})");
	std::string lamp;
	for (const World::OutlineEntry& entry : stage.Editor->Scene().Outline())
		if (stage.Editor->Scene().Has<PointLight>(entry.At))
			lamp = stage.Editor->Scene().IdOf(entry.At).ToText();
	const GameInterface made(stage);
	stage.Shared().Show(Ui::PanelId::GameInterface);
	stage.Rest();
	stage.Click("Interface/##camera Play");
	bool turnsToLines = false;
	SUBCASE("The viewport shows it too") {}
	SUBCASE("The viewport shows lines, which have no light")
	{
		stage.Press(ImGuiMod_Alt | ImGuiKey_4);
	}
	SUBCASE("The viewport shows it no longer") // With whose pictures it went on until then.
	{
		turnsToLines = true;
	}
	stage.MoveTo({400, 300});
	const auto picturesUntilRest = [&]
	{
		int pictures = 0;
		do
		{
			stage.Shared().IsAwake = false;
			stage.Step();
		} while (stage.Shared().IsAwake && ++pictures < 400);
		return pictures;
	};
	stage.Rest();
	stage.FinishPictures();
	CHECK_LT(picturesUntilRest(), 400);
	if (turnsToLines)
		stage.Press(ImGuiMod_Alt | ImGuiKey_4);
	// Another light has to go all the way through the room again.
	stage.Run("Component.Set",
		R"({"Entities": [")" + lamp + R"("], "Component": "PointLight", "Values": {"Intensity": 200}})");
	stage.Rest(); // So many pictures the window shows after any change.
	const int pictures = picturesUntilRest();
	CHECK_GT(pictures, 20); // As long as it takes, the window must not stand still.
	CHECK_LT(pictures, 400);
	const Result<Image> atRest = stage.Card->ReadBack(stage.Texture);
	REQUIRE(atRest);
	// It is drawn once a second whatever happens, and that is no beginning.
	stage.Seconds = 1.5f;
	stage.Step();
	stage.Seconds = 1 / 60.0f;
	CHECK_LT(picturesUntilRest(), 20);
	// Nor did it rest before all of the light was there.
	stage.Seconds = 1.5f;
	for (int i = 0; i < 40; i++)
		stage.Step();
	const Result<Image> later = stage.Card->ReadBack(stage.Texture);
	REQUIRE(later);
	const ImRect paper = stage.Item("Interface/canvas").Place;
	int greatest = 0;
	for (auto y = uint32_t(paper.Min.y); y < uint32_t(paper.Max.y); y++)
		for (auto x = uint32_t(paper.Min.x); x < uint32_t(paper.Max.x); x++)
			for (int channel = 0; channel < 3; channel++)
				greatest = std::max(greatest, std::abs(atRest->At(x, y)[channel] - later->At(x, y)[channel]));
	CHECK_LE(greatest, 1);
	CHECK_EQ(stage.Complaints(), "");
}

TEST_CASE("The Interface page: arrows to the Canvases that are opened, and what is asked at one of them")
{
	WindowStage stage;
	stage.MakeProject();
	stage.HalveBelowViewport();
	FillScene(stage);
	GameInterface made(stage);
	const std::string options = made.Make(R"({"Kind": "Canvas", "Name": "Options", "Size": [1280, 720]})");
	const std::string back = made.Make(
		R"({"Kind": "Button", "Name": "Back", "Parent": "$", "Text": "Back", "TopLeft": [480, 560], "Size": [320, 80]})",
		options);
	const auto link = [&](const std::string& from, const std::string& to, const std::string& by)
	{
		stage.Run("Interface.Link", std::format(R"({{"From": "{}", "To": "{}"{}}})", from, to,
										by.empty() ? "" : std::format(R"(, "By": "{}")", by)));
	};
	link(made.Play, made.Menu, ""); // Nobody has said yet what opens it.
	link(made.Menu, options, made.Buttons[1]);
	link(options, made.Menu, back);
	stage.Run("Selection.Set", R"({"Entities": []})");
	stage.Shared().Show(Ui::PanelId::GameInterface);
	stage.Rest();
	stage.Click("Interface/arrow Pause Options");
	stage.Rest();
	CHECK(Tests::CheckAgainstReference("InterfacePageLinks", stage.Picture()) == "");
	CHECK_EQ(stage.Complaints(), "");
}

TEST_CASE("The Interface page: a Canvas is filled with its colour, and nothing beside it is")
{
	WindowStage stage;
	stage.MakeProject();
	stage.HalveBelowViewport();
	const std::string canvas =
		stage.Run("Interface.Create", R"({"Kind": "Canvas", "Size": [480, 270]})").Find("Entity")->AsString();
	stage.Run("Component.Set",
		R"({"Entities": [")" + canvas + R"("], "Component": "Canvas", "Values": {"Color": [1, 0, 0, 1]}})");
	stage.Shared().Show(Ui::PanelId::GameInterface);
	const Image image = stage.Picture();
	const ImVec2 title = stage.PlaceOf("Interface/sheet Canvas"); // Its corner is below that, a little to the left.
	const auto isRed = [&](float x, float y)
	{
		const uint8_t* pixel = image.At(uint32_t(title.x - 34 + x), uint32_t(title.y + 12 + y));
		return pixel[0] > 250 && pixel[1] < 5 && pixel[2] < 5;
	};
	CHECK(isRed(20, 20));
	CHECK_FALSE(isRed(-20, 20));
	CHECK_EQ(stage.Complaints(), "");
}

TEST_CASE("What the Details show of a button, a text, a Canvas and a folder")
{
	WindowStage stage;
	stage.MakeProject();
	FillScene(stage);
	GameInterface made(stage);
	const std::string text = made.Make(
		R"({"Kind": "Text", "Name": "Title", "Parent": "$", "TopLeft": [500, 60], "Text": "Paused"})", made.Menu);
	stage.Run("Component.Set", R"({"Entities": [")" + made.Buttons[0] + R"("], "Component": "Image",
		"Values": {"Border": 2, "BorderColor": [1, 1, 1, 0.5], "Shadow": 12, "ShadowOffset": [0, 6]}})");
	const std::string folder =
		stage.Run("Interface.Wrap", R"({"Entities": [")" + made.Menu + R"("], "Kind": "Folder", "Name": "Menus"})")
			.Find("Entity")
			->AsString();
	stage.Shared().Show(Ui::PanelId::GameInterface);
	stage.Rest();
	const auto place = [] { return ImGui::FindWindowByName(Ui::PanelName("Details").c_str())->Rect(); };
	stage.Drag({place().GetCenter().x, place().Min.y - 1}, {place().GetCenter().x, 230}); // Higher.
	stage.Rest();
	const ImRect panel = place();
	const uint32_t width = uint32_t(panel.GetWidth()), height = uint32_t(panel.GetHeight());
	const std::pair<std::string, float> shown[] = {{made.Buttons[0], 0.0f}, {made.Buttons[0], -8.0f},
		{made.Buttons[0], -100.0f}, {text, 0.0f}, {made.Menu, 0.0f}, {folder, 0.0f}}; // And how far down.
	Image sheet(width * uint32_t(std::size(shown)), height);
	for (uint32_t i = 0; i < std::size(shown); i++)
	{
		stage.Run("Selection.Set", R"({"Entities": [")" + shown[i].first + "\"]}");
		stage.Rest();
		stage.Wheel(panel.GetCenter(), 100);
		stage.Wheel(panel.GetCenter(), shown[i].second);
		stage.MoveTo({400, 300});
		stage.Rest();
		const Image image = stage.Picture();
		for (uint32_t y = 0; y < height; y++)
			std::copy_n(
				image.At(uint32_t(panel.Min.x), uint32_t(panel.Min.y) + y), size_t(width) * 4, sheet.At(i * width, y));
	}
	CHECK(Tests::CheckAgainstReference("InterfaceDetails", sheet) == "");
	CHECK_EQ(stage.Complaints(), "");
}

TEST_CASE("The parts that the panels of plugins are made of")
{
	WindowStage stage;
	stage.MakeProject();
	const auto add = [&](const char* id, ViewIcon icon, std::function<void(PanelView&)> draw)
	{
		REQUIRE(stage.Editor->ForWindow().AddPanel("test", {.Id = id, .Label = id, .Icon = icon}, {},
			[draw = std::move(draw)](PanelView& view) -> Result<void>
			{
				draw(view);
				return {};
			}));
	};
	bool isPaved = true;
	int lanes = 2, side = 1, surface = 3;
	float width = 7.5f, wear = 0.35f;
	std::string name = "North road";
	vec3 color(0.2f, 0.22f, 0.25f);
	vec4 marks(1, 0.8f, 0.2f, 0.5f);
	Edge edge;
	const std::vector<std::string> sides = {"Left", "Both", "Right"}, surfaces = {"Mud", "Gravel", "Stone", "Asphalt"};
	add("Road", ViewIcon::Ruler,
		[&](PanelView& view)
		{
			if (view.Section("Road", "Road", ViewIcon::Ruler, "12 parts"))
			{
				view.TextField("Name", "Name", name);
				view.CheckBox("IsPaved", "Paved", isPaved);
				view.Number("Lanes", "Lanes", lanes, {.Low = 1, .High = 8});
				view.Number("Width", "Width", width, {.Unit = "m"});
				view.Number("Wear", "Wear", wear, {.Low = 0, .High = 1, .HasBar = true});
				view.Choice("Side", "Side", side, sides);
				view.Choice("Surface", "Surface", surface, surfaces, {.IsEnabled = false});
				view.Color("Color", "Color", color);
				view.Color("Marks", "Marks", marks);
				view.Value("Length", "1.2 km");
				view.Progress("Built", 0.6, "60 %");
			}
			if (view.Section("Edge", "Edge"))
				view.Fields("Edge", edge);
			view.SideBySide(3, PanelView::s_IconButton);
			view.Button("Build", "Build", {.Icon = ViewIcon::Play});
			view.Button("Clear", "Clear", {.IsEnabled = false});
			view.Button("More", "", {.Icon = ViewIcon::Dots, .IsFlat = true});
			view.Text("Follows the ground.");
			view.Text("Seen from above, and as long as it takes to need a second line.", TextTone::Dim);
			view.Text("Two parts are too steep.", TextTone::Warning);
		});
	std::string words;
	std::optional<size_t> rock = 1;
	uint64_t place = 11;
	Image sky(32, 8);
	add("Rocks", ViewIcon::Layers,
		[&](PanelView& view)
		{
			view.Search("Words", words);
			const auto entryOf = [](size_t index) -> ViewEntry
			{
				return {.Label = std::format("Rock {}", index + 1),
					.Remark = index % 2 ? "large" : "",
					.Icon = ViewIcon::Sphere,
					.Tone = index == 2   ? TextTone::Warning
							: index == 3 ? TextTone::Dim
										 : TextTone::Plain};
			};
			view.List("Rocks", 1000, entryOf, rock, 6);
			view.SideBySide(2);
			view.Number("Size", "Size", width);
			view.Button("Add", "Add", {.Icon = ViewIcon::Plus, .IsOn = true});
			view.Picture("Sky", sky, 60);
			view.Tree(
				"Places",
				[](uint64_t parent) -> std::vector<uint64_t>
				{
					if (parent == 0)
						return {1, 2};
					return parent == 1 ? std::vector<uint64_t>{10, 11} : std::vector<uint64_t>();
				},
				[](uint64_t number) -> ViewEntry
				{ return {.Label = std::format("Place {}", number), .Icon = ViewIcon::Map}; }, place);
		});
	add("Nothing", ViewIcon::Info,
		[](PanelView& view) { view.Nothing(ViewIcon::Map, "No places", "They come with a map"); });
	stage.Rest();
	const auto lies = [] { return ImGui::FindWindowByName(Ui::PanelName("Details").c_str())->Rect(); };
	stage.Drag({lies().GetCenter().x, lies().Min.y - 1}, {lies().GetCenter().x, 230}); // Higher.
	stage.Rest();
	const ImRect panel = lies();
	stage.ClickTab("test/Rocks");
	stage.Rest();
	stage.Click("test/Rocks/fold Place 1");
	stage.Rest();
	const auto paint = [&](uint8_t red)
	{
		for (uint32_t y = 0; y < sky.Height; y++)
			for (uint32_t x = 0; x < sky.Width; x++)
				for (const auto& [channel, value] : {std::pair(0, red), std::pair(1, uint8_t(x * 8)),
						 std::pair(2, uint8_t(255 - y * 30)), std::pair(3, uint8_t(255))})
					sky.At(x, y)[channel] = value;
	};
	paint(255);
	stage.Rest();
	paint(40); // It is shown as it is now.
	const uint32_t across = uint32_t(panel.GetWidth()), height = uint32_t(panel.GetHeight());
	const char* const shown[] = {"test/Road", "test/Rocks", "test/Nothing"};
	Image sheet(across * uint32_t(std::size(shown)), height);
	for (uint32_t i = 0; i < std::size(shown); i++)
	{
		stage.Click("Window"); // Its tab may be out of sight behind the others.
		stage.Click(std::string(shown[i]).substr(5));
		stage.MoveTo({400, 300});
		const Image image = stage.Picture();
		for (uint32_t y = 0; y < height; y++)
			std::copy_n(image.At(uint32_t(panel.Min.x), uint32_t(panel.Min.y) + y), size_t(across) * 4,
				sheet.At(i * across, y));
	}
	CHECK(Tests::CheckAgainstReference("PluginPanels", sheet) == "");
	CHECK_EQ(stage.Complaints(), "");
}

TEST_CASE("The Interface page in the middle of a drag, with the lines at which it stops")
{
	WindowStage stage;
	stage.MakeProject();
	stage.HalveBelowViewport();
	FillScene(stage);
	const GameInterface made(stage);
	stage.Shared().Show(Ui::PanelId::GameInterface);
	stage.Run("Selection.Set", R"({"Entities": [")" + made.List + "\"]}");
	stage.Rest();
	stage.Press(ImGuiKey_F);
	const ImVec2 from = stage.PlaceOf("Interface/box Continue");
	stage.ClickAt(from); // Into the column, and once more to the button.
	stage.ClickAt(from);
	stage.MoveTo(from);
	stage.Button(true);
	stage.MoveTo({from.x + 20, from.y + 20});
	const ImVec2 last = stage.PlaceOf("Interface/box Leave");
	stage.MoveTo({last.x + 40, last.y + 2});
	CHECK(Tests::CheckAgainstReference("InterfacePageRow", stage.Picture()) == "");
	stage.Button(false);
	stage.Rest();
	CHECK_EQ(stage.Editor->Scene().NameOf(stage.Editor->Scene().ChildrenOf(stage.Find(made.List))[1]), "Leave");

	stage.Press(ImGuiMod_Shift | ImGuiKey_Enter);
	const ImVec2 list = stage.PlaceOf("Interface/box List");
	stage.MoveTo({list.x - 60, list.y - 4});
	stage.Button(true);
	stage.MoveTo({list.x - 90, list.y - 30});
	stage.MoveTo({list.x - 61, list.y - 40});
	CHECK(Tests::CheckAgainstReference("InterfacePageLines", stage.Picture()) == "");
	stage.Button(false);
	CHECK_EQ(stage.Complaints(), "");
}

TEST_CASE("The Interface page on an upright screen, while a text is typed")
{
	WindowStage stage;
	stage.MakeProject();
	stage.HalveBelowViewport();
	FillScene(stage);
	const GameInterface made(stage);
	stage.Shared().Show(Ui::PanelId::GameInterface);
	stage.Rest();
	stage.Click("Interface/shape");
	stage.Rest();
	stage.Click("9:16");
	stage.Rest();
	const ImVec2 at = stage.PlaceOf("Interface/box Continue");
	stage.ClickAt(at); // The list. Then a double click into it, and one on the button.
	stage.Press(ImGuiKey_F);
	stage.Rest();
	const ImVec2 now = stage.PlaceOf("Interface/box Continue");
	for (int i = 0; i < 2; i++)
	{
		for (int j = 0; j < 4; j++)
			stage.Rest();
		stage.ClickAt(now);
		stage.ClickAt(now);
	}
	stage.Rest();
	CHECK(stage.Has("Interface/##words"));
	stage.Type("Go on");
	CHECK(Tests::CheckAgainstReference("InterfacePageText", stage.Picture()) == "");
	CHECK_EQ(stage.Complaints(), "");
}

TEST_SUITE_END();

// The pages with a work of their own. Apart, so that they are drawn at the same time as the others.
TEST_SUITE_BEGIN("Workspaces");

TEST_CASE("The Shader Editor")
{
	WindowStage stage;
	stage.MakeProject();
	stage.HalveBelowViewport();
	FillScene(stage);
	// Rust on the crate: noise, a ramp for the colour, and the same noise for the roughness.
	const std::string material = stage.Run("Asset.List", R"({"Kind": "Material", "Name": "Crate"})")
									 .Find("Assets")
									 ->AsArray()[0]
									 .Find("Asset")
									 ->AsString(),
					  shader =
						  stage.Run("Shader.Create", R"({"Path": "Materials/Rust.shader"})").Find("Asset")->AsString();
	stage.Run("Shader.Add", R"({"Shader": ")" + shader + R"(", "Nodes": [
		{"Id": 2, "Kind": "TextureCoordinate"},
		{"Id": 3, "Kind": "NoiseTexture", "Values": {"Scale": 6, "Detail": 5}, "HasPicture": true},
		{"Id": 4, "Kind": "ColorRamp", "Stops": [[0.36, [0.03, 0.03, 0.035, 1]], [0.5, [0.3, 0.07, 0.015, 1]], [0.68, [0.75, 0.3, 0.08, 1]]]},
		{"Id": 5, "Kind": "MapRange", "Values": {"FromMin": 0.35, "FromMax": 0.65, "ToMin": 0.3, "ToMax": 0.9}},
		{"Id": 6, "Kind": "Color", "Label": "Paint", "Values": {"Color": [0.1, 0.3, 0.5]}}],
		"Wires": [[2, "UV", 3, "Vector"], [3, "Factor", 4, "Factor"], [3, "Factor", 5, "Value"],
			[4, "Color", 1, "BaseColor"], [5, "Value", 1, "Roughness"]]})");
	stage.Run("Shader.Arrange", R"({"Shader": ")" + shader + "\"}");
	stage.Run("Asset.Set", R"({"Asset": ")" + material + R"(", "Values": {"Shader": ")" + shader + "\"}}");
	stage.Shared().Show(Ui::PanelId::ShaderEditor);
	stage.Rest();
	stage.FinishShaders();
	const Image image = stage.Picture();
	CHECK(Tests::CheckAgainstReference("ShaderEditor", image) == "");
	CHECK_EQ(stage.Complaints(), "");
}

TEST_CASE("The grid of the play area in the Shader Editor")
{
	WindowStage stage;
	stage.Run("Project.Create",
		WriteJson(Json::MakeObject({{"Folder", PathToUtf8(stage.Folder / "Area")}, {"Scene", "PlayArea"}})));
	stage.Rest();
	stage.HalveBelowViewport();
	const std::string box =
		stage.Run("Entity.Find", R"({"Name": "Platform 1"})").Find("Entities")->AsArray()[0].Find("Entity")->AsString();
	stage.Run("Selection.Set", R"({"Entities": [")" + box + "\"]}");
	stage.Shared().Show(Ui::PanelId::ShaderEditor);
	stage.Rest();
	stage.Click("##on cube");
	stage.MoveTo({800, 870}); // Where it opens no hint over the picture.
	stage.FinishShaders();
	const Image image = stage.Picture();
	CHECK(Tests::CheckAgainstReference("ShaderGrid", image) == "");
	CHECK_EQ(stage.Complaints(), "");
}

TEST_CASE("The Timeline: the keys of a clip, its curves and the character in that pose")
{
	WindowStage stage({1600, 1200});
	stage.MakeProject();
	stage.HalveBelowViewport();
	const std::string source = PathToUtf8(PathFromUtf8(TESTS_FOLDER) / "Assets/Mannequin/Mannequin.glb");
	const Json imported =
		stage.Run("Asset.Import", WriteJson(Json::MakeObject({{"Files", Json::MakeArray({source})}})));
	const Json& file = imported.Find("Assets")->AsArray().at(0);
	std::string walk;
	for (const Json& part : file.Find("Parts")->AsArray())
		if (part.Find("Name")->AsString() == "Walk")
			walk = part.Find("Asset")->AsString();
	const std::string figure =
		stage.Run("Model.Place", R"({"Model": ")" + file.Find("Asset")->AsString() + "\"}").Find("Entity")->AsString();
	const std::string own =
		stage.Run("Asset.Create", R"({"Path": "Stroll.animation", "From": ")" + walk + "\"}").Find("Asset")->AsString();
	stage.Run("Animation.RemoveKeys", R"({"Animation": ")" + own + R"(", "Joint": "Head"})");
	stage.Run("Animation.SetKeys", R"({"Animation": ")" + own + R"(", "Keys": [
		["Head", "Rotation.X", 0, 0, "Curve"], ["Head", "Rotation.X", 0.5, 24, "Curve"], ["Head", "Rotation.X", 1, 0],
		["Head", "Rotation.Y", 0, -30, "Linear"], ["Head", "Rotation.Y", 0.25, 30, "Constant"],
		["Head", "Rotation.Y", 0.75, 0], ["Head", "Position.Y", 0.5, 0.1]]})");
	stage.Run("Selection.Set", R"({"Entities": [")" + figure + "\"]}");
	stage.Click("Animation");
	stage.Rest();
	stage.Click("clip Stroll");
	stage.Rest();
	stage.MoveTo(stage.PlaceOf("joint Hips"));
	ImGui::GetIO().AddMouseWheelEvent(0, -3); // Down to the head.
	stage.Rest();
	stage.Click("joint Head");
	stage.Rest();
	stage.Click("mark Head 15");
	stage.Shared().LastRemark = {};
	stage.Rest();
	const Image image = stage.Picture();
	CHECK(Tests::CheckAgainstReference("Timeline", image) == "");

	// Its menu, on the way to one of the ways to the next key; and a key that is dragged over another one.
	stage.Run("Animation.SetKeys", R"({"Animation": ")" + own + R"(", "Keys": [
		["Head", "Rotation.X", 0, 0, "Back"], ["Head", "Rotation.X", 0.5, 24, "Bounce"],
		["Head", "Rotation.Y", 0, -30, "Elastic"], ["Head", "Rotation.Y", 0.25, 30, "Cubic"]]})");
	stage.Rest();
	stage.Click("key Rotation X 15", 1);
	stage.Rest();
	stage.Click("Interpolation Mode");
	stage.Rest();
	stage.MoveTo(stage.PlaceOf("Quintic"));
	stage.Rest();
	CHECK(Tests::CheckAgainstReference("TimelineMenu", stage.Picture()) == "");
	stage.Press(ImGuiKey_Escape);
	stage.Press(ImGuiKey_Escape);
	stage.Rest();
	stage.Click("key Rotation X 15");
	stage.Rest();
	const ImVec2 key = stage.PlaceOf("key Rotation X 15"), other = stage.PlaceOf("key Rotation Y 7.50");
	stage.MoveTo(key);
	stage.Button(true);
	stage.MoveTo({other.x + 40, key.y + 20});
	stage.MoveTo({other.x + 3, key.y + 30});
	stage.Rest();
	CHECK(Tests::CheckAgainstReference("TimelineInLine", stage.Picture()) == "");
	stage.Press(ImGuiKey_Escape);
	stage.Button(false);
	CHECK_EQ(stage.Complaints(), "");
}

TEST_CASE("The pages of the Animation workspace while nothing is open in them, ready to begin")
{
	WindowStage stage({1600, 1200});
	stage.MakeProject();
	stage.HalveBelowViewport();
	WalkingGraph hero;
	PlaceMannequin(stage, hero);
	stage.Click("Animation");
	stage.Rest();
	const auto picture = [&](const char* name)
	{
		stage.Shared().LastRemark = {};
		stage.MoveTo(stage.PlaceOf("character picture"));
		CHECK(Tests::CheckAgainstReference(name, stage.Picture()) == "");
	};
	for (const auto& [panel, name] :
		{std::pair("Animation Graph", "AnimationGraphBlank"), std::pair("State Machine", "StateMachineBlank")})
	{
		stage.ClickTab(panel);
		stage.Rest();
		picture(name);
	}
	// The Timeline shows what a character has, so it takes one that has nothing.
	stage.Run("Entity.Delete", stage.With(R"({"Entities": [$1]})", {hero.Figure}));
	const std::string figure = PlaceStill(stage, "Assets/Mannequin/Mannequin.glb", "Figure");
	stage.Run("Selection.Set", stage.With(R"({"Entities": [$1]})", {figure}));
	stage.ClickTab("Timeline");
	stage.Rest();
	picture("TimelineBlank");
	CHECK_EQ(stage.Complaints(), "");
}

TEST_CASE("The Animation Graph and the State Machine, while the character goes from walking to running")
{
	WindowStage stage({1600, 1200});
	stage.MakeProject();
	stage.HalveBelowViewport();
	const WalkingGraph hero = PlaceWalkingFigure(stage);
	stage.Click("Animation");
	stage.Rest();
	const auto picture = [&](const char* name)
	{
		stage.Shared().LastRemark = {};
		stage.MoveTo(stage.PlaceOf("character picture"));
		const Image image = stage.Picture();
		CHECK(Tests::CheckAgainstReference(name, image) == "");
	};
	stage.ClickTab("Animation Graph");
	stage.Rest();
	stage.DoubleClick("##Speed");
	stage.Press(ImGuiMod_Ctrl | ImGuiKey_A);
	stage.Type("2.1");
	stage.Press(ImGuiKey_Enter);
	stage.Click("node One Shot");
	for (int i = 0; i < 30; i++)
		stage.Step();
	picture("AnimationGraph");

	stage.ClickTab("State Machine");
	stage.Rest();
	stage.Click("arrow Stand > Move");
	picture("StateMachine");

	stage.DoubleClick("Move"); // Its nodes: two clips along a line.
	stage.Rest();
	stage.Click("node Blend 1D");
	picture("AnimationGraphBlend");
	CHECK_EQ(stage.Complaints(), "");
}

TEST_CASE("A Look At turns the head of the character towards a parameter")
{
	WindowStage stage({1600, 1200});
	stage.MakeProject();
	stage.HalveBelowViewport();
	const WalkingGraph hero = PlaceWalkingFigure(stage);
	const auto add = [&](const char* rest)
	{ stage.Run("AnimationGraph.Add", stage.With("{\"Graph\": $1, " + std::string(rest) + "}", {hero.Graph})); };
	add(R"("Parameters": [{"Name": "LookAtTarget", "Kind": "Vec3", "StartVec3": [-4, 3, 1]}],
		"Nodes": [{"Id": 60, "Kind": "LookAt", "Joint": "Head"}, {"Id": 61, "Kind": "LookAt", "Joint": "Neck",
			"Values": {"Weight": 0.4}}, {"Id": 62, "Kind": "Parameter", "Parameter": "LookAtTarget"}],
		"Wires": [[13, 61, "Pose"], [61, 60, "Pose"], [62, 61, "LookAtTarget"], [62, 60, "LookAtTarget"], [60, 1, "Pose"]])");
	stage.Run("AnimationGraph.Arrange", stage.With(R"({"Graph": $1})", {hero.Graph}));
	stage.Click("Animation");
	stage.Rest();
	stage.ClickTab("Animation Graph");
	stage.Rest();
	stage.Click("node Look At");
	stage.Rest();
	stage.Shared().LastRemark = {};
	stage.MoveTo(stage.PlaceOf("character picture"));
	CHECK(Tests::CheckAgainstReference("AnimationGraphLookAt", stage.Picture()) == "");
	CHECK_EQ(stage.Complaints(), "");
}

TEST_CASE("A Two Bone IK puts a foot on a step and a hand on a railing")
{
	WindowStage stage({1600, 1200});
	stage.MakeProject();
	stage.HalveBelowViewport();
	const WalkingGraph hero = PlaceWalkingFigure(stage);
	const auto add = [&](const char* rest)
	{ stage.Run("AnimationGraph.Add", stage.With("{\"Graph\": $1, " + std::string(rest) + "}", {hero.Graph})); };
	// The figure looks to +Z, and its left is +X.
	add(R"("Parameters": [{"Name": "Step", "Kind": "Vec3", "StartVec3": [0.14, 0.5, 0.42]},
			{"Name": "Slope", "Kind": "Quat", "StartQuat": [-25, 0, 0]}],
		"Nodes": [{"Id": 60, "Kind": "TwoBoneIK", "Label": "Foot", "Joint": "LeftThigh",
				"Values": {"PoleTarget": [0.3, 1, 3]}},
			{"Id": 61, "Kind": "TwoBoneIK", "Label": "Hand", "Joint": "RightUpperArm", "Values":
				{"TargetPosition": [-0.55, 1.05, 0.3], "PoleTarget": [-1.5, 0.5, -2], "RotationWeight": 0}},
			{"Id": 62, "Kind": "Parameter", "Parameter": "Step"}, {"Id": 63, "Kind": "Parameter", "Parameter": "Slope"}],
		"Wires": [[13, 61, "Pose"], [61, 60, "Pose"], [62, 60, "TargetPosition"], [63, 60, "TargetRotation"],
			[60, 1, "Pose"]])");
	stage.Run("AnimationGraph.Arrange", stage.With(R"({"Graph": $1})", {hero.Graph}));
	stage.Click("Animation");
	stage.Rest();
	stage.ClickTab("Animation Graph");
	stage.Rest();
	stage.Click("node Foot");
	stage.Rest();
	stage.Shared().LastRemark = {};
	stage.MoveTo(stage.PlaceOf("character picture"));
	CHECK(Tests::CheckAgainstReference("AnimationGraphTwoBoneIK", stage.Picture()) == "");
	CHECK_EQ(stage.Complaints(), "");
}

TEST_CASE("A Masked Blend keeps the arms of one clip on the legs of another")
{
	WindowStage stage({1600, 1200});
	stage.MakeProject();
	stage.HalveBelowViewport();
	const WalkingGraph hero = PlaceWalkingFigure(stage);
	stage.Run("AnimationGraph.Add", stage.With(R"({"Graph": $1,
		"Nodes": [{"Id": 60, "Kind": "MaskedBlend", "Mask": [{"Joint": "Spine"}, {"Joint": "Head", "Weight": 0.5}],
				"Values": {"Direction": "OfOver"}},
			{"Id": 61, "Kind": "TwoBoneIK", "Label": "Hand", "Joint": "RightUpperArm", "Values":
				{"TargetPosition": [-0.4, 1.7, 0.5], "PoleTarget": [-1.5, 0.5, -2], "RotationWeight": 0}}],
		"Wires": [[13, 61, "Pose"], [13, 60, "Pose"], [61, 60, "Over"], [60, 1, "Pose"]]})",
										{hero.Graph}));
	stage.Run("AnimationGraph.Arrange", stage.With(R"({"Graph": $1})", {hero.Graph}));
	stage.Click("Animation");
	stage.Rest();
	stage.ClickTab("Animation Graph");
	stage.Rest();
	stage.Click("node Masked Blend");
	stage.Rest();
	stage.Shared().LastRemark = {};
	stage.MoveTo(stage.PlaceOf("character picture"));
	CHECK(Tests::CheckAgainstReference("AnimationGraphMaskedBlend", stage.Picture()) == "");
	CHECK_EQ(stage.Complaints(), "");
}

TEST_CASE("An error is shown at its node, in the code and on the body")
{
	WindowStage stage({1600, 1300});
	stage.MakeProject();
	stage.HalveBelowViewport();
	stage.Shared().Settings().Canvas.Code = true;
	const std::string shader = stage.Run("Shader.Create", R"({"Path": "Test.shader"})").Find("Asset")->AsString();
	stage.Run("Shader.Add", R"({"Shader": ")" + shader + R"(", "Nodes": [
		{"Id": 2, "Kind": "Mapping", "Values": {"Scale": [2, 2, 1]}},
		{"Id": 3, "Kind": "ImageTexture", "Label": "Bricks"},
		{"Id": 4, "Kind": "CheckerTexture", "Values": {"Color1": [0.8, 0.3, 0.1]}, "HasPicture": true},
		{"Id": 5, "Kind": "Expression", "Code": "a * shine", "IsFolded": false},
		{"Id": 6, "Kind": "Mix", "IsMuted": true},
		{"Id": 7, "Kind": "Value", "IsFolded": true}],
		"Wires": [[2, "Vector", 3, "Vector"], [2, "Vector", 4, "Vector"], [4, "Color", 6, "A"], [3, "Color", 6, "B"],
			[7, "Value", 6, "Factor"], [6, "Color", 5, "A"], [5, "Vector", 1, "BaseColor"]]})");
	stage.Run("Shader.Set", R"({"Shader": ")" + shader + R"(", "Nodes": [{"Id": 1, "OpenGroups": ["Emission"]}]})");
	stage.Run("Shader.Arrange", R"({"Shader": ")" + shader + "\"}");
	stage.Rest();
	stage.DoubleClick("Test"); // In the Content Browser.
	stage.Rest();
	stage.Click("node Mix");
	stage.FinishShaders();
	const Image image = stage.Picture();
	CHECK(Tests::CheckAgainstReference("ShaderNodes", image) == "");
	CHECK_EQ(stage.Complaints(), "");

	// The picture of a node that leads nowhere: the shader itself is not compiled again for it.
	const auto greens = [](const Image& seen)
	{
		int count = 0;
		for (size_t i = 0; i < seen.Pixels.size(); i += 4)
			count += seen.Pixels[i] == 0 && seen.Pixels[i + 1] == 255 && seen.Pixels[i + 2] == 0;
		return count;
	};
	CHECK(greens(image) == 0);
	stage.Run("Shader.Add", R"({"Shader": ")" + shader + R"(", "Nodes": [
		{"Id": 8, "Kind": "CombineXyz", "Values": {"Y": 1}, "HasPicture": true, "Position": [0, -300]}]})");
	stage.FinishShaders();
	CHECK(greens(stage.Picture()) > 1000);
}

TEST_CASE("A shader on every body, and seen through")
{
	WindowStage stage({1600, 1300});
	stage.MakeProject();
	stage.HalveBelowViewport();
	const std::string source = PathToUtf8(PathFromUtf8(TESTS_FOLDER) / "Assets/Mannequin/Mannequin.glb");
	stage.Run("Asset.Import", WriteJson(Json::MakeObject({{"Files", Json::MakeArray({source})}})));
	const std::string mesh = stage.Run("Asset.List", R"({"Kind": "Mesh", "Name": "Mannequin"})")
								 .Find("Assets")
								 ->AsArray()[0]
								 .Find("Asset")
								 ->AsString();
	const auto make = [&](const std::string& name, const char* nodes, const char* values)
	{
		const std::string shader =
			stage.Run("Shader.Create", R"({"Path": ")" + name + R"(.shader"})").Find("Asset")->AsString();
		stage.Run("Shader.Add", R"({"Shader": ")" + shader + "\", " + nodes + "}");
		return stage
			.Run("Asset.Create",
				R"({"Path": ")" + name + R"(.material", "Values": {"Shader": ")" + shader + "\"" + values + "}}")
			.Find("Asset")
			->AsString();
	};
	const std::string squares = make("Squares", R"("Nodes": [
		{"Id": 2, "Kind": "CheckerTexture", "Values": {"Scale": 8, "Color1": [0.7, 0.2, 0.05], "Color2": [0.05, 0.05, 0.06]}}],
		"Wires": [[2, "Color", 1, "BaseColor"], [2, "Factor", 1, "Metallic"]])",
		"");
	const std::string glass = make("Glass", R"("Nodes": [
		{"Id": 2, "Kind": "Fresnel"}], "Wires": [[2, "Factor", 1, "Alpha"]])",
		R"(, "Mode": "Transparent")");
	const std::string figure =
		stage
			.Run("Entity.Create", R"({"Name": "Figure", "Components": {"MeshRenderer": {"Mesh": ")" + mesh +
									  R"(", "Materials": [")" + squares + "\", \"" + glass + "\"]}}}")
			.Find("Entity")
			->AsString();
	stage.Run("Selection.Set", R"({"Entities": [")" + figure + "\"]}");
	stage.Shared().Show(Ui::PanelId::ShaderEditor);
	stage.Rest();

	const ImRect place = stage.Item("shader preview").Place;
	const uint32_t side = static_cast<uint32_t>(place.GetWidth());
	Image all(side * 7, side);
	uint32_t count = 0;
	const auto look = [&]
	{
		stage.MoveTo({800, 1290}); // Where it opens no hint over the picture.
		stage.FinishShaders();
		const Image image = stage.Picture();
		Image seen(side, side);
		for (uint32_t y = 0; y < side; y++)
			std::copy_n(image.At(uint32_t(place.Min.x), uint32_t(place.Min.y) + y), side * 4, seen.At(0, y));
		for (uint32_t y = 0; y < side && count < 7; y++)
			std::copy_n(seen.At(0, y), side * 4, all.At(count * side, y));
		count++;
		return seen;
	};
	look();
	for (const char* body : {"##on cube", "##on plane", "##on model"})
	{
		stage.Click(body);
		look();
	}
	stage.Click("##on sphere");
	stage.Drag(stage.PlaceOf("shader preview"), stage.PlaceOf("shader preview") + ImVec2(60, 40)); // Turned,
	stage.Click("##main light");                                                                   // and darker.
	look();
	stage.Click("##main light");
	stage.Click("slot");
	stage.Rest();
	stage.Click("slot 2"); // The second material.
	stage.Rest();
	look();
	const std::string shader = stage.Run("Asset.List", R"({"Kind": "Shader", "Name": "Glass"})")
								   .Find("Assets")
								   ->AsArray()[0]
								   .Find("Asset")
								   ->AsString();
	stage.Run("Shader.Disconnect", R"({"Shader": ")" + shader + R"(", "Inputs": [[1, "Alpha"]]})");
	stage.Run("Shader.Set",
		R"({"Shader": ")" + shader + R"(", "Nodes": [{"Id": 1, "Values": {"Metallic": 1, "Roughness": 0.1}}]})");
	const Image chrome = look();
	CHECK(Tests::CheckAgainstReference("ShaderPreviews", all) == "");
	// The lights and the room stay where they are when the body is turned.
	stage.Drag(stage.PlaceOf("shader preview"), stage.PlaceOf("shader preview") + ImVec2(70, 0));
	CHECK(Compare(look(), chrome, 12).Share < 0.02);

	// Nothing is drawn again until there is something new, and what moves is drawn all the time.
	CHECK_FALSE(stage.Shared().IsAwake);
	stage.Click("##pin shader"); // Then only the Shader Editor shows it.
	stage.Run("Entity.Delete", R"({"Entities": [")" + figure + "\"]}");
	stage.Run("Shader.Add", R"({"Shader": ")" + shader + R"(", "Nodes": [{"Id": 3, "Kind": "Time"}],
		"Wires": [[3, "Fraction", 1, "BaseColor"]]})");
	stage.Editor->Shaders().Finish();
	stage.Rest();
	CHECK(stage.Shared().IsAwake);
	stage.Click("##node side"); // The preview was the only one that did.
	stage.Rest();
	CHECK_FALSE(stage.Shared().IsAwake);
	CHECK_EQ(stage.Complaints(), "");
}

TEST_CASE("A mesh is not read again for every picture of its preview")
{
	WindowStage stage;
	stage.MakeProject();
	stage.HalveBelowViewport();
	const auto counted = Tests::CountedAssets::AddTo(stage.Editor->Assets());
	const std::string cube =
		stage
			.Run("Entity.Create", R"({"Name": "Counted", "Components": {"MeshRenderer": {"Mesh": ")" +
									  Tests::CountedAssets::Mesh().ToText() + "\"}}}")
			.Find("Entity")
			->AsString();
	stage.Run("Selection.Set", R"({"Entities": [")" + cube + "\"]}");
	stage.Shared().Show(Ui::PanelId::ShaderEditor);
	stage.Rest();
	stage.Click("##on model");
	stage.FinishShaders();
	stage.FinishPictures();
	const int before = counted->Reads;
	stage.Drag(stage.PlaceOf("shader preview"), stage.PlaceOf("shader preview") + ImVec2(60, 40));
	stage.Rest();
	CHECK(counted->Reads == before);
}

TEST_CASE("The preview shows what was modelled")
{
	WindowStage stage;
	stage.MakeProject();
	stage.HalveBelowViewport();
	const std::string shader = stage.Run("Shader.Create", R"({"Path": "Green.shader"})").Find("Asset")->AsString();
	stage.Run(
		"Shader.Set", R"({"Shader": ")" + shader + R"(", "Nodes": [{"Id": 1, "Values": {"BaseColor": [0, 1, 0]}}]})");
	const std::string material = stage
									 .Run("Asset.Create", R"({"Path": "Green.material", "Values": {"Shader": ")" +
															  shader + R"(", "IsUnlit": true}})")
									 .Find("Asset")
									 ->AsString();
	const std::string box = stage.Run("Mesh.CreateShape", R"({"Form": "Box"})").Find("Entity")->AsString();
	stage.Run("Component.Set", R"({"Entities": [")" + box +
								   R"("], "Component": "MeshRenderer", "Values": {"Materials": [")" + material +
								   "\"]}}");
	stage.Run("Selection.Set", R"({"Entities": [")" + box + "\"]}");
	stage.Shared().Show(Ui::PanelId::ShaderEditor);
	stage.Rest();
	const ImRect place = stage.Item("shader preview").Place;
	const auto share = [&] // Of the preview that is green.
	{
		stage.MoveTo({800, 890});
		stage.FinishShaders();
		const Image image = stage.Picture();
		int greens = 0;
		for (int y = int(place.Min.y); y < int(place.Max.y); y++)
			for (int x = int(place.Min.x); x < int(place.Max.x); x++)
			{
				const uint8_t* pixel = image.At(uint32_t(x), uint32_t(y));
				greens += pixel[1] > 200 && pixel[0] < 180 && pixel[2] < 130; // The tone curve makes it paler.
			}
		return float(greens) / (place.GetWidth() * place.GetHeight());
	};
	stage.Click("##on cube");
	const float cube = share();
	CHECK(cube > 0.2f);
	stage.Click("##on model"); // A box too, only not made as large.
	const float model = share();
	CHECK(model > 0.15f);
	CHECK(model < 0.8f);
	CHECK_EQ(stage.Complaints(), "");
}

TEST_CASE("The Modelling Mode with a house in the making")
{
	WindowStage stage({1600, 1000});
	stage.MakeProject();
	FillScene(stage);
	stage.Press(ImGuiMod_Shift | ImGuiKey_5);
	stage.Rest();
	const auto at = [&](vec3 place)
	{
		const ImRect picture = stage.Item("Viewport/picture").Place;
		const ViewPicture seen{stage.Editor->View().Eye({}), {picture.GetWidth(), picture.GetHeight()}};
		const std::optional<vec2> point = seen.PointOf(place);
		REQUIRE(point);
		return ImVec2(picture.Min.x + point->x, picture.Min.y + point->y);
	};
	stage.Click("Modeling/CubeGrid"); // On nothing: the crate that is selected has a mesh of the engine.
	stage.Drag(at({0.5f, 0, 1.5f}), at({2.5f, 0, 2.5f}));
	stage.Press(ImGuiKey_E);
	stage.Press(ImGuiKey_E);
	stage.Press(ImGuiMod_Ctrl | ImGuiKey_Q);
	stage.Drag(at({1.25f, 1.25f, 3}), at({1.75f, 0.25f, 3})); // A door.
	stage.Press(ImGuiKey_Q);
	stage.Drag(at({0.25f, 2, 2.75f}), at({2.75f, 2, 1.25f}));
	stage.Press(ImGuiKey_Z); // One side of the roof goes up.
	stage.ClickAt(at({3, 2, 2}));
	stage.Press(ImGuiKey_E);
	stage.Press(ImGuiKey_E);
	stage.MoveTo(at({-1, 0, 3}));
	CHECK(Tests::CheckAgainstReference("WindowModelling", stage.Picture()) == "");
	CHECK_EQ(stage.Complaints(), "");
}

TEST_CASE("The Terrain Mode with a landscape, its brush and one of its questions")
{
	WindowStage stage;
	stage.MakeProject();
	const std::string land = stage.Run("Terrain.Create", R"({"Name": "Valley"})").Find("Entity")->AsString();
	const auto change = [&](const char* command, const char* arguments)
	{ stage.Run(command, std::format(R"({{"Entity": "{}", {}}})", land, arguments)); };
	change("Terrain.Generate", R"("Seed": 4, "Height": 70, "Scale": 220)");
	change("Terrain.FillLayer", R"("Layer": 2, "SlopeFrom": 32)");
	change("Terrain.Paint",
		R"("Layer": 3, "Radius": 5, "Points": [[-60, 0, 90], [-20, 0, 40], [30, 0, 10], [90, 0, -40]])");
	stage.Run("Entity.Create", R"({"Name": "Sun", "Components": {
		"Transform": {"Rotation": [-32, 50, 0]}, "DirectionalLight": {"ShadowDistance": 400}, "Atmosphere": {}}})");
	stage.Editor->View().LookAt({-20, 95, 190}, {10, 25, 0});
	stage.Run("Selection.Set", R"({"Entities": [")" + land + "\"]}");
	stage.Press(ImGuiMod_Shift | ImGuiKey_2);
	stage.Rest();
	stage.Click("Terrain/##Paint");
	stage.Editor->UserPreferences().Terrain.Size = 30;
	const ImRect picture = stage.Item("Viewport/picture").Place;
	stage.MoveTo({picture.Min.x + 0.45f * picture.GetWidth(), picture.Min.y + 0.6f * picture.GetHeight()});
	stage.Rest();
	CHECK(Tests::CheckAgainstReference("WindowTerrain", stage.Picture()) == "");
	stage.Click("Terrain/Generate...");
	stage.Rest();
	CHECK(Tests::CheckAgainstReference("WindowTerrainQuestion", stage.Picture()) == "");
}

TEST_CASE("The Tile Mode with a bit of a level, and a picture that is cut by hand")
{
	WindowStage stage;
	stage.MakeProject();
	stage.Run("Scene.New", R"({"Start": "Flat"})");
	const std::string tiles = stage
								  .Run("Sheet.Draw", R"({"Path": "Pictures/Ground.png", "PixelsPerMeter": 8, "Colors": {
		"g": "#5aa83c", "G": "#7cc850", "d": "#7a5230", "D": "#5f3e24", "s": "#8a8f98", "S": "#a9afb8", "k": "#5b6068",
		"w": "#3f86c8", "W": "#8fc4ea", "y": "#f2c84b", "Y": "#c9962a", "r": "#c8483c"}, "Frames": [
		{"Rows": ["GGGGGGGG", "gGggGGgg", "dgddgddg", "dddddddd", "ddDddddd", "dddddDdd", "dDdddddd", "dddddddd"]},
		{"Rows": ["..GGGGGG", ".GGggGGg", "Ggddgddg", "Gddddddd", "gdDddddd", "gddddDdd", "gDdddddd", "gddddddd"]},
		{"Rows": ["dddddddd", "ddDddddd", "dddddddd", "dddddDdd", "dddddddd", "dDdddddd", "dddddddd", "ddddddDd"]},
		{"Rows": ["SSSSSSSk", "Sssssssk", "Sssssssk", "kkkkkkkk", "SSSkSSSS", "ssskSsss", "ssskSsss", "kkkkkkkk"]},
		{"Rows": ["........", "W..WW..W", "wWWwwWWw", "wwwwwwww", "wwwwwwww", "wwwwwwww", "wwwwwwww", "wwwwwwww"]},
		{"Rows": ["..yyyy..", ".yYYYYy.", "yYyyyyYy", "yYyYYyYy", "yYyYYyYy", "yYyyyyYy", ".yYYYYy.", "..yyyy.."]},
		{"Rows": [".......r", "......rr", ".....rrr", "....rrrr", "...rrrrr", "..rrrrrr", ".rrrrrrr", "rrrrrrrr"]},
		{"Rows": ["YYYYYYYY", "YyyyyyyY", "YyYyyYyY", "YyyYYyyY", "YyyYYyyY", "YyYyyYyY", "YyyyyyyY", "YYYYYYYY"]}]})")
								  .Find("Asset")
								  ->AsString();
	stage.Press(ImGuiMod_Shift | ImGuiKey_4);
	stage.Rest();
	const auto at = [&](float x, float y)
	{
		const ImRect picture = stage.Item("Viewport/picture").Place;
		const ViewPicture seen{stage.Editor->View().Eye({}), {picture.GetWidth(), picture.GetHeight()}};
		const std::optional<vec2> point = seen.PointOf({x + 0.5f, y + 0.5f, 0});
		REQUIRE(point);
		return ImVec2(picture.Min.x + point->x, picture.Min.y + point->y);
	};
	const auto take = [&](int frame)
	{
		Tile tile;
		tile.Frame = frame;
		stage.Shared().TilePainter().Take({.Size = {1, 1}, .Tiles = {tile.Pack()}});
	};
	const auto fill = [&](int frame, float left, float low, float right, float high)
	{
		take(frame);
		stage.Press(ImGuiKey_R);
		stage.Drag(at(left, low), at(right, high));
	};
	stage.Shared().TilePainter().SetSheet(*AssetId::Parse(tiles));
	fill(2, -7, -4, 5, -3);
	fill(0, -7, -2, -2, -2);
	fill(0, 1, -2, 5, -2);
	fill(4, -1, -2, 0, -2);
	fill(3, 3, -1, 5, 0);
	fill(7, -5, -1, -4, 0);
	take(5);
	stage.Press(ImGuiKey_B);
	stage.Drag(at(-1, 1), at(1, 1));
	take(6);
	stage.MoveTo(at(2, -1)); // It is not painted yet.
	CHECK(Tests::CheckAgainstReference("WindowTiles", stage.Picture()) == "");

	const std::string figures =
		stage
			.Run("Sheet.Draw", R"({"Path": "Pictures/Figures.png", "PixelsPerMeter": 8, "Colors": {
		"k": "#2b2140", "r": "#c8483c", "R": "#ee8a74", "y": "#f2c84b", "Y": "#c9962a", "g": "#5aa83c", "b": "#7a5230"},
		"Frames": [
		{"Rows": ["..............", "..kk...kk.....", ".krrk.krrk....", "krRrrkrrrrk...", "krrrrrrrrrk...", ".krrrrrrrk....",
			"..krrrrrk.....", "...krrrk......", "....krk.......", ".....k........"]},
		{"Rows": ["......ggg.....", "...g.ggggg....", "..ggggggggg...", "..ggggggggg...", "...ggggggg....", ".....bbb......",
			".....bbb......", ".....bbb......", "....bbbbb.....", ".............."]},
		{"Rows": ["..............", "..............", "..............", "....yyyy......", "...yYYYYy.....", "...yYyyYy.....",
			"...yYyyYy.....", "...yYYYYy.....", "....yyyy......", ".............."]}]})")
			.Find("Asset")
			->AsString();
	stage.Press(ImGuiMod_Shift | ImGuiKey_1);
	stage.Shared().SelectedAssets = {*AssetId::Parse(figures)};
	stage.Shared().IsAssetInDetails = true;
	stage.Rest();
	stage.Click("Details/Free");
	stage.Click("Details/##by gaps");
	stage.Rest();
	const ImRect sheet = stage.Item("Details/sheet").Place;
	stage.ClickAt({sheet.GetCenter().x, sheet.Min.y + 25});
	stage.MoveTo({sheet.GetCenter().x, sheet.Max.y - 40});
	stage.Editor->Textures().Finish();
	CHECK(Tests::CheckAgainstReference("WindowSheet", stage.Picture()) == "");
	CHECK_EQ(stage.Complaints(), "");
}

TEST_CASE("The layers of a level in the Tile Mode, one of them hidden")
{
	WindowStage stage;
	stage.MakeProject();
	stage.Run("Scene.New", R"({"Start": "Flat"})");
	const std::string tiles = stage
								  .Run("Sheet.Draw", R"({"Path": "Pictures/Ground.png", "PixelsPerMeter": 8, "Colors": {
		"g": "#5aa83c", "G": "#7cc850", "d": "#7a5230", "D": "#5f3e24", "h": "#4a6078", "H": "#5a7492", "r": "#c8483c"},
		"Frames": [
		{"Rows": ["GGGGGGGG", "gGggGGgg", "dgddgddg", "dddddddd", "ddDddddd", "dddddDdd", "dDdddddd", "dddddddd"]},
		{"Rows": ["HHHHHHHH", "HhhhHhhh", "hhhhhhhh", "hhhhhhhh", "hhhhhhhh", "hhhhhhhh", "hhhhhhhh", "hhhhhhhh"]},
		{"Rows": ["........", "..G..G..", ".GgGGgG.", "GgggggGG", "gggggggg", "gggggggg", "gggggggg", "gggggggg"]},
		{"Rows": ["rrrrrrrr", "r......r", "r......r", "r......r", "r......r", "r......r", "r......r", "rrrrrrrr"]},
		{"Rows": ["dddddddd", "ddDddddd", "dddddddd", "dddddDdd", "dddddddd", "dDdddddd", "dddddddd", "dddddddd"]}]})")
								  .Find("Asset")
								  ->AsString();
	const auto put = [&](const char* name, int layer, const char* rows)
	{
		stage.Run(
			"Entity.Create", SessionFixture::With(R"({"Name": ")" + std::string(name) +
													  R"(", "Components": {"TileMap": {"Texture": $1, "Layer": )" +
													  std::to_string(layer) + "}}}",
								 {tiles}));
		const std::string map = stage.Editor->Scene().IdOf(stage.Editor->Scene().Outline().back().At).ToText();
		stage.Run(
			"TileMap.Write", SessionFixture::With(R"({"Entity": $1, "At": [-7, 1], "Rows": )" + std::string(rows) +
													  R"(, "Legend": {"g": 0, "h": 1, "b": 2, "w": 3, "d": 4}})",
								 {map}));
	};
	put("Hills", -1, R"(["...hh.........", "..hhhh....hhh.", "hhhhhhhhhhhhhh", "hhhhhhhhhhhhhh"])");
	put("Ground", 0, R"(["..............", "..............", "ggg........ggg", "dddggggggggddd", "dddddddddddddd"])");
	put("Walls", 0, R"(["w............w", "w............w", "www........www"])");
	put("Bushes", 2, R"(["..............", ".b..........b.", "...b.bb......."])");
	stage.Press(ImGuiMod_Shift | ImGuiKey_4);
	stage.Rest();
	stage.Click("Tiles/seen Walls");
	stage.Click("Tiles/layer Ground");
	stage.MoveTo(stage.PlaceOf("Tiles/layer Bushes"));
	stage.Rest();
	CHECK(Tests::CheckAgainstReference("WindowTileLayers", stage.Picture()) == "");
	CHECK_EQ(stage.Complaints(), "");
}

TEST_CASE("Two clips of a figure, chosen over its sheet in Details")
{
	WindowStage stage;
	stage.MakeProject();
	stage.Run("Scene.New", R"({"Start": "Flat"})");
	Json frames = Json::MakeArray();
	const std::pair<const char*, const char*> legs[] = {{"..bb.bb.", ".kk...kk"}, {"...bbb..", "...kk.k."},
		{"..bbbb..", "..kk.kk."}, {"...bbb..", "..k.kk.."}, {"..bbbb..", ".kk..kk."}, {"..bb.bb.", ".k...k.."},
		{".bb..bb.", "........"}, {"..bbbb..", "..kk.kk."}};
	for (const auto& [upper, lower] : legs)
	{
		Json rows = Json::MakeArray();
		for (const char* row :
			{"..hhhh..", ".hhhhhh.", ".hhssks.", "..ssss..", ".rrrrrr.", "srrrrrrs", "s.rrrr.s", upper, lower})
			rows.Append(row);
		frames.Append(Json::MakeObject({{"Rows", rows}}));
	}
	const Json drawn =
		stage.Run("Sheet.Draw", WriteJson(Json::MakeObject({{"Path", "Pictures/Hero.png"}, {"PixelsPerMeter", 8},
									{"Colors", *ReadJson(R"({"h": "#7a4a26", "s": "#f0c39a", "k": "#2b2140",
		"r": "#c8483c", "b": "#3f6fb8"})")},
									{"Frames", frames}})));
	stage.Shared().SelectedAssets = {*AssetId::Parse(drawn.Find("Asset")->AsString())};
	stage.Shared().IsAssetInDetails = true;
	stage.Rest();
	stage.Click("Details/Clips");
	stage.Rest();
	const auto over = [&](int frame) // The picture is 64 pixels wide, in the middle and five times as large.
	{
		const ImRect sheet = stage.Item("Details/sheet").Place;
		return ImVec2(sheet.GetCenter().x + (float(frame) - 3.5f) * 40, sheet.Min.y + 22);
	};
	const auto name = [&](const char* text)
	{
		stage.Click("Details/##clip name");
		stage.Rest();
		stage.Press(ImGuiMod_Ctrl | ImGuiKey_A);
		stage.Type(text);
		stage.Press(ImGuiKey_Enter);
		stage.Rest();
	};
	stage.Drag(over(4), over(7));
	stage.Rest();
	name("Jump");
	stage.Drag(over(0), over(3));
	stage.Rest();
	name("Walk");
	stage.Click("Details/frame 1");
	stage.Click("Details/##frame event");
	stage.Rest();
	stage.Type("Step");
	stage.Press(ImGuiKey_Enter);
	stage.Rest();
	stage.Click("Details/preview"); // It stands still.
	stage.MoveTo(over(2));
	stage.Rest();
	stage.Editor->Textures().Finish();
	CHECK(Tests::CheckAgainstReference("WindowClips", stage.Picture()) == "");
	CHECK_EQ(stage.Complaints(), "");
}

TEST_CASE("Two auto tiles with a level that is painted with them, and the sheet while one is edited")
{
	WindowStage stage;
	stage.MakeProject();
	stage.Run("Scene.New", R"({"Start": "Flat"})");
	// Grass with all 47 tiles, and stone with nine and two more for its center.
	constexpr uint32_t Size = 16, Columns = 12;
	const std::vector<uint8_t> grass = Tests::AllLooks(), stone = Tests::BlockLooks();
	const Tests::AutoTileLook gray{.Fill = {120, 124, 134, 255}, .Edge = {70, 72, 84, 255}, .Uneven = 5};
	Image picture(Columns * Size, 7 * Size);
	Json grassFrames = Json::MakeArray(), stoneFrames = Json::MakeArray();
	for (uint32_t i = 0; i < grass.size(); i++)
	{
		Tests::DrawAutoTile(picture, uvec2(i % Columns, i / Columns) * Size, Size, grass[i]);
		grassFrames.Append(i);
	}
	for (uint32_t i = 0; i < 11; i++)
	{
		const uvec2 cell(i < 9 ? i % 3 : i - 6, 4 + (i < 9 ? i / 3 : 1));
		Tests::DrawAutoTile(picture, cell * Size, Size, i < 9 ? stone[i] : uint8_t(TileSide::All), gray);
		for (uint32_t y = 4; i >= 9 && y < 12; y++) // A crack.
			picture.At(cell.x * Size + (i == 9 ? y : 15 - y), cell.y * Size + y)[0] = 40;
		stoneFrames.Append(cell.y * Columns + cell.x);
	}
	const std::string source = PathToUtf8(stage.Folder / "Meadow.png");
	REQUIRE(SavePng(stage.Folder / "Meadow.png", picture).IsOk());
	stage.Run("Asset.Import", WriteJson(Json::MakeObject({{"Files", Json::MakeArray({source})}})));
	const AssetId sheet = stage.Editor->Assets().FindFile("Meadow.png")->Id;
	stage.Run("Asset.Set", WriteJson(Json::MakeObject({{"Asset", sheet.ToText()},
							   {"Values", *ReadJson(R"({"Sheet.CellSize": [16, 16], "Sheet.PixelsPerMeter": 16,
		"Filter": "Pixelated"})")}})));
	const auto add = [&](const char* name, const Json& frames)
	{
		const Json made = stage.Run("Sheet.AddAutoTile",
			WriteJson(Json::MakeObject({{"Texture", sheet.ToText()}, {"Name", name}, {"Frames", frames}})));
		CHECK(made.Find("IsSure")->AsBool());
	};
	add("Grass", grassFrames);
	add("Stone", stoneFrames);

	stage.Press(ImGuiMod_Shift | ImGuiKey_4);
	stage.Rest();
	const auto at = [&](float x, float y)
	{
		const ImRect seenIn = stage.Item("Viewport/picture").Place;
		const ViewPicture seen{stage.Editor->View().Eye({}), {seenIn.GetWidth(), seenIn.GetHeight()}};
		const std::optional<vec2> point = seen.PointOf({x + 0.5f, y + 0.5f, 0});
		REQUIRE(point);
		return ImVec2(seenIn.Min.x + point->x, seenIn.Min.y + point->y);
	};
	stage.Shared().TilePainter().SetSheet(sheet);
	stage.Rest();
	const auto fill = [&](float left, float low, float right, float high)
	{
		stage.Press(ImGuiKey_R);
		stage.Drag(at(left, low), at(right, high));
	};
	CHECK_EQ(stage.Shared().TilePainter().AutoTile(), "Grass");
	fill(-7, -4, 5, -2);
	fill(-7, -1, -5, 1);
	fill(-1, 1, 2, 1);
	fill(0, 2, 0, 2);
	stage.Press(ImGuiKey_E);
	stage.Drag(at(-3, -3), at(-1, -3)); // A tunnel with a way in.
	stage.Click("Tiles/auto tile Stone");
	fill(3, -1, 5, 2);
	stage.Press(ImGuiKey_B);
	stage.Drag(at(-4, -1), at(-3, -1));
	CHECK(Tests::CheckAgainstReference("WindowAutoTiles", stage.Picture()) == "");

	stage.Click("Tiles/auto tile Grass");
	stage.Click("Tiles/##edit auto tile");
	stage.Rest();
	const ImRect paper = stage.Item("Tiles/sheet").Place; // Closer, so that the marks are seen.
	for (int i = 0; i < 2; i++)
		stage.Wheel({paper.Min.x + paper.GetWidth() * 0.3f, paper.Min.y + paper.GetHeight() * 0.4f}, 1);
	CHECK(Tests::CheckAgainstReference("WindowAutoTileEdited", stage.Picture()) == "");
	CHECK_EQ(stage.Complaints(), "");
}

TEST_CASE("What the panels are made of looks as it was accepted")
{
	Tests::Stage stage;
	const Image image = DrawInterface(*stage.Card, {800, 520}, 1, ShowWidgets);
	CHECK(Tests::CheckAgainstReference("Widgets", image) == "");
	// On a finer screen all of it is larger, and just as sharp.
	const Image large = DrawInterface(*stage.Card, {1200, 780}, 1.5f, ShowWidgets);
	CHECK(Tests::CheckAgainstReference("WidgetsLarge", large) == "");
	CHECK(stage.Errors() == 0);
}

// Skipped by the tests, because a busy computer says nothing about it; docs/RENDERER.md says how to run it.
TEST_CASE("How long the window takes while somebody flies through a project" * doctest::skip())
{
	const char* folder = std::getenv("MEASURE_PROJECT");
	REQUIRE_MESSAGE(
		folder, "MEASURE_PROJECT has to be the folder of a project: a copy, because files are written into it");
	const char* extra = std::getenv("MEASURE_PLUGINS"); // The folder with those that the project uses, if it uses any.
	const Tests::TemporaryFolder user;
	WindowStage stage({3840, 2160}, 1.5f, {WindowStage::MakeMover()},
		extra ? PluginFolders{.Places = {PathFromUtf8(extra)}, .User = user.Path()} : PluginFolders{});
	stage.Run("Project.Open", WriteJson(Json::MakeObject({{"Folder", std::string(folder)}})));
	stage.FinishShaders();
	stage.Rest();
	using Clock = std::chrono::steady_clock;
	const auto since = [](Clock::time_point begin)
	{ return std::chrono::duration<float, std::milli>(Clock::now() - begin).count(); };
	float drawing = 0;
	stage.AfterPicture = [&stage, &drawing, since, before = stage.AfterPicture]
	{
		const Clock::time_point begin = Clock::now();
		before();
		drawing = since(begin);
	};
	const auto measure = [&](const char* name, bool isFlying) // To and fro, so that the scene stays in the picture.
	{
		std::map<std::string, std::vector<float>> times;
		for (int i = 0; i < 660; i++)
		{
			if (isFlying && i % 60 == 0)
			{
				stage.Hold(ImGuiKey_W, i % 120 == 0);
				stage.Hold(ImGuiKey_S, i % 120 != 0);
			}
			if (isFlying)
				stage.Shared().Frame.Motion = vec2(4 * std::cos(float(i) * 0.1f), 0);
			const Clock::time_point begin = Clock::now();
			stage.Step();
			if (i < 60)
				continue;
			times["1 whole"].push_back(since(begin));
			times["2 interface, processor"].push_back(since(begin) - drawing);
			times["3 drawing and waiting for the card"].push_back(drawing);
			for (const PassTimer::Pass& pass : (*stage.Editor->Renderer())->Statistics().Passes)
				times[std::string("4 card: ") + pass.Name].push_back(pass.Milliseconds);
		}
		std::cout << name << '\n';
		for (auto& [what, all] : times)
		{
			std::ranges::sort(all);
			std::cout << std::format("  {:<36}{:.2f} ms, 99 of 100 within {:.2f} ms, longest {:.2f}\n", what,
				all[all.size() / 2], all[all.size() * 99 / 100], all.back());
		}
	};
	measure("Nothing moves", false);
	const ImGuiWindow* viewport = nullptr;
	for (const ImGuiWindow* each : ImGui::GetCurrentContext()->Windows)
		if (std::string_view(each->Name).find("Viewport") != std::string_view::npos && each->Active)
			viewport = each;
	REQUIRE(viewport);
	stage.MoveTo(viewport->Rect().GetCenter());
	stage.Button(true, 1);
	measure("Flying", true);
	stage.Hold(ImGuiKey_S, false);
	stage.Button(false, 1);
	const Image picture = stage.Picture();
	REQUIRE(SavePng(std::filesystem::path(OUTPUT_FOLDER) / "Measured.png", picture));
}

TEST_SUITE_END();
