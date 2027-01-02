#pragma once
// The components that say how a scene looks.
//
// Light is counted as glTF does: a sun in lux, lamps in candela. A white surface that a light of 3.14 lux hits straight
// on is as bright as white can be on a screen, at an exposure of 0. Only the proportions matter, so a scene may as well
// be lit by a sun of 3 as by one of 100 000 and an exposure to match.
#include "Engine/Core/Id.h"
#include "Engine/Math/Math.h"
#include "Engine/Reflect/Type.h"

#include <vector>

namespace Engine
{

class ComponentRegistry;

// Where the vertices of a mesh are for the moment, in the space of the entity: cloth, hair, whatever is worked out
// while a game runs. As many as the mesh has, in its order. Without Normals or Tangents it keeps its own.
struct MeshShape
{
	std::vector<vec3> Positions;
	std::vector<vec3> Normals;
	std::vector<vec4> Tangents; // As in Mesh.
};

struct MeshRenderer
{
	AssetId Mesh;
	std::vector<AssetId> Materials; // For each part of the mesh; one that is missing or null: the mesh's own.
	bool CastsShadows = true;
	bool ReceivesDecals = true;

	// --- while a game is played; not saved ---
	// Whoever fills it in a step has the mesh drawn like this until it is changed again. It counts more than the joints
	// that the mesh may be bound to. Empty: the mesh as it is.
	MeshShape Shape = {};
};
void Describe(StructBuilder<MeshRenderer>& type);

struct Decal // Lies on what is solid in its box, as if thrown there along -Z.
{
	AssetId Material;
	vec3 Size{1.0f};
	float Opacity = 1;
	float MaxAngle = 80; // Degrees.
	int SortOrder = 0;
};
void Describe(StructBuilder<Decal>& type);

enum class Projection : uint8_t
{
	Perspective,
	Orthographic,
};
void Describe(EnumBuilder<Projection>& type);

struct Camera // Looks along -Z.
{
	Projection Kind = Projection::Perspective;
	float FieldOfView = 60;
	float Height = 10;
	float PixelsPerMeter = 0;
	float Near = 0.1f;
	float DepthOfField = 0;
	float FocusDistance = 5;
	float FocusRange = 0;
	float MotionBlur = 0;
	int Priority = 0;
};
void Describe(StructBuilder<Camera>& type);

struct DirectionalLight // Shines along -Z, everywhere.
{
	vec3 Color{1.0f};
	float Intensity = 3;
	bool CastsShadows = true;
	float ShadowSoftness = 0.03f;
	float ShadowDistance = 100;
	float Size = 0.53f; // Degrees.
	float LightShafts = 0;
};
void Describe(StructBuilder<DirectionalLight>& type);

struct PointLight
{
	vec3 Color{1.0f};
	float Intensity = 10;
	float Range = 10;
	bool CastsShadows = false;
	float ShadowSoftness = 0.03f;
	float Size = 0.1f; // Metres.
	float LightShafts = 0;
};
void Describe(StructBuilder<PointLight>& type);

struct SpotLight // Shines along -Z.
{
	vec3 Color{1.0f};
	float Intensity = 20;
	float Range = 15;
	float InnerAngle = 20;
	float OuterAngle = 30;
	bool CastsShadows = true;
	float ShadowSoftness = 0.03f;
	float Size = 0.1f; // Metres.
	float LightShafts = 0;
};
void Describe(StructBuilder<SpotLight>& type);

struct Sky // What is behind everything, and the light that comes from there.
{
	AssetId Texture;
	vec3 Color{0.25f, 0.3f, 0.4f};
	float Intensity = 1;
	float Rotation = 0;
	bool IsVisible = true;
};
void Describe(StructBuilder<Sky>& type);

enum class Tonemapper : uint8_t
{
	Filmic,
	Neutral,
	None,
};
void Describe(EnumBuilder<Tonemapper>& type);

struct PostProcessing
{
	float Exposure = 0;
	bool AutoExposure = false;
	float DarkestExposure = -4;
	float BrightestExposure = 4;
	float AdaptationSpeed = 2;
	Tonemapper Tone = Tonemapper::Filmic;
	float Contrast = 1;
	float Shadows = 0;
	float Highlights = 0;
	float Saturation = 1;
	float Bloom = 0.04f;
	float Occlusion = 1;
	float OcclusionRadius = 0.6f;
	bool AntiAliasing = true;
};
void Describe(StructBuilder<PostProcessing>& type);

void AddRenderComponents(ComponentRegistry& components); // With those of SpriteComponents.h.

} // namespace Engine
