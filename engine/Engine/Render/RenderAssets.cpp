#include "Engine/Render/RenderAssets.h"

#include "Engine/Assets/BuiltIn.h"
#include "Engine/Assets/Model.h"
#include "Engine/Core/Hash.h"
#include "Engine/Core/Log.h"
#include "Engine/ShaderGraph/ShaderNodes.h"

#include <glm/gtc/packing.hpp>

#include <algorithm>
#include <bit>
#include <cmath>
#include <format>
#include <iterator>

namespace Engine
{
namespace
{

// All of a vertex but its position, which stands by itself: shadows need no more than that.
struct VertexAttributes
{
	int16_t Normal[4];
	int16_t Tangent[4];
	vec2 Uv;
	vec2 SecondUv;
	uint32_t Color;
};
static_assert(sizeof(VertexAttributes) == s_VertexAttributesSize);

// Of the frames; Sprite.hlsl knows it too. The first one is plain.
constexpr uint32_t s_MissingFrame = 1;

uint32_t PackPixels(vec2 pixels)
{
	return static_cast<uint32_t>(pixels.x) | static_cast<uint32_t>(pixels.y) << 16;
}

int16_t PackUnit(float value)
{
	return static_cast<int16_t>(std::lround(std::clamp(value, -1.0f, 1.0f) * 32767));
}

} // namespace

RenderAssets::RenderAssets(nvrhi::IDevice* device, AssetDatabase& assets)
	: m_Device(device),
	  m_Source(&assets),
	  m_HasRays(device->queryFeatureSupport(nvrhi::Feature::RayQuery)),
	  m_Shaders(device, assets)
{
	m_TextureLayout = device->createBindlessLayout(nvrhi::BindlessLayoutDesc()
			.setVisibility(nvrhi::ShaderType::All) // Rays read them as well, while they are computed.
			.setMaxCapacity(Shaders::MostTextures)
			.addRegisterSpace(nvrhi::BindingLayoutItem::Texture_SRV(1)));
	m_Table = device->createDescriptorTable(m_TextureLayout);
	for (uint32_t i = 0; i < Shaders::SamplerCount; i++)
	{
		const auto way = [](uint32_t wrap)
		{
			return wrap == 0   ? nvrhi::SamplerAddressMode::Repeat
				   : wrap == 1 ? nvrhi::SamplerAddressMode::MirroredRepeat
							   : nvrhi::SamplerAddressMode::ClampToEdge;
		};
		nvrhi::SamplerDesc desc;
		desc.setAddressU(way(i / 3 % 3)).setAddressV(way(i % 3)).setAddressW(nvrhi::SamplerAddressMode::Repeat);
		const bool isPixelated = i / 9 == 1;
		desc.setAllFilters(true).setMagFilter(!isPixelated).setMaxAnisotropy(isPixelated ? 1.0f : 8.0f);
		m_Samplers.push_back(device->createSampler(desc));
	}
}

std::shared_ptr<const BakedLight> RenderAssets::GetBakedLight(AssetId id)
{
	if (const auto found = m_BakedLights.find(id); found != m_BakedLights.end())
		return found->second.first;
	const Result<std::shared_ptr<const BakedLight>> light = m_Source->Load<BakedLight>(id);
	if (!light)
		Complain(id, light.GetError());
	const AssetEntry* entry = m_Source->Find(id);
	return m_BakedLights.emplace(id, std::pair{light ? *light : nullptr, entry ? entry->Version : 0})
		.first->second.first;
}

void RenderAssets::Complain(AssetId id, const Error& error)
{
	if (!IsQuiet && m_Complained.insert(id).second)
		Log::Error("Render", "{}", error.Describe());
}

bool RenderAssets::Begin(nvrhi::ICommandList* commands)
{
	m_Commands = commands;
	std::erase_if(m_EditedMeshes, [](const auto& mesh) { return mesh.second.Source.expired(); });
	m_Uses++;
	DropMoving();
	const bool haveShadersChanged = m_Shaders.HasNews();
	if (m_Copies && m_CopyRevision != m_Copies->Revision())
	{
		m_CopyRevision = m_Copies->Revision();
		SwapTextures();
	}
	if (m_Revision == m_Source->Revision() && !haveShadersChanged)
		return false;
	uint64_t look = 0;
	for (const AssetEntry* entry : m_Source->All())
		if (entry->Kind == Mesh::s_AssetKind || entry->Kind == Model::s_AssetKind ||
			entry->Kind == Texture::s_AssetKind || entry->Kind == Material::s_AssetKind ||
			entry->Kind == ShaderGraph::s_AssetKind)
			look += HashBytes(std::as_bytes(std::span(&entry->Id, 1)), entry->Version + 1);
	if (look != m_LookHash || haveShadersChanged)
		m_LookVersion++;
	m_LookHash = look;
	m_Generation++;
	DropWhatChanged();
	m_Revision = m_Source->Revision();
	return true;
}

void RenderAssets::DropWhatChanged()
{
	const auto isStale = [&](AssetId id, uint32_t version)
	{
		const AssetEntry* entry = m_Source->Find(id);
		return !entry || entry->Version != version;
	};
	m_Complained.clear();
	std::erase_if(m_Meshes, [&](const auto& mesh) { return isStale(mesh.first, mesh.second.Version); });
	std::erase_if(m_SkyPictures, [&](const auto& sky) { return isStale(sky.first, sky.second.second); });
	std::erase_if(m_BakedLights, [&](const auto& light) { return isStale(light.first, light.second.second); });
	// No picture that is still being drawn may lose a texture, or see another one in its place in the table.
	std::vector<uint32_t> places;
	std::vector<nvrhi::TextureHandle> textures;
	std::erase_if(m_TexturesOnCard,
		[&](const auto& texture)
		{
			if (!isStale(texture.first.Id, texture.second.Version))
				return false;
			if (texture.second.Texture)
			{
				places.push_back(texture.second.Place);
				textures.push_back(texture.second.Texture);
			}
			return true;
		});
	if (!places.empty())
		m_Device->waitForIdle();
	m_FreePlaces.insert(m_FreePlaces.end(), places.begin(), places.end());
	// Materials are small: they are all made anew, with the places their textures have now.
	m_MaterialsOnCard.clear();
	m_PlainMaterials.clear();
	m_MaterialData.clear();
	m_Shaders.Begin();
	m_MaterialsChanged = true;
	m_Sheets.clear();
	m_FrameData.clear();
	m_FrameData.push_back({0, 1 | 1 << 16, uvec2(0), 0, 1 | 1 << 16, Shaders::FrameIsPlain, 0});
	m_FrameData.push_back(m_FrameData[0]);
	m_FrameData[s_MissingFrame].Flags |= Shaders::FrameIsMissing;
	m_FramesChanged = true;
}

void RenderAssets::DropMoving()
{
	constexpr uint64_t KeptFor = 60; // Several views take turns here, and not all of them show it.
	const auto isOld = [&](const auto& moving) { return moving.second.LastUse + KeptFor < m_Uses; };
	if (std::ranges::none_of(m_Moving, isOld))
		return;
	m_Device->waitForIdle(); // For the same reason as below.
	std::erase_if(m_Moving,
		[&](const auto& moving)
		{
			if (!isOld(moving))
				return false;
			FreePlace(moving.second.Place);
			return true;
		});
}

void RenderAssets::End()
{
	if (m_FramesChanged)
		m_Frames.Write(m_Device, m_Commands, m_FrameData.data(), m_FrameData.size());
	m_FramesChanged = false;
	if (m_MaterialsChanged)
		m_Materials.Write(m_Device, m_Commands, m_MaterialData.data(), m_MaterialData.size());
	m_MaterialsChanged = false;
	m_Shaders.Write(m_Commands);
	m_Source->CloseFiles();
	m_Commands = nullptr;
}

// ---------------------------------------------------------------------------------------------------------------------

static float EdgeGapOf(const Mesh& mesh, const MeshPart& part)
{
	const uint32_t triangles = part.IndexCount / 3;
	const uint32_t stride = triangles / 4096 + 1; // Of so many the others are no different.
	double sum = 0;
	uint32_t count = 0;
	for (uint32_t i = 0; i < triangles; i += stride, count++)
	{
		const auto corner = [&](uint32_t which)
		{ return mesh.Positions[mesh.Indices[part.FirstIndex + size_t(i) * 3 + which]]; };
		const vec3 a = corner(0), b = corner(1), c = corner(2);
		const float longest = std::max({glm::distance(a, b), glm::distance(b, c), glm::distance(c, a)});
		if (longest > 0) // From the longest edge to the corner across.
			sum += glm::length(glm::cross(b - a, c - a)) / longest;
	}
	return count == 0 ? 0.0f : static_cast<float>(sum / count);
}

MeshOnCard RenderAssets::Upload(const Mesh& mesh)
{
	MeshOnCard out;
	out.Number = m_MeshCount++;
	out.Parts = mesh.Parts;
	out.Box = mesh.Box;
	if (mesh.Indices.empty())
	{
		out.Parts.clear();
		return out;
	}
	for (const MeshPart& part : out.Parts)
		out.EdgeGaps.push_back(EdgeGapOf(mesh, part));
	std::vector<VertexAttributes> attributes(mesh.Positions.size());
	for (size_t i = 0; i < attributes.size(); i++)
	{
		const vec3 normal = mesh.Normals[i];
		const vec4 tangent = mesh.Tangents[i];
		attributes[i] = {{PackUnit(normal.x), PackUnit(normal.y), PackUnit(normal.z), 0},
			{PackUnit(tangent.x), PackUnit(tangent.y), PackUnit(tangent.z), PackUnit(tangent.w)}, mesh.Uvs[i],
			mesh.SecondUvs[i], mesh.Colors[i]};
	}
	const auto fill =
		[&](nvrhi::BufferHandle& buffer, const auto& data, nvrhi::BufferDesc desc, nvrhi::ResourceStates state)
	{
		const size_t bytes = data.size() * sizeof(data[0]);
		desc.setIsAccelStructBuildInput(m_HasRays);
		buffer = m_Device->createBuffer(desc.setByteSize(bytes).enableAutomaticStateTracking(state));
		m_Commands->writeBuffer(buffer, data.data(), bytes);
		// Shaders find them by their addresses, and nobody would wait for the writing for those.
		if (m_HasRays)
			m_Commands->setPermanentBufferState(
				buffer, state | nvrhi::ResourceStates::ShaderResource | nvrhi::ResourceStates::AccelStructBuildInput);
	};
	// Skin.hlsl reads them too, if the mesh is bound to joints or somebody sets its vertices.
	nvrhi::BufferDesc vertices =
		nvrhi::BufferDesc().setIsVertexBuffer(true).setCanHaveRawViews(true).setDebugName("Vertices");
	out.VertexCount = static_cast<uint32_t>(mesh.Positions.size());
	if (!mesh.Skin.empty())
	{
		static_assert(sizeof(VertexSkin) == 16); // Skin.hlsl reads them.
		out.SkinJoints = mesh.SkinJoints;
		fill(out.Weights, mesh.Skin, nvrhi::BufferDesc().setCanHaveRawViews(true).setDebugName("Weights"),
			nvrhi::ResourceStates::ShaderResource);
	}
	fill(out.Positions, mesh.Positions, vertices, nvrhi::ResourceStates::VertexBuffer);
	fill(out.Attributes, attributes, vertices, nvrhi::ResourceStates::VertexBuffer);
	fill(out.Indices, mesh.Indices, nvrhi::BufferDesc().setIsIndexBuffer(true).setDebugName("Indices"),
		nvrhi::ResourceStates::IndexBuffer);
	return out;
}

const MeshOnCard& RenderAssets::GetMesh(AssetId id)
{
	if (const auto found = m_Meshes.find(id); found != m_Meshes.end())
		return found->second;
	Result<std::shared_ptr<const Mesh>> mesh = m_Source->Load<Mesh>(id);
	MeshOnCard out;
	if (mesh)
		out = Upload(**mesh);
	else
	{
		Complain(id, mesh.GetError());
		out = Upload(**m_Source->Load<Mesh>(BuiltInMesh("Cube")));
		for (MeshPart& part : out.Parts)
			part.Material = id; // Which is no material: so it gets the one that nobody overlooks.
	}
	const AssetEntry* entry = m_Source->Find(id);
	out.Version = entry ? entry->Version : 0;
	return m_Meshes[id] = std::move(out);
}

const MeshOnCard& RenderAssets::GetMesh(const Shared<EditMesh>& mesh)
{
	EditedOnCard& found = m_EditedMeshes[mesh.Pointer().get()];
	if (found.Source.lock() != mesh.Pointer()) // Another one may have come to lie where an old one was.
		found = {mesh.Pointer(), Upload(ToMesh(*mesh))};
	return found.Mesh;
}

// ---------------------------------------------------------------------------------------------------------------------

uint64_t RenderAssets::TextureBytes() const
{
	uint64_t bytes = 0;
	for (const auto& [key, onCard] : m_TexturesOnCard)
		if (onCard.Texture)
			bytes += m_Device->getTextureMemoryRequirements(onCard.Texture).size;
	return bytes;
}

// An unchanged slot and sampler keep all materials, including those of shaders, valid across a swap.
void RenderAssets::SwapTextures()
{
	bool waited = false;
	for (auto& [key, onCard] : m_TexturesOnCard)
	{
		if (!onCard.IsTemporary || !onCard.Texture)
			continue;
		const AssetEntry* entry = m_Source->Find(key.Id);
		if (!entry || entry->Version != onCard.Version)
			continue;
		const auto answer = m_Copies->Find({entry->ReplacedBy ? entry->ReplacedBy : key.Id, key.Use});
		onCard.IsTemporary = answer.Is == CompressedTextures::State::Making;
		if (!answer.Picture)
			continue;
		if (!waited)
		{
			m_Device->waitForIdle();
			waited = true;
		}
		onCard.Texture = Upload(*answer.Picture, entry->Name);
		m_Device->writeDescriptorTable(m_Table, nvrhi::BindingSetItem::Texture_SRV(onCard.Place, onCard.Texture));
		if (key.Use == TextureUse::Sprite)
		{
			const auto& desc = answer.Picture->Description;
			for (Shaders::FrameData& frame : m_FrameData)
				if (!(frame.Flags & Shaders::FrameIsPlain) && frame.Texture == onCard.Place)
				{
					frame.UploadedSize = PackPixels(vec2(desc.Size));
					frame.Flags = (frame.Flags & ~Shaders::FrameLastMip) | (desc.Levels() - 1);
				}
			m_FramesChanged = true;
		}
	}
}

nvrhi::TextureHandle RenderAssets::Upload(const CompressedTexture& texture, const std::string& name)
{
	const TextureDescription& info = texture.Description;
	const auto format = info.Format == TextureFormat::Bc5 ? nvrhi::Format::BC5_UNORM
						: info.Format == TextureFormat::Bc7
							? (info.IsSrgb() ? nvrhi::Format::BC7_UNORM_SRGB : nvrhi::Format::BC7_UNORM)
							: (info.IsSrgb() ? nvrhi::Format::SRGBA8_UNORM : nvrhi::Format::RGBA8_UNORM);
	const auto out = m_Device->createTexture(nvrhi::TextureDesc()
			.setDebugName(name)
			.setWidth(info.Size.x)
			.setHeight(info.Size.y)
			.setMipLevels(info.Levels())
			.setFormat(format)
			.enableAutomaticStateTracking(nvrhi::ResourceStates::ShaderResource));
	const std::byte* data = texture.Data.data();
	for (uint32_t mip = 0; mip < info.Levels(); mip++)
	{
		m_Commands->writeTexture(out, 0, mip, data, info.RowBytes(mip));
		data += info.MipBytes(mip);
	}
	return out;
}

nvrhi::TextureHandle RenderAssets::Upload(const Texture& texture, TextureUse use, const std::string& name)
{
	nvrhi::TextureDesc desc;
	desc.setDebugName(name).enableAutomaticStateTracking(nvrhi::ResourceStates::ShaderResource);
	if (texture.IsHdr())
	{
		const HdrImage& light = texture.Light;
		std::vector<uint64_t> pixels(size_t(light.Width) * light.Height);
		for (size_t i = 0; i < pixels.size(); i++)
			pixels[i] = glm::packHalf4x16(vec4(
				glm::min(vec3(light.Pixels[i * 3], light.Pixels[i * 3 + 1], light.Pixels[i * 3 + 2]), vec3(65000)), 1));
		desc.setWidth(light.Width).setHeight(light.Height).setFormat(nvrhi::Format::RGBA16_FLOAT);
		const nvrhi::TextureHandle out = m_Device->createTexture(desc);
		m_Commands->writeTexture(out, 0, 0, pixels.data(), size_t(light.Width) * sizeof(uint64_t));
		return out;
	}
	Image multiplied;
	if (use == TextureUse::Sprite)
		MultiplyOpacity(multiplied = texture.Picture);
	const Image& picture = use == TextureUse::Sprite ? multiplied : texture.Picture;
	const std::vector<Image> mips = MakeMips(picture, use);
	desc.setWidth(texture.Picture.Width).setHeight(texture.Picture.Height);
	desc.setMipLevels(static_cast<uint32_t>(mips.size()) + 1);
	const bool isColor = use == TextureUse::Color || use == TextureUse::Sprite;
	desc.setFormat(isColor ? nvrhi::Format::SRGBA8_UNORM : nvrhi::Format::RGBA8_UNORM);
	const nvrhi::TextureHandle out = m_Device->createTexture(desc);
	for (uint32_t mip = 0; mip <= mips.size(); mip++)
	{
		const Image& image = mip == 0 ? picture : mips[mip - 1];
		m_Commands->writeTexture(out, 0, mip, image.Pixels.data(), size_t(image.Width) * 4);
	}
	return out;
}

uint32_t RenderAssets::GetTexture(AssetId id, TextureUse use, bool& hasFailed)
{
	if (!id)
		return Shaders::NoTexture;
	const TextureCopy key{id, use};
	auto found = m_TexturesOnCard.find(key);
	if (found == m_TexturesOnCard.end())
	{
		TextureOnCard out;
		const AssetEntry* entry = m_Source->Find(id);
		out.Version = entry ? entry->Version : 0;
		if (m_FreePlaces.empty() && m_NextPlace >= Shaders::MostTextures)
			Complain(id, {std::format("there are more than {} textures at once", Shaders::MostTextures)});
		else
		{
			const auto sampler = [](const auto& settings)
			{
				return static_cast<uint32_t>(settings.Filter) * 9 + static_cast<uint32_t>(settings.WrapU) * 3 +
					   static_cast<uint32_t>(settings.WrapV);
			};
			const auto copy = entry && m_Copies ? m_Copies->Find({entry->ReplacedBy ? entry->ReplacedBy : id, use})
												: CompressedTextures::Answer{};
			if (copy.Picture)
			{
				out.Texture = Upload(*copy.Picture, entry->Name);
				out.Sampler = sampler(copy.Picture->Description);
			}
			else if (const auto texture = m_Source->Load<Texture>(id))
			{
				out.Texture = Upload(**texture, use, entry->Name);
				out.Sampler = sampler((*texture)->Settings);
				out.IsTemporary = copy.Is == CompressedTextures::State::Making;
			}
			else
				Complain(id, texture.GetError());
			if (out.Texture)
				out.Place = *TakePlace(out.Texture);
		}
		found = m_TexturesOnCard.emplace(key, std::move(out)).first;
	}
	if (!found->second.Texture)
	{
		hasFailed = true;
		return Shaders::NoTexture;
	}
	return found->second.Place | found->second.Sampler << 24;
}

std::optional<uint32_t> RenderAssets::TakePlace(nvrhi::ITexture* texture)
{
	if (m_FreePlaces.empty() && m_NextPlace >= Shaders::MostTextures)
		return {};
	uint32_t place = m_NextPlace;
	if (m_FreePlaces.empty())
		m_NextPlace++;
	else
	{
		place = m_FreePlaces.back();
		m_FreePlaces.pop_back();
	}
	m_Device->writeDescriptorTable(m_Table, nvrhi::BindingSetItem::Texture_SRV(place, texture));
	return place;
}

uint32_t RenderAssets::AddPlainMaterial(uint32_t like, uint32_t color, uint32_t metalRough, uint32_t emission)
{
	Shaders::MaterialData data = m_MaterialData[like];
	data.Color = vec4(1);
	data.Metalness = data.Roughness = 1;
	data.Emission = vec3(1);
	data.ColorTexture = color;
	data.MetalRoughTexture = metalRough;
	data.EmissionTexture = emission;
	data.NormalTexture = data.OcclusionTexture = Shaders::NoTexture;
	data.Detail = Shaders::DetailIsNone;
	m_MaterialData.push_back(data);
	m_MaterialsChanged = true;
	return static_cast<uint32_t>(m_MaterialData.size()) - 1;
}

uint32_t RenderAssets::AddMaterial(const Material& material)
{
	Shaders::MaterialData data{};
	data.Color = material.Color;
	data.Emission = material.Emission * material.EmissionStrength;
	data.CutoutLevel = material.AlphaCutoff;
	data.Metalness = material.Metallic;
	data.Roughness = material.Roughness;
	data.NormalStrength = material.NormalStrength;
	data.OcclusionStrength = material.OcclusionStrength;
	const float turn = glm::radians(material.Rotation);
	data.UvTurn = vec4(std::cos(turn) * material.Tiling.x, std::sin(turn) * material.Tiling.y,
		-std::sin(turn) * material.Tiling.x, std::cos(turn) * material.Tiling.y);
	data.UvOffset = material.Offset;
	bool hasFailed = false;
	data.ColorTexture = GetTexture(material.ColorTexture, TextureUse::Color, hasFailed);
	data.MetalRoughTexture = GetTexture(material.MetalRoughTexture, TextureUse::Data, hasFailed);
	data.NormalTexture = GetTexture(material.NormalTexture, TextureUse::Normal, hasFailed);
	data.OcclusionTexture = GetTexture(material.OcclusionTexture, TextureUse::Data, hasFailed);
	data.EmissionTexture = GetTexture(material.EmissionTexture, TextureUse::Color, hasFailed);
	data.DetailTexture = data.DetailMask = Shaders::NoTexture;
	const bool isLayer = material.Detail != MaterialDetail::None && material.DetailTexture;
	if (isLayer || material.Shader) // Its nodes may read them.
	{
		data.Detail = isLayer ? static_cast<uint32_t>(material.Detail) : Shaders::DetailIsNone;
		data.DetailTexture = GetTexture(material.DetailTexture, TextureUse::Color, hasFailed);
		// If it cannot be read there is no layer: shaders do not ask for the texture.
		if (data.DetailTexture == Shaders::NoTexture)
			data.Detail = Shaders::DetailIsNone;
		data.DetailMask = GetTexture(material.DetailMask, TextureUse::Data, hasFailed);
		data.DetailStrength = material.DetailStrength;
		data.DetailTiling = material.DetailTiling;
	}
	data.Flags = (material.Mode == MaterialMode::Cutout ? Shaders::MaterialIsCutout : 0u) |
				 (material.Mode == MaterialMode::Transparent ? Shaders::MaterialIsTransparent : 0u) |
				 (material.IsUnlit ? Shaders::MaterialIsUnlit : 0u) |
				 (material.OcclusionOnSecondUv ? Shaders::MaterialUsesSecondUv : 0u) |
				 (material.DetailOnSecondUv ? Shaders::DetailOnSecondUv : 0u) |
				 (isLayer && material.DetailUsesVertexAlpha ? Shaders::DetailUsesVertexAlpha : 0u) |
				 (hasFailed ? Shaders::MaterialIsMissing : 0u);
	m_MaterialData.push_back(data);
	m_MaterialsChanged = true;
	return static_cast<uint32_t>(m_MaterialData.size()) - 1;
}

MaterialOnCard RenderAssets::AddWithShader(const Material& material)
{
	const GraphShaders::Answer shader = m_Shaders.Get(material.Shader,
		[this](AssetId image, TextureUse use, bool& hasFailed) { return GetTexture(image, use, hasFailed); });
	Material used = material;
	if (shader.Shader) // What it says in place of these would load them for nothing.
	{
		const std::pair<MaterialTexture, AssetId*> textures[] = {{MaterialTexture::Color, &used.ColorTexture},
			{MaterialTexture::MetalRough, &used.MetalRoughTexture}, {MaterialTexture::Normal, &used.NormalTexture},
			{MaterialTexture::Occlusion, &used.OcclusionTexture}, {MaterialTexture::Emission, &used.EmissionTexture},
			{MaterialTexture::Detail, &used.DetailTexture}, {MaterialTexture::DetailMask, &used.DetailMask}};
		static_assert(std::size(textures) == static_cast<size_t>(MaterialTexture::Count));
		for (const auto& [which, texture] : textures)
			if (!(shader.Shader->MaterialTextures >> static_cast<uint32_t>(which) & 1))
				*texture = AssetId();
		used.Detail = MaterialDetail::None;
	}
	const MaterialOnCard out{AddMaterial(used), material.Mode, material.IsTwoSided, shader.Shader};
	if (!shader.Problem.empty())
		Complain(material.Shader, {shader.Problem});
	if (!shader.Problem.empty() || shader.HasFailedImage)
		m_MaterialData.back().Flags |= Shaders::MaterialIsMissing;
	return out;
}

MaterialOnCard RenderAssets::GetMaterial(AssetId id)
{
	static const AssetId defaultId = PartId(s_BuiltInFile, Material::s_AssetKind, "Default");
	if (!id)
		id = defaultId;
	if (const auto found = m_MaterialsOnCard.find(id); found != m_MaterialsOnCard.end())
		return found->second;
	const AssetEntry* entry = m_Source->Find(id);
	if (entry && entry->Kind == ShaderGraph::s_AssetKind)
	{
		Material plain;
		plain.Shader = id;
		return m_MaterialsOnCard[id] = AddWithShader(plain);
	}
	const Result<std::shared_ptr<const Material>> material = m_Source->Load<Material>(id);
	MaterialOnCard out;
	if (material && (*material)->Shader)
		out = AddWithShader(**material);
	else if (material)
		out = {AddMaterial(**material), (*material)->Mode, (*material)->IsTwoSided};
	else
	{
		Complain(id, material.GetError());
		out.Index = AddMaterial(Material());
		m_MaterialData.back().Flags = Shaders::MaterialIsMissing;
	}
	m_MaterialsOnCard[id] = out;
	return out;
}

uint32_t RenderAssets::GetPlainMaterial(AssetId id)
{
	if (const auto found = m_PlainMaterials.find(id); found != m_PlainMaterials.end())
		return found->second;
	const AssetEntry* entry = m_Source->Find(id);
	if (entry && entry->Kind == ShaderGraph::s_AssetKind)
		return m_PlainMaterials[id] = AddMaterial(Material());
	const Result<std::shared_ptr<const Material>> material =
		entry ? m_Source->Load<Material>(id) : Result<std::shared_ptr<const Material>>(Error{});
	if (material && (*material)->Shader)
		return m_PlainMaterials[id] = AddMaterial(**material);
	// Remembered here as well, or its file would be read for each picture only to see that it has no shader.
	return m_PlainMaterials[id] = GetMaterial(id).Index;
}

const SheetOnCard& RenderAssets::GetSheet(AssetId id)
{
	if (const auto found = m_Sheets.find(id); found != m_Sheets.end())
		return found->second;
	SheetOnCard& out = m_Sheets[id];
	// Held on to while GetTexture asks for it as well, so that the file is read only once.
	const Result<std::shared_ptr<const Texture>> loaded = id ? m_Source->Load<Texture>(id) : Error{};
	bool hasFailed = false;
	const uint32_t place = GetTexture(id, TextureUse::Sprite, hasFailed);
	if (!id || hasFailed || !loaded)
	{
		out.IsPlain = true;
		out.FirstFrame = id ? s_MissingFrame : 0;
		out.Frames.emplace_back();
		return out;
	}
	const Texture& texture = **loaded;
	const SpriteSheet& sheet = texture.Settings.Sheet;
	const uvec2 size = texture.Size();
	out.FirstFrame = static_cast<uint32_t>(m_FrameData.size());
	out.Frames = ShapesOf(texture);
	out.PixelsPerMeter = sheet.PixelsPerMeter;
	std::ranges::copy_if(sheet.Clips, std::back_inserter(out.MovingTiles), &SpriteClip::MovesTiles);
	const auto& uploaded = m_TexturesOnCard.at({id, TextureUse::Sprite}).Texture->getDesc();
	const uint32_t flags = (uploaded.mipLevels - 1) |
						   (texture.Settings.Filter == TextureFilter::Pixelated ? Shaders::FrameIsPixelated : 0u);
	for (size_t i = 0; i < out.Frames.size(); i++)
	{
		const std::optional<SpriteFrame> frame = sheet.FrameAt(static_cast<int>(i), size);
		if (!frame)
		{
			m_FrameData.push_back(m_FrameData[s_MissingFrame]);
			continue;
		}
		m_FrameData.push_back({PackPixels(frame->At), PackPixels(frame->Size),
			uvec2(
				PackPixels(vec2(frame->Border.x, frame->Border.y)), PackPixels(vec2(frame->Border.z, frame->Border.w))),
			place & 0xffffff, PackPixels(vec2(size)), flags, PackPixels(vec2(uploaded.width, uploaded.height))});
	}
	m_FramesChanged = true;
	return out;
}

RenderAssets::FrameOnCard RenderAssets::GetFrame(AssetId id, const SheetOnCard& sheet, int number)
{
	if (sheet.IsPlain)
		return {sheet.FirstFrame, sheet.Frames[0]};
	const Result<void> good = CheckFrame(sheet.Frames, number, m_Source->Find(id)->Name);
	if (!good)
		Complain(id, good.GetError());
	return {good ? sheet.FirstFrame + static_cast<uint32_t>(number) : s_MissingFrame, ShownShape(sheet.Frames, number)};
}

std::optional<uint32_t> RenderAssets::GetMovingFrame(uint64_t who, const Image& pixels, uint64_t number)
{
	const uvec2 size(pixels.Width, pixels.Height);
	if (size.x == 0 || size.y == 0 || std::max(size.x, size.y) > 16384 ||
		pixels.Pixels.size() != size_t(size.x) * size.y * 4)
		return {};
	MovingOnCard& moving = m_Moving[who];
	moving.LastUse = m_Uses;
	const bool isNew = moving.Size != size;
	if (isNew)
	{
		if (moving.Texture)
		{
			m_Device->waitForIdle();
			FreePlace(moving.Place);
		}
		nvrhi::TextureDesc desc;
		desc.setDebugName("Moving picture").enableAutomaticStateTracking(nvrhi::ResourceStates::ShaderResource);
		desc.setWidth(size.x).setHeight(size.y).setFormat(nvrhi::Format::SRGBA8_UNORM);
		moving.Texture = m_Device->createTexture(desc);
		const std::optional<uint32_t> place = TakePlace(moving.Texture);
		if (!place)
		{
			m_Moving.erase(who);
			return {};
		}
		moving.Place = *place;
		moving.Size = size;
	}
	if (isNew || moving.Number != number)
	{
		bool isOpaque = true;
		for (size_t i = 3; i < pixels.Pixels.size() && isOpaque; i += 4)
			isOpaque = pixels.Pixels[i] == 255;
		Image multiplied;
		if (!isOpaque)
			MultiplyOpacity(multiplied = pixels);
		m_Commands->writeTexture(
			moving.Texture, 0, 0, (isOpaque ? pixels : multiplied).Pixels.data(), size_t(size.x) * 4);
		moving.Number = number;
	}
	if (isNew || moving.Generation != m_Generation)
	{
		moving.Frame = static_cast<uint32_t>(m_FrameData.size());
		moving.Generation = m_Generation;
		m_FrameData.push_back({0, PackPixels(vec2(size)), uvec2(0), moving.Place, PackPixels(vec2(size)), 0,
			PackPixels(vec2(size))}); // It has no mips.
		m_FramesChanged = true;
	}
	return moving.Frame;
}

SkyPicture RenderAssets::GetSkyPicture(AssetId id)
{
	if (!id)
		return {};
	if (const auto found = m_SkyPictures.find(id); found != m_SkyPictures.end())
		return found->second.first;
	SkyPicture out;
	const Result<std::shared_ptr<const Texture>> texture = m_Source->Load<Texture>(id);
	const AssetEntry* entry = m_Source->Find(id);
	if (texture)
		out.Picture = Upload(**texture, TextureUse::Color, entry->Name);
	else
	{
		Complain(id, texture.GetError());
		out.IsMissing = true;
	}
	m_SkyPictures[id] = {out, entry ? entry->Version : 0};
	return out;
}

SkyPicture RenderAssets::GetSkyPicture(const std::shared_ptr<const Texture>& own)
{
	if (m_OwnSky.first != own)
		m_OwnSky = {own, {Upload(*own, TextureUse::Color, "Surroundings"), false}};
	return m_OwnSky.second;
}

} // namespace Engine
