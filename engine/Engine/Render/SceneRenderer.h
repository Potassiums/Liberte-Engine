#pragma once
// Draws a scene: with shadows, light from the sky, ambient occlusion, glow, exposure and smooth edges. docs/RENDERER.md
// says in which steps.
#include "Engine/Assets/AssetDatabase.h"
#include "Engine/Render/GraphicsDevice.h"
#include "Engine/Render/GraphicsSettings.h"
#include "Engine/Render/Passes.h"
#include "Engine/Render/RenderScene.h"

namespace Engine
{

enum class RenderShow : uint8_t
{
	Picture,
	Occlusion, // Only how much of the sky each place sees.
	Normals,   // Only which way surfaces face: red to the right, green up, blue toward +Z.
	Wireframe, // Only the edges of all triangles, sprites and tiles, also of those behind others.
};
void Describe(EnumBuilder<RenderShow>& type);

struct RenderLine // From one place in the world to another.
{
	vec3 From{0.0f};
	vec3 To{0.0f};
	vec4 Color{1.0f};
	float Width = 0;      // Pixels. 0: the overlay's LineWidth.
	float Behind = 0.35f; // The share of it that is seen where something hides it.
};

struct RenderFace // Seen from both sides. A triangle's third corner counts twice.
{
	std::array<vec3, 4> Corners{};
	vec4 Color{1.0f};
	float Behind = 0.35f;
};

// What an editor shows over the picture. It changes nothing in it, neither its light nor its exposure.
struct RenderOverlay
{
	// Things with a line around them, also where something else hides them: there it is weaker.
	std::vector<Entity> Outlined;
	std::vector<Entity> MainOutlined; // In the other colour, and on top.
	float OutlineWidth = 2;           // Pixels.
	bool HasGrid = false;             // On the ground, where Y is 0.
	float GridStep = 1;               // Metres between the finest lines; from farther away there are fewer.
	std::vector<RenderFace> Faces;    // Anywhere in the world,
	std::vector<RenderLine> Lines;    // and these over them.
	float LineWidth = 1.5f;           // Pixels.
	// Colours are in the screen's numbers, 0 to 1.
	vec4 OutlineColor{0.31f, 0.73f, 0.91f, 0.7f};
	vec4 MainOutlineColor{0.31f, 0.73f, 0.91f, 1.0f};
	// The main line passes into another colour that goes around it, about this place in the world, and it can glow a
	// little. Where the one is and how strong the other follow from the clock, in seconds.
	vec3 OutlineRun{0.38f, 0.67f, 1.0f};
	vec3 OutlineMiddle{0.0f};
	double OutlineClock = 0;
	float GlowWidth = 0; // Pixels beyond the line.
	vec4 GridColor{0.55f, 0.57f, 0.6f, 0.45f};
	vec3 AxisX{0.88f, 0.31f, 0.30f};
	vec3 AxisZ{0.31f, 0.73f, 0.91f};
};

struct InterfaceLayout;
struct ProbeBake;

struct RenderView
{
	RenderCamera Eye;
	// Since the last picture, by which AutoExposure adapts. Infinite: at once.
	float Seconds = std::numeric_limits<float>::infinity();
	// The same for light that bounces, if that is something else. Where somebody works on a scene it may take a moment.
	std::optional<float> BounceSeconds;
	// Where several views show one world, that light goes on with the pictures of only one of them, until it has missed
	// so many of the others'. One that says that it is infinite does not wait.
	static constexpr uint32_t BounceWaits = 8;
	// The game's own time, by which shaders made of nodes move.
	double Clock = 0;
	// How many meters the wind has carried thick clouds. None: as if it had always blown as it does now.
	std::optional<double> WindWay;
	RenderShow Show = RenderShow::Picture;
	GraphicsSettings Graphics; // What the card cannot do of it is left out.
	RenderOverlay Overlay;
	const InterfaceLayout* Interface = nullptr; // What lies over the picture, laid out for its size.
	bool Dither = true;                         // Noise too weak to see that hides the steps between a screen's shades.
	ProbeBake* Bake = nullptr;                  // Nothing is drawn, but another step of this is done: see LightBaker.
};

struct RenderStatistics
{
	uint32_t Parts = 0;     // Of meshes, in the picture.
	uint32_t DrawCalls = 0; // For everything, shadows as well.
	uint32_t Sprites = 0;
	uint32_t TileSquares = 0; // Of 16 x 16 tiles.
	uint32_t Particles = 0;
	uint32_t ParticleEmitters = 0;
	uint32_t Decals = 0;
	uint32_t TerrainPatches = 0;  // Squares of 32 x 32 cells, whatever their size.
	uint32_t TerrainBlocks = 0;   // Of 128 x 128 cells, that were taken to the card for this picture.
	uint32_t TerrainsLeftOut = 0; // The card had no room for them.
	uint64_t Triangles = 0;
	uint32_t Skinned = 0;        // Meshes that were moved with the joints of a character, or by somebody's MeshShape.
	uint32_t InterfaceItems = 0; // Areas, shadows and letters.
	uint32_t Lamps = 0;
	uint32_t LampShadowMaps = 0;
	uint32_t LampsWithoutTheirShadow = 0; // There were too many: they shine through walls.
	uint32_t RayShadows = 0;              // Lights whose shadows are found by rays.
	uint32_t RayThings = 0;               // What rays of this view can meet, with
	uint32_t RayCharacters = 0;           // meshes of characters.
	uint32_t RayShapesMoved = 0;          // Those of them that have moved since the last picture.
	uint32_t ProbeVolumes = 0;            // Boxes in which light bounces.
	uint32_t Probes = 0;
	uint64_t ProbeRays = 0;              // Sent for this picture; none once the light has come to rest.
	uint32_t TerrainPiecesForRays = 0;   // Of the ground, made anew for this picture so that light bounces off them.
	uint32_t CloudTables = 0;            // Of clouds that were put somewhere, made anew for this picture.
	bool HasMotion = false;              // Something looks different when the clock goes on.
	bool HasUnsettledLight = false;      // The same picture again would show it more exactly.
	std::vector<PassTimer::Pass> Passes; // On the card, a few pictures ago.
};

// What has to be kept from one picture of a view to the next. One for each viewport.
class ViewBuffers;
class CompiledShaders;
class CompressedTextures;
struct NodePicture;

class SceneRenderer
{
public:
	// So many may wait for the card at once: what changes with each picture has a fixed number of places.
	static constexpr int s_PicturesAhead = 8;
	static Result<std::unique_ptr<SceneRenderer>> Create(GraphicsDevice& device, AssetDatabase& assets);
	~SceneRenderer();
	SceneRenderer(const SceneRenderer&) = delete;
	SceneRenderer& operator=(const SceneRenderer&) = delete;

	std::shared_ptr<ViewBuffers> MakeBuffers() const;
	// Over the whole of the target, which has one picture and may be of any size.
	void Render(nvrhi::ICommandList* commands, nvrhi::IFramebuffer* target, const RenderScene& scene,
		const RenderView& view, ViewBuffers& buffers);
	// Shaders made of nodes are taken from there, and not only from what was compiled before.
	void TakeShadersFrom(CompiledShaders& compiled);
	void TakeTexturesFrom(CompressedTextures& copies);
	uint64_t TextureBytes() const; // Device memory requirements of the uploaded asset textures, including alignment.
	// Meshes, materials and textures are asked for there: by one that must not wait until a file is read, say.
	void TakeAssetsFrom(AssetView& source);
	AssetView& AssetSource(); // Where they are asked for.
	// Nothing is written to the log about assets that cannot be drawn: another renderer draws the same ones.
	void LeaveRemarksToOthers();
	// The grounds of terrains are kept on the card for a while. This is for one that will not be asked for them again.
	void ForgetGrounds();
	const RenderStatistics& Statistics() const { return m_Statistics; } // Of the last picture.
	bool CanTraceRays() const;
	// What comes out of single nodes of a shader (NodePictures.h), with the textures it uses anyway.
	void DrawNodes(nvrhi::ICommandList* commands, nvrhi::IFramebuffer* target, std::span<const NodePicture> pictures,
		AssetId material, double clock);

	// Interfaces without a scene, over what is in the target already.
	void DrawInterfaces(
		nvrhi::ICommandList* commands, nvrhi::IFramebuffer* target, std::span<const InterfaceLayout> layouts);

	// A single picture, for a file. Waits for the card.
	Result<Image> Picture(
		const RenderScene& scene, const RenderCamera& eye, uvec2 size, RenderShow show = RenderShow::Picture)
	{
		return Picture(scene, RenderView{.Eye = eye, .Show = show, .Dither = false}, size);
	}
	Result<Image> Picture(const RenderScene& scene, const RenderView& view, uvec2 size);

	// For GatherScene.
	AnimationPlayer& Animations() { return m_Animations; }

private:
	SceneRenderer(GraphicsDevice& device, AssetDatabase& assets);

	struct Parts;
	GraphicsDevice& m_Device;
	AssetDatabase& m_Assets;
	AnimationPlayer m_Animations;
	std::unique_ptr<Parts> m_Parts;
	RenderStatistics m_Statistics;
};

} // namespace Engine
