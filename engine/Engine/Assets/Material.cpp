#include "Engine/Assets/Material.h"

#include "Engine/Assets/ContentFile.h"

namespace Engine
{

void Describe(EnumBuilder<MaterialMode>& type)
{
	type.Name("MaterialMode");
	type.Value("Opaque", MaterialMode::Opaque);
	type.Value("Cutout", MaterialMode::Cutout);
	type.Value("Transparent", MaterialMode::Transparent);
}

void Describe(EnumBuilder<MaterialDetail>& type)
{
	type.Name("MaterialDetail");
	type.Value("None", MaterialDetail::None);
	type.Value("Mix", MaterialDetail::Mix);
	type.Value("Multiply", MaterialDetail::Multiply);
	type.Value("Multiply2x", MaterialDetail::MultiplyTwice);
	type.Value("Add", MaterialDetail::Add);
	type.Value("Subtract", MaterialDetail::Subtract);
	type.Value("SoftLight", MaterialDetail::SoftLight);
}

void Describe(StructBuilder<Material>& type)
{
	constexpr FieldOptions share = {.Min = 0, .Max = 1};
	const auto texture = [](std::string_view note) { return FieldOptions{.Note = note, .AssetKind = "Texture"}; };
	const auto noted = [](FieldOptions options, std::string_view note)
	{
		options.Note = note;
		return options;
	};
	type.Name("Material");
	type.Field("Mode", &Material::Mode,
		{.Note = "Opaque; Cutout: parts with an opacity below AlphaCutoff are invisible; Transparent: the background "
				 "is visible through it, depending on the opacity"});
	type.Field("AlphaCutoff", &Material::AlphaCutoff, {.Min = 0, .Max = 1, .FormerName = "CutoutLevel"});
	type.Field("IsTwoSided", &Material::IsTwoSided, {.Note = "Whether it is also visible from behind"});
	type.Field("IsUnlit", &Material::IsUnlit, {.Note = "Shows its color unchanged, without any lighting"});
	type.Field("Shader", &Material::Shader,
		{.Note = "A shader that replaces all colors, textures and numbers below. Null: none. Its MaterialValues node "
				 "gives it the values of this material",
			.AssetKind = "Shader"});
	type.Field("Color", &Material::Color,
		{.Note = "Linear, with the opacity last. Multiplied by the texture", .Min = 0, .Max = 1, .IsColor = true});
	type.Field("ColorTexture", &Material::ColorTexture, texture("Color, with the opacity in its alpha channel"));
	type.Field("Metallic", &Material::Metallic,
		{.Note = "0: not a metal; 1: metal. Multiplied by the texture", .Min = 0, .Max = 1, .FormerName = "Metalness"});
	type.Field("Roughness", &Material::Roughness,
		noted(share, "0: smooth like a mirror; 1: matte. Multiplied by the texture"));
	type.Field("MetalRoughTexture", &Material::MetalRoughTexture,
		texture("Roughness in the green channel, metalness in the blue one"));
	type.Field("NormalTexture", &Material::NormalTexture, texture("A normal map whose green channel points up"));
	type.Field("NormalStrength", &Material::NormalStrength, {.Min = 0, .Max = 10});
	type.Field("OcclusionTexture", &Material::OcclusionTexture, texture("Ambient occlusion, in the red channel"));
	type.Field("OcclusionStrength", &Material::OcclusionStrength, share);
	type.Field("OcclusionOnSecondUv", &Material::OcclusionOnSecondUv,
		{.Note = "Whether the occlusion texture uses the mesh's second UV channel"});
	type.Field("Emission", &Material::Emission,
		{.Note = "Light that it emits itself. Multiplied by the texture and the strength", .Min = 0, .IsColor = true});
	type.Field("EmissionStrength", &Material::EmissionStrength, {.Min = 0});
	type.Field("EmissionTexture", &Material::EmissionTexture, texture(""));
	constexpr std::string_view withDetail = "Detail: Mix, Multiply, Multiply2x, Add, Subtract, SoftLight";
	type.Field("Detail", &Material::Detail,
		{.Note = "How a second texture is blended over the color, as in an image editor: dirt, moss, a fine pattern"});
	type.Field("DetailTexture", &Material::DetailTexture,
		{.Note = "The second layer of color. Its alpha channel says where it is",
			.AssetKind = "Texture",
			.GoesWith = withDetail});
	type.Field("DetailStrength", &Material::DetailStrength, {.Min = 0, .Max = 1, .GoesWith = withDetail});
	type.Field("DetailMask", &Material::DetailMask,
		{.Note = "Where the second layer is visible, in the alpha channel. It is placed like the color texture",
			.AssetKind = "Texture",
			.GoesWith = withDetail});
	type.Field("DetailUsesVertexAlpha", &Material::DetailUsesVertexAlpha,
		{.Note = "Whether the second layer is visible only as far as the alpha painted on the mesh's vertices says",
			.GoesWith = withDetail});
	type.Field("DetailOnSecondUv", &Material::DetailOnSecondUv,
		{.Note = "Whether the second layer uses the mesh's second UV channel", .GoesWith = withDetail});
	type.Field("DetailTiling", &Material::DetailTiling,
		{.Note = "How often the second layer repeats for each time that the other textures do",
			.GoesWith = withDetail});
	type.Field("Tiling", &Material::Tiling, {.Note = "How often the textures repeat"});
	type.Field("Offset", &Material::Offset);
	type.Field("Rotation", &Material::Rotation,
		{.Note = "The rotation of the textures, clockwise", .Unit = "degrees", .FormerName = "Turn"});
}

Result<Material> LoadMaterialFile(const std::filesystem::path& path, const FileSource* from)
{
	Material material;
	if (const Result<void> good = LoadContentFile(path, Material::s_AssetKind, TypeOf<Material>(), &material, from);
		!good)
		return good.GetError();
	return material;
}

Result<void> SaveMaterialFile(const std::filesystem::path& path, const Material& material)
{
	return SaveContentFile(path, Material::s_AssetKind, TypeOf<Material>(), &material);
}

namespace
{

class MaterialFile : public AssetFile
{
public:
	explicit MaterialFile(const AssetSource& source)
		: m_Path(source.Path),
		  m_Files(source.Files)
	{
	}
	Result<std::shared_ptr<const void>> Read(const AssetPart*) override
	{
		Result<Material> material = LoadMaterialFile(m_Path, m_Files);
		if (!material)
			return material.GetError();
		return std::shared_ptr<const void>(std::make_shared<Material>(material.Take()));
	}

private:
	std::filesystem::path m_Path;
	const FileSource* m_Files;
};

} // namespace

AssetImporter MakeMaterialImporter()
{
	return {.Kind = Material::s_AssetKind,
		.Extensions = {".material"},
		.Open = [](const AssetSource& source) -> Result<std::unique_ptr<AssetFile>>
		{ return std::unique_ptr<AssetFile>(std::make_unique<MaterialFile>(source)); },
		.Content = &TypeOf<Material>(),
		.ReadContent = [](const std::filesystem::path& path, void* content) -> Result<void>
		{
			Result<Material> material = LoadMaterialFile(path);
			if (!material)
				return material.GetError();
			*static_cast<Material*>(content) = material.Take();
			return {};
		},
		.WriteContent = [](const std::filesystem::path& path, const void* content)
		{ return SaveMaterialFile(path, *static_cast<const Material*>(content)); }};
}

} // namespace Engine
