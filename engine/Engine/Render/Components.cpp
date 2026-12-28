#include "Engine/Render/Components.h"

#include "Engine/Render/GlobalIllumination.h"

#include "Engine/Render/SpriteComponents.h"
#include "Engine/World/ComponentRegistry.h"

namespace Engine
{

void Describe(StructBuilder<MeshRenderer>& type)
{
	type.Name("MeshRenderer").Note("Draws a mesh where the entity is");
	type.Field("Mesh", &MeshRenderer::Mesh,
		{.Note = "Without one it draws the EditableMesh on the same entity, if there is one", .AssetKind = "Mesh"});
	type.Field("Materials", &MeshRenderer::Materials,
		{.Note = "For the parts of the mesh in their order. Where one is null or missing, the mesh brings its own",
			.AssetKind = "Material"});
	type.Field("CastsShadows", &MeshRenderer::CastsShadows);
	type.Field("ReceivesDecals", &MeshRenderer::ReceivesDecals,
		{.Note = "Decals lie on it where it is in their box. Off for what moves through them, such as a character"});
}

void Describe(StructBuilder<Decal>& type)
{
	type.Name("Decal").Note(
		"Lays a material onto the solid surfaces in a box around the entity, along its -Z: dirt, cracks, blood, signs. "
		"Meshes and terrain take it, not what is transparent, sprites or particles");
	type.Field("Material", &Decal::Material,
		{.Note = "Its color texture's alpha says where it is, whatever its Mode. Only one with a normal texture covers "
				 "the bumps of what is below",
			.AssetKind = "Material"});
	type.Field("Size", &Decal::Size,
		{.Note = "Of the box: the picture's width and height, and how deep it reaches, half of it to each side",
			.Unit = "m",
			.Min = 0.001});
	type.Field("Opacity", &Decal::Opacity, {.Min = 0, .Max = 1});
	type.Field("MaxAngle", &Decal::MaxAngle,
		{.Note = "It fades on surfaces that lean away from it by more than this. 180: it lies on all of them",
			.Unit = "degrees",
			.Min = 0,
			.Max = 180});
	type.Field("SortOrder", &Decal::SortOrder,
		{.Note = "Where several lie on each other, those with a higher one cover the others; with the same, those "
				 "farther down in the outliner do"});
}

void Describe(EnumBuilder<Projection>& type)
{
	type.Name("Projection").Value("Perspective", Projection::Perspective);
	type.Value("Orthographic", Projection::Orthographic);
}

void Describe(StructBuilder<Camera>& type)
{
	type.Name("Camera").Note("The game is seen through the camera with the highest Priority. It looks along -Z");
	type.Field("Projection", &Camera::Kind);
	type.Field("FieldOfView", &Camera::FieldOfView,
		{.Note = "From top to bottom, of a perspective camera", .Unit = "degrees", .Min = 1, .Max = 170});
	type.Field("Height", &Camera::Height,
		{.Note = "How much an orthographic camera sees from top to bottom", .Unit = "m", .Min = 0.001});
	type.Field("PixelsPerMetre", &Camera::PixelsPerMetre,
		{.Note = "For pixel art, with an orthographic camera: that of the pictures' Sheet. Height and place are then "
				 "rounded so that each of their pixels covers whole pixels of the screen. 0: off",
			.Min = 0});
	type.Field("Near", &Camera::Near, {.Note = "Nothing closer than this is seen", .Unit = "m", .Min = 0.001});
	type.Field("DepthOfField", &Camera::DepthOfField,
		{.Note = "How strongly what is nearer or farther away than FocusDistance is blurred. 0: not at all. At 1 a "
				 "point far "
				 "away becomes a disk with a radius of 4 % of the picture's height",
			.Min = 0,
			.Max = 1,
			.GoesWith = "Projection: Perspective"});
	type.Field("FocusDistance", &Camera::FocusDistance,
		{.Note = "How far ahead the picture is sharp",
			.Unit = "m",
			.Min = 0.01,
			.GoesWith = "Projection: Perspective"});
	type.Field("FocusRange", &Camera::FocusRange,
		{.Note = "How deep the sharp part is, half of it before FocusDistance and half behind it",
			.Unit = "m",
			.Min = 0,
			.GoesWith = "Projection: Perspective"});
	type.Field("MotionBlur", &Camera::MotionBlur,
		{.Note =
				"How long things leave streaks that move while a game is played, in shares of 1/30 s. Films have about "
				"0.6. 0: off",
			.Min = 0,
			.Max = 1});
	type.Field("Priority", &Camera::Priority);
}

namespace
{

constexpr FieldOptions LightColor = {.Note = "Linear", .Min = 0, .IsColor = true};
constexpr FieldOptions Candela = {.Unit = "cd", .Min = 0};
constexpr FieldOptions LightRange = {.Note = "It fades to nothing at this distance", .Unit = "m", .Min = 0.01};
constexpr FieldOptions Softness = {
	.Note = "How far the edge of a shadow is blurred to each side", .Unit = "m", .Min = 0, .Max = 10};
constexpr FieldOptions LampSize = {
	.Note = "Its width. The wider, the softer are shadows that are traced by rays (project setting Graphics)",
	.Unit = "m",
	.Min = 0,
	.Max = 100};

} // namespace

void Describe(StructBuilder<DirectionalLight>& type)
{
	type.Name("DirectionalLight").Note("A sun: shines along -Z, everywhere alike");
	type.Field("Color", &DirectionalLight::Color, LightColor);
	type.Field("Intensity", &DirectionalLight::Intensity,
		{.Note = "A white surface lit by 3.14 is as bright as white can be on a screen, at exposure 0",
			.Unit = "lx",
			.Min = 0});
	type.Field("CastsShadows", &DirectionalLight::CastsShadows);
	type.Field("ShadowSoftness", &DirectionalLight::ShadowSoftness, Softness);
	type.Field("ShadowDistance", &DirectionalLight::ShadowDistance,
		{.Note = "No shadows farther from the camera than this. The shorter, the sharper they are",
			.Unit = "m",
			.Min = 1,
			.Max = 10000});
	type.Field("Size", &DirectionalLight::Size,
		{.Note =
				"How wide it is in the sky. The wider, the softer are shadows that are traced by rays (project setting "
				"Graphics)",
			.Unit = "degrees",
			.Min = 0,
			.Max = 90});
}

void Describe(StructBuilder<PointLight>& type)
{
	type.Name("PointLight").Note("Shines in all directions");
	type.Field("Color", &PointLight::Color, LightColor);
	type.Field("Intensity", &PointLight::Intensity, Candela);
	type.Field("Range", &PointLight::Range, LightRange);
	type.Field("CastsShadows", &PointLight::CastsShadows, {.Note = "Costs as much as six spot lights with shadows"});
	type.Field("ShadowSoftness", &PointLight::ShadowSoftness, Softness);
	type.Field("Size", &PointLight::Size, LampSize);
}

void Describe(StructBuilder<SpotLight>& type)
{
	type.Name("SpotLight").Note("Shines along -Z, in a cone");
	type.Field("Color", &SpotLight::Color, LightColor);
	type.Field("Intensity", &SpotLight::Intensity, Candela);
	type.Field("Range", &SpotLight::Range, LightRange);
	type.Field("InnerAngle", &SpotLight::InnerAngle,
		{.Note = "From the middle to where it begins to fade", .Unit = "degrees", .Min = 0, .Max = 89});
	type.Field("OuterAngle", &SpotLight::OuterAngle,
		{.Note = "From the middle to where nothing of it is left", .Unit = "degrees", .Min = 0.1, .Max = 89});
	type.Field("CastsShadows", &SpotLight::CastsShadows);
	type.Field("ShadowSoftness", &SpotLight::ShadowSoftness, Softness);
	type.Field("Size", &SpotLight::Size, LampSize);
	type.Check(
		[](const SpotLight& light) -> Result<void>
		{
			if (light.InnerAngle > light.OuterAngle)
				return Error{"InnerAngle must not be larger than OuterAngle"};
			return {};
		});
}

void Describe(StructBuilder<Sky>& type)
{
	type.Name("Sky").Note("What is behind everything, and the light that comes from there. A scene needs only one");
	type.Field("Texture", &Sky::Texture,
		{.Note =
				"A picture of the whole surroundings, twice as wide as high (.hdr). Without one the sky has one colour",
			.AssetKind = "Texture"});
	type.Field("Color", &Sky::Color, {.Note = "Linear. Of the sky without a texture", .Min = 0, .IsColor = true});
	type.Field("Intensity", &Sky::Intensity, {.Min = 0});
	type.Field("Turn", &Sky::Turn, {.Note = "Around the vertical, counter-clockwise from above", .Unit = "degrees"});
	type.Field("IsVisible", &Sky::IsVisible, {.Note = "If not, it only gives light and the background is black"});
}

void Describe(EnumBuilder<Tonemapper>& type)
{
	type.Name("Tonemapper").Value("Filmic", Tonemapper::Filmic).Value("Neutral", Tonemapper::Neutral);
	type.Value("None", Tonemapper::None);
}

void Describe(StructBuilder<PostEffects>& type)
{
	type.Name("PostEffects").Note("How light becomes a picture. A scene needs only one");
	type.Field("Exposure", &PostEffects::Exposure,
		{.Note = "Each step up is twice as bright. With AutoExposure: how much brighter than it would choose",
			.Unit = "EV",
			.Min = -30,
			.Max = 30});
	type.Field("AutoExposure", &PostEffects::AutoExposure, {.Note = "Follows how bright the scene is, as an eye does"});
	type.Field("DarkestExposure", &PostEffects::DarkestExposure,
		{.Note = "AutoExposure goes no lower", .Unit = "EV", .Min = -30, .Max = 30});
	type.Field("BrightestExposure", &PostEffects::BrightestExposure,
		{.Note = "AutoExposure goes no higher", .Unit = "EV", .Min = -30, .Max = 30});
	type.Field("AdaptationSpeed", &PostEffects::AdaptationSpeed,
		{.Note = "How fast AutoExposure follows", .Unit = "per second", .Min = 0.01, .Max = 100});
	type.Field("Tonemapper", &PostEffects::Tone,
		{.Note = "How bright light is fitted into what a screen can show. Filmic: soft highlights and more contrast; "
				 "Neutral: colours stay as they are; None: everything too bright is cut off"});
	type.Field("Bloom", &PostEffects::Bloom, {.Note = "Glow around what is bright", .Min = 0, .Max = 1});
	type.Field("Occlusion", &PostEffects::Occlusion,
		{.Note = "Shade in corners and where things stand on each other. 0: none", .Min = 0, .Max = 1});
	type.Field("OcclusionRadius", &PostEffects::OcclusionRadius,
		{.Note = "How far away something may be to give such shade", .Unit = "m", .Min = 0.01, .Max = 20});
	type.Field("AntiAliasing", &PostEffects::AntiAliasing, {.Note = "Smooth edges"});
	type.Check(
		[](const PostEffects& effects) -> Result<void>
		{
			if (effects.DarkestExposure > effects.BrightestExposure)
				return Error{"DarkestExposure must not be above BrightestExposure"};
			return {};
		});
}

template <class T>
static void Add(ComponentRegistry& components)
{
	[[maybe_unused]] const bool isAdded = components.Add<T>().IsOk();
	assert(isAdded);
}

void AddRenderComponents(ComponentRegistry& components)
{
	Add<MeshRenderer>(components);
	Add<Decal>(components);
	Add<Camera>(components);
	Add<DirectionalLight>(components);
	Add<PointLight>(components);
	Add<SpotLight>(components);
	Add<Sky>(components);
	Add<GlobalIllumination>(components);
	Add<PostEffects>(components);
	Add<SpriteRenderer>(components);
	Add<TileMap>(components);
}

} // namespace Engine
