#include "Editor/Commands/RenderCommands.h"

#include "Editor/Commands/Answers.h"
#include "Editor/Session.h"
#include "Editor/View/ColliderLines.h"
#include "Engine/Animation/SpriteAnimator.h"
#include "Engine/Core/Base64.h"
#include "Engine/Core/File.h"

#include <algorithm>
#include <format>

namespace Engine::Editor
{

namespace
{

struct ScreenshotArguments
{
	EntityId Camera;
	bool OfView = false;
	vec3 From{0.0f};
	vec3 At{0.0f};
	float FieldOfView = 60;
	int Width = 0;
	int Height = 0;
	bool Interface = true;
	float Seconds = 0;
	RenderShow Show = RenderShow::Picture;
	bool Colliders = false;
	std::string Path;
	bool Overwrite = false;
};
void Describe(StructBuilder<ScreenshotArguments>& type)
{
	type.Name("ScreenshotArguments");
	type.Field("Camera", &ScreenshotArguments::Camera,
		{.Note = "An entity with a Camera. Null: the Camera with the highest priority or, if there is none, a view of "
				 "the whole scene"});
	type.Field("OfView", &ScreenshotArguments::OfView,
		{.Note = "True: the user's current view of the scene in the editor, instead of a camera. View.Set changes it"});
	type.Field("From", &ScreenshotArguments::From,
		{.Note = "The position of the view, together with At, instead of a camera", .Unit = "m"});
	type.Field("At", &ScreenshotArguments::At, {.Note = "The point in the center of the image", .Unit = "m"});
	type.Field("FieldOfView", &ScreenshotArguments::FieldOfView,
		{.Note = "With From and At: the vertical field of view", .Unit = "degrees", .Min = 1, .Max = 170});
	type.Field("Width", &ScreenshotArguments::Width,
		{.Note = "0: 1280, or the size of the game's own view while it is running",
			.Unit = "pixels",
			.Min = 0,
			.Max = 8192});
	type.Field("Height", &ScreenshotArguments::Height,
		{.Note = "0: 720, or the size of the game's own view while it is running",
			.Unit = "pixels",
			.Min = 0,
			.Max = 8192});
	type.Field("Interface", &ScreenshotArguments::Interface,
		{.Note = "Whether the game's interface is drawn over the image. It is never drawn with OfView, or with From "
				 "and At"});
	type.Field("Seconds", &ScreenshotArguments::Seconds,
		{.Note = "Advances the characters' Animators by this time, for this image only",
			.Unit = "s",
			.Min = 0,
			.Max = 600});
	type.Field("Show", &ScreenshotArguments::Show,
		{.Note = "Occlusion: only the ambient occlusion. Normals: only the directions of the surfaces. Wireframe: only "
				 "the edges of all triangles, sprites and tiles, including hidden ones, but no particles"});
	type.Field("Colliders", &ScreenshotArguments::Colliders,
		{.Note = "True: outlines of all Colliders, green for solid ones and yellow for triggers. They are fainter "
				 "behind other objects. A Collider with IsOneWay has an arrow in the direction that lets objects "
				 "through. A Joint is blue, with a line to both of its bodies and an arc or a bar that shows its "
				 "limits. A Joint that does not hold anything is a red cross"});
	type.Field("Path", &ScreenshotArguments::Path,
		{.Note = "Writes the image to this file, ending in .png, instead of returning it. In a project folder whose "
				 "name starts with a dot, such as .Pictures/Hall.png, it does not become an asset"});
	type.Field("Overwrite", &ScreenshotArguments::Overwrite, {.Note = "True: a file at Path is replaced"});
}

Result<RenderCamera> ChooseCamera(
	Session& session, const World& world, const ScreenshotArguments& arguments, uvec2 size, const RenderScene& scene)
{
	const bool isBetween = arguments.From != arguments.At;
	if ((arguments.Camera ? 1 : 0) + (arguments.OfView ? 1 : 0) + (isBetween ? 1 : 0) > 1)
		return Error{"only one of these can be used: a Camera, OfView, or From and At"};
	if (arguments.OfView)
		return session.View().Eye(session.Shapes().BoundsOf(scene));
	if (isBetween)
	{
		RenderCamera camera;
		camera.Position = arguments.From;
		camera.Rotation = LookRotation(arguments.At - arguments.From);
		camera.Lens.FieldOfView = arguments.FieldOfView;
		return camera;
	}
	if (!arguments.Camera)
	{
		if (const Entity found = FindCamera(world); found != Entity::None)
			return CameraOf(world, found, session.Animations());
		const bool isFlat = scene.Things.empty() && scene.Terrains.empty() && !scene.Flats.empty() &&
							std::ranges::all_of(scene.Flats, [](const RenderFlat& flat)
								{ return flat.WorldFromLocal[0].z == 0 && flat.WorldFromLocal[1].z == 0; });
		return (isFlat ? CameraBefore : CameraAround)(
			session.Shapes().BoundsOf(scene), static_cast<float>(size.x) / static_cast<float>(size.y));
	}
	const Entity entity = world.Find(arguments.Camera);
	if (entity == Entity::None)
		return Error{std::format("there is no entity with the id {}", arguments.Camera.ToText())};
	if (!world.Has<Camera>(entity))
		return Error{std::format("\"{}\" has no Camera", world.NameOf(entity))};
	return CameraOf(world, entity, session.Animations());
}

Result<Json> TakeScreenshot(Session& session, const ScreenshotArguments& arguments)
{
	std::filesystem::path path;
	if (!arguments.Path.empty())
	{
		Result<std::filesystem::path> found = session.FindFile(arguments.Path);
		if (!found)
			return found.GetError();
		path = found.Take();
		if (path.extension() != ".png")
			return Error{"the name of the image file has to end in .png", arguments.Path};
		std::error_code code;
		if (!arguments.Overwrite && std::filesystem::exists(path, code))
			return Error{"already exists. Overwrite: true replaces it", session.NameFile(path)};
	}
	const Result<SceneRenderer*> renderer = session.Renderer();
	if (!renderer)
		return renderer.GetError();
	session.Shaders().Finish(); // Nobody wants a picture of what is only there for the time being.
	std::unique_ptr<World> later;
	if (arguments.Seconds > 0)
	{
		later = session.Shown().Copy();
		// In small steps: a motion that ends goes on to its Next, and fades take their time.
		constexpr float Step = 1.0f / 60;
		later->Each<Animator>(
			[&](Entity, Animator& animator)
			{
				for (float left = arguments.Seconds; left > 0; left -= Step)
					(*renderer)->Animations().Advance(animator, std::min(left, Step), 0);
			});
		SpritePlayer sprites(session.Assets());
		for (float left = arguments.Seconds; left > 0; left -= Step)
			sprites.Advance(*later, std::min(left, Step));
	}
	const World& world = later ? *later : session.Shown();
	RenderScene scene;
	if (arguments.OfView && !later)
		session.GatherShown(scene);
	else
		GatherScene(world, (*renderer)->Animations(), scene);
	uvec2 size(session.Game() ? session.Game()->Interface().Pixels() : InterfacePlay::UsualPixels);
	if (arguments.Width > 0)
		size.x = static_cast<uint32_t>(arguments.Width);
	if (arguments.Height > 0)
		size.y = static_cast<uint32_t>(arguments.Height);
	const Result<RenderCamera> camera = ChooseCamera(session, world, arguments, size, scene);
	if (!camera)
		return camera.GetError();
	const double clock = (session.Game() ? session.Game()->Seconds() : 0) + static_cast<double>(arguments.Seconds);
	RenderView view{
		.Eye = *camera, .Clock = clock, .Show = arguments.Show, .Graphics = session.Graphics(), .Dither = false};
	if (session.Game() && scene.Air)
		view.WindWay = session.Game()->WindWay() + static_cast<double>(scene.Air->WindSpeed * arguments.Seconds);
	if (arguments.Colliders)
		view.Overlay.Lines = LinesOfColliders(world, session.Shapes(), session.Animations());
	InterfaceLayout over;
	if (arguments.Interface && !arguments.OfView && arguments.From == arguments.At)
	{
		over = session.InterfaceFor(vec2(size));
		view.Interface = &over;
	}
	Result<Image> image = (*renderer)->Picture(scene, view, size);
	if (image && session.Textures().IsBusy())
	{
		session.Textures().Finish();
		image = (*renderer)->Picture(scene, view, size);
	}
	if (!image)
		return image.GetError();

	const RenderStatistics& statistics = (*renderer)->Statistics();
	Json out = Json::MakeObject({{"Width", size.x}, {"Height", size.y}, {"From", ToJson(camera->Position)},
		{"Degrees", ToJson(ToEulerDegrees(camera->Rotation))}, {"MeshParts", statistics.Parts},
		{"Sprites", statistics.Sprites}, {"TileSquares", statistics.TileSquares}, {"Particles", statistics.Particles},
		{"TerrainPatches", statistics.TerrainPatches}, {"DrawCalls", statistics.DrawCalls},
		{"Triangles", statistics.Triangles}, {"Lamps", statistics.Lamps},
		{"LampsWithoutTheirShadow", statistics.LampsWithoutTheirShadow}});
	const std::vector<std::byte> png = EncodePng(*image);
	if (path.empty())
		out.Set("Picture", Json::MakeObject({{"MimeType", "image/png"}, {"Data", EncodeBase64(png)}}));
	else if (const Result<void> good = WriteFile(path, png); !good)
		return good.GetError();
	else
		out.Set("Path", session.NameFile(path));
	return out;
}

} // namespace

void AddRenderCommands(CommandRegistry& commands, Session& session)
{
	commands.AddAction<ScreenshotArguments>(
		{"Render.Screenshot", "Screenshot",
			"Renders the scene, or the game while it is running, through one of its cameras or from any position. "
			"Returns the image, or writes it to a file. MeshParts is the number of mesh parts in the image. An object "
			"whose mesh, material or texture is missing has a magenta checkerboard; Log.Read gives the reason. The "
			"interface from Interface.Create is drawn over it."},
		[&](const ScreenshotArguments& arguments) { return TakeScreenshot(session, arguments); });
}

} // namespace Engine::Editor
