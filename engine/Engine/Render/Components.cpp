#include "Engine/Render/Components.h"

#include "Engine/Render/Cloud.h"
#include "Engine/Render/Fog.h"
#include "Engine/Render/GlobalIllumination.h"

#include "Engine/Render/SpriteComponents.h"
#include "Engine/Render/Volume.h"
#include "Engine/World/ComponentRegistry.h"

namespace Engine
{

void Describe(StructBuilder<MeshRenderer>& type)
{
	type.Name("MeshRenderer").Note("Draws a mesh at the entity's position");
	type.Field("Mesh", &MeshRenderer::Mesh,
		{.Note = "Without a mesh it draws the EditableMesh on the same entity, if there is one", .AssetKind = "Mesh"});
	type.Field("Materials", &MeshRenderer::Materials,
		{.Note = "For the parts of the mesh in their order. Where one is null or missing, the mesh's own material is "
				 "used",
			.AssetKind = "Material"});
	type.Field("CastsShadows", &MeshRenderer::CastsShadows);
	type.Field("ReceivesDecals", &MeshRenderer::ReceivesDecals,
		{.Note = "Whether decals are visible on it. Turn this off for objects that move through decals, such as "
				 "characters"});
}

void Describe(StructBuilder<Decal>& type)
{
	type.Name("Decal").Note("Projects a material onto the surfaces in a box around the entity, along its -Z: dirt, "
							"cracks, blood, signs. It is "
							"visible on meshes and terrain, but not on transparent materials, sprites or particles");
	type.Field("Material", &Decal::Material,
		{.Note = "The alpha of its color texture is the shape of the decal, whatever its Mode. The surface keeps its "
				 "own "
				 "bumps unless the material has a normal texture",
			.AssetKind = "Material"});
	type.Field("Size", &Decal::Size,
		{.Note = "The size of the box: the width and height of the image, and the depth, half of it to each side",
			.Unit = "m",
			.Min = 0.001});
	type.Field("Opacity", &Decal::Opacity, {.Min = 0, .Max = 1});
	type.Field("MaxAngle", &Decal::MaxAngle,
		{.Note = "The decal fades out on surfaces that are tilted away from it by more than this. 180: it is on all of "
				 "them",
			.Unit = "degrees",
			.Min = 0,
			.Max = 180});
	type.Field("SortOrder", &Decal::SortOrder,
		{.Note =
				"Higher ones are drawn over lower ones. With the same value, later ones in the Outliner are drawn over "
				"earlier ones"});
}

void Describe(EnumBuilder<Projection>& type)
{
	type.Name("Projection").Value("Perspective", Projection::Perspective);
	type.Value("Orthographic", Projection::Orthographic);
}

void Describe(StructBuilder<Camera>& type)
{
	type.Name("Camera").Note("The game is shown through the camera with the highest Priority. It looks along -Z");
	type.Field("Projection", &Camera::Kind);
	type.Field("FieldOfView", &Camera::FieldOfView,
		{.Note = "The vertical angle, for a perspective camera", .Unit = "degrees", .Min = 1, .Max = 170});
	type.Field("Height", &Camera::Height,
		{.Note = "The visible height, for an orthographic camera", .Unit = "m", .Min = 0.001});
	type.Field("PixelsPerMeter", &Camera::PixelsPerMeter,
		{.Note = "For pixel art, with an orthographic camera: the value of the images' Sheet. Height and position are "
				 "then rounded so that each of their pixels covers whole pixels of the screen. 0: off",
			.Min = 0,
			.FormerName = "PixelsPerMetre"});
	type.Field("Near", &Camera::Near, {.Note = "Nothing closer than this is visible", .Unit = "m", .Min = 0.001});
	type.Field("DepthOfField", &Camera::DepthOfField,
		{.Note = "How strongly everything nearer or farther than FocusDistance is blurred. At 1, a point far away "
				 "becomes a disc with a radius of 4 % of the frame's height. 0: off",
			.Min = 0,
			.Max = 1,
			.GoesWith = "Projection: Perspective"});
	type.Field("FocusDistance", &Camera::FocusDistance,
		{.Note = "The distance from the camera at which everything is sharp",
			.Unit = "m",
			.Min = 0.01,
			.GoesWith = "Projection: Perspective"});
	type.Field("FocusRange", &Camera::FocusRange,
		{.Note = "The depth of the sharp area, half of it in front of FocusDistance and half behind it",
			.Unit = "m",
			.Min = 0,
			.GoesWith = "Projection: Perspective"});
	type.Field("MotionBlur", &Camera::MotionBlur,
		{.Note = "How strongly movement is blurred while the game is running: the exposure time as a fraction of "
				 "1/30 s. Movies use about 0.6. 0: off",
			.Min = 0,
			.Max = 1});
	type.Field("Priority", &Camera::Priority);
}

namespace
{

constexpr FieldOptions LightColor = {.Note = "Linear", .Min = 0, .IsColor = true};
constexpr FieldOptions Candela = {.Unit = "cd", .Min = 0};
constexpr FieldOptions LightRange = {.Note = "The light fades to nothing at this distance", .Unit = "m", .Min = 0.01};
constexpr FieldOptions Softness = {
	.Note = "The blur of a shadow's edge, to each side", .Unit = "m", .Min = 0, .Max = 10};
constexpr FieldOptions LampSize = {
	.Note = "Its width. The larger it is, the softer are shadows that are traced by rays (project setting Graphics)",
	.Unit = "m",
	.Min = 0,
	.Max = 100};
constexpr FieldOptions Shafts = {
	.Note = "How clearly its light is seen in the air, as beams between shadows. 0: off; about 1 is a lamp in mist",
	.Min = 0,
	.Max = 10};

} // namespace

void Describe(StructBuilder<DirectionalLight>& type)
{
	type.Name("DirectionalLight").Note("A sun: shines along -Z with the same strength everywhere");
	type.Field("Color", &DirectionalLight::Color, LightColor);
	type.Field("Intensity", &DirectionalLight::Intensity,
		{.Note = "At 3.14 a white surface has the brightest white of a screen, with exposure 0",
			.Unit = "lx",
			.Min = 0});
	type.Field("CastsShadows", &DirectionalLight::CastsShadows);
	type.Field("ShadowSoftness", &DirectionalLight::ShadowSoftness, Softness);
	type.Field("ShadowDistance", &DirectionalLight::ShadowDistance,
		{.Note = "The maximum distance of shadows from the camera. Shorter distances make them sharper",
			.Unit = "m",
			.Min = 1,
			.Max = 10000});
	type.Field("Size", &DirectionalLight::Size,
		{.Note = "Its width in the sky. The larger it is, the softer are shadows that are traced by rays (project "
				 "setting Graphics)",
			.Unit = "degrees",
			.Min = 0,
			.Max = 90});
	type.Field("LightShafts", &DirectionalLight::LightShafts,
		{.Note = "How clearly its light is seen in the air, as beams between shadows, as far as ShadowDistance. 0: "
				 "off; about 1 in the open, 5 to 10 in a room",
			.Min = 0,
			.Max = 10});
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
	type.Field("LightShafts", &PointLight::LightShafts, Shafts);
}

void Describe(StructBuilder<SpotLight>& type)
{
	type.Name("SpotLight").Note("Shines along -Z, in a cone");
	type.Field("Color", &SpotLight::Color, LightColor);
	type.Field("Intensity", &SpotLight::Intensity, Candela);
	type.Field("Range", &SpotLight::Range, LightRange);
	type.Field("InnerAngle", &SpotLight::InnerAngle,
		{.Note = "From the center to where it starts to fade", .Unit = "degrees", .Min = 0, .Max = 89});
	type.Field("OuterAngle", &SpotLight::OuterAngle,
		{.Note = "From the center to where it has faded completely", .Unit = "degrees", .Min = 0.1, .Max = 89});
	type.Field("CastsShadows", &SpotLight::CastsShadows);
	type.Field("ShadowSoftness", &SpotLight::ShadowSoftness, Softness);
	type.Field("Size", &SpotLight::Size, LampSize);
	type.Field("LightShafts", &SpotLight::LightShafts, Shafts);
	type.Check(
		[](const SpotLight& light) -> Result<void>
		{
			if (light.InnerAngle > light.OuterAngle)
				return Error{"InnerAngle cannot be larger than OuterAngle"};
			return {};
		});
}

void Describe(StructBuilder<Sky>& type)
{
	type.Name("Sky").Note("The background behind everything, and the light that comes from it. A scene only needs one");
	type.Field("Texture", &Sky::Texture,
		{.Note = "A panorama of the surroundings, twice as wide as high (.hdr). Without one the sky has a single color",
			.AssetKind = "Texture"});
	type.Field(
		"Color", &Sky::Color, {.Note = "Linear. The color of a sky without a texture", .Min = 0, .IsColor = true});
	type.Field("Intensity", &Sky::Intensity, {.Min = 0});
	type.Field("Rotation", &Sky::Rotation,
		{.Note = "Around the vertical axis, counterclockwise from above", .Unit = "degrees", .FormerName = "Turn"});
	type.Field("IsVisible", &Sky::IsVisible, {.Note = "False: the sky only gives light and the background is black"});
}

void Describe(EnumBuilder<Tonemapper>& type)
{
	type.Name("Tonemapper").Value("Filmic", Tonemapper::Filmic).Value("Neutral", Tonemapper::Neutral);
	type.Value("None", Tonemapper::None);
}

void Describe(StructBuilder<PostProcessing>& type)
{
	type.Name("PostProcessing")
		.FormerName("PostEffects")
		.Note("How light is turned into the final image. A scene only needs one");
	type.Field("Exposure", &PostProcessing::Exposure,
		{.Note = "Each step up is twice as bright. With AutoExposure: an offset to its result",
			.Unit = "EV",
			.Min = -30,
			.Max = 30});
	type.Field("AutoExposure", &PostProcessing::AutoExposure,
		{.Note = "Adjusts to the brightness of the scene, as an eye does. The light of Fog does not count"});
	type.Field("DarkestExposure", &PostProcessing::DarkestExposure,
		{.Note = "The minimum for AutoExposure", .Unit = "EV", .Min = -30, .Max = 30});
	type.Field("BrightestExposure", &PostProcessing::BrightestExposure,
		{.Note = "The maximum for AutoExposure", .Unit = "EV", .Min = -30, .Max = 30});
	type.Field("AdaptationSpeed", &PostProcessing::AdaptationSpeed,
		{.Note = "How fast AutoExposure adjusts", .Unit = "per second", .Min = 0.01, .Max = 100});
	type.Field("Tonemapper", &PostProcessing::Tone,
		{.Note = "How bright light is mapped to the range of a screen. Filmic: soft highlights and more contrast; "
				 "Neutral: colors stay as they are; None: everything too bright is cut off"});
	type.Field("Contrast", &PostProcessing::Contrast,
		{.Note = "The difference between dark and bright. Above 1 it is larger, below 1 smaller. Medium brightness "
				 "stays as it is",
			.Min = 0.1,
			.Max = 4});
	type.Field("Shadows", &PostProcessing::Shadows,
		{.Note = "The dark end of the curve, its toe. Above 0 dark areas get brighter, below 0 darker",
			.Min = -1,
			.Max = 1});
	type.Field("Highlights", &PostProcessing::Highlights,
		{.Note =
				"The bright end of the curve, its shoulder. Above 0 bright areas get brighter; below 0 they get darker "
				"and show more detail",
			.Min = -1,
			.Max = 1});
	type.Field("Saturation", &PostProcessing::Saturation,
		{.Note = "How strong colors are. 0: black and white; 1: as they are", .Min = 0, .Max = 4});
	type.Field("Bloom", &PostProcessing::Bloom, {.Note = "A glow around bright areas", .Min = 0, .Max = 1});
	type.Field("Occlusion", &PostProcessing::Occlusion,
		{.Note = "The strength of shading in corners and where objects touch. 0: none", .Min = 0, .Max = 1});
	type.Field("OcclusionRadius", &PostProcessing::OcclusionRadius,
		{.Note = "The maximum distance between surfaces for this shading", .Unit = "m", .Min = 0.01, .Max = 20});
	type.Field("AntiAliasing", &PostProcessing::AntiAliasing, {.Note = "Smooths jagged edges"});
	type.Check(
		[](const PostProcessing& effects) -> Result<void>
		{
			if (effects.DarkestExposure > effects.BrightestExposure)
				return Error{"DarkestExposure cannot be higher than BrightestExposure"};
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
	Add<PostProcessing>(components);
	Add<Cloud>(components);
	Add<Fog>(components);
	Add<Volume>(components);
	Add<SpriteRenderer>(components);
	Add<TileMap>(components);
}

} // namespace Engine
