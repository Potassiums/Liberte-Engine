#include "Engine/Render/DecalPainter.h"

#include <algorithm>
#include <cmath>

#include "Shaders/DecalDecalPixel.h"
#include "Shaders/DecalDecalVertex.h"

namespace Engine
{

using nvrhi::BindingLayoutItem;
using nvrhi::BindingSetItem;
using nvrhi::Format;
using nvrhi::ResourceStates;

static_assert(sizeof(Shaders::DecalData) == 80);

static constexpr float s_FadeDegrees = 15; // Before the largest angle at which a decal is seen.

bool DecalPainter::Pictures::Make(nvrhi::IDevice* device, nvrhi::ITexture* depth)
{
	if (Target)
		return true;
	const auto make = [&](const char* name, Format format)
	{
		return device->createTexture(nvrhi::TextureDesc()
				.setDebugName(name)
				.setWidth(depth->getDesc().width)
				.setHeight(depth->getDesc().height)
				.setFormat(format)
				.setIsRenderTarget(true)
				.enableAutomaticStateTracking(ResourceStates::ShaderResource));
	};
	Color = make("DecalColor", Format::SRGBA8_UNORM);
	Normals = make("DecalNormals", Format::RGBA16_FLOAT);
	Finish = make("DecalFinish", Format::RGBA8_UNORM);
	Emission = make("DecalEmission", Format::R11G11B10_FLOAT);
	if (!Color || !Normals || !Finish || !Emission)
	{
		*this = {};
		return false;
	}
	nvrhi::FramebufferDesc target;
	for (const nvrhi::TextureHandle& picture : {Color, Normals, Finish, Emission})
		target.addColorAttachment(picture);
	Target = device->createFramebuffer(target.setDepthAttachment(depth));
	return true;
}

void DecalPainter::Pictures::Clear(nvrhi::ICommandList* commands) const
{
	for (const nvrhi::TextureHandle& picture : {Color, Normals, Finish, Emission})
		commands->clearTextureFloat(picture, nvrhi::AllSubresources, nvrhi::Color(0, 0, 0, 1));
}

Result<void> DecalPainter::Create(nvrhi::IDevice* device)
{
	m_Vertex = MakeShader(device, nvrhi::ShaderType::Vertex, {"DecalVertex", s_DecalDecalVertex});
	m_Pixel = MakeShader(device, nvrhi::ShaderType::Pixel, {"DecalPixel", s_DecalDecalPixel});
	if (!m_Vertex || !m_Pixel)
		return Error{"the graphics card did not accept the shaders for decals"};
	nvrhi::BindingLayoutDesc layout;
	layout.setVisibility(nvrhi::ShaderType::AllGraphics);
	layout.addItem(BindingLayoutItem::StructuredBuffer_SRV(3))
		.addItem(BindingLayoutItem::Texture_SRV(4))
		.addItem(BindingLayoutItem::Texture_SRV(5))
		.addItem(BindingLayoutItem::StructuredBuffer_SRV(6));
	m_Layout = device->createBindingLayout(layout);
	m_None = device->createTexture(nvrhi::TextureDesc()
			.setDebugName("NoDecals")
			.setFormat(Format::RGBA8_UNORM)
			.enableAutomaticStateTracking(ResourceStates::ShaderResource));
	if (!m_Layout || !m_None)
		return Error{"the resources for decals could not be created"};
	return {};
}

void DecalPainter::Gather(const RenderScene& scene, RenderAssets& assets, std::vector<Shaders::Instance>& instances)
{
	m_Placed.clear();
	for (const RenderDecal& one : scene.Decals)
	{
		const Decal& decal = *one.Component;
		const mat4 worldFromBox = one.WorldFromLocal * glm::scale(mat4(1.0f), decal.Size);
		const float space = std::abs(glm::determinant(mat3(worldFromBox)));
		if (!(space > 0) || !std::isfinite(space) || !(decal.Opacity > 0))
			continue;
		const MaterialOnCard material = assets.GetMaterial(decal.Material);
		const mat4 rows = glm::transpose(one.WorldFromLocal), boxRows = glm::transpose(glm::inverse(worldFromBox));
		Placed& placed = m_Placed.emplace_back();
		placed.Shader = material.Shader;
		placed.SortOrder = decal.SortOrder;
		placed.Box = Transformed({vec3(-0.5f), vec3(0.5f)}, worldFromBox);
		placed.Data = {.BoxRow0 = boxRows[0],
			.BoxRow1 = boxRows[1],
			.BoxRow2 = boxRows[2],
			.Size = decal.Size,
			.Opacity = decal.Opacity,
			.FacingScale = 0,
			.FacingOffset = 1,
			.Instance = static_cast<uint32_t>(instances.size()),
			.Unused = 0};
		if (decal.MaxAngle < 180)
		{
			const float none = std::cos(glm::radians(decal.MaxAngle));
			const float all = std::cos(glm::radians(std::max(decal.MaxAngle - s_FadeDegrees, 0.0f)));
			placed.Data.FacingScale = 1 / std::max(all - none, 1e-4f);
			placed.Data.FacingOffset = -none * placed.Data.FacingScale;
		}
		instances.push_back(
			{rows[0], rows[1], rows[2], material.Index, 0, material.Shader ? material.Shader->FirstValue : 0, 0});
	}
	std::ranges::stable_sort(m_Placed, {}, &Placed::SortOrder);
}

void DecalPainter::Choose(const Frustum& frustum)
{
	m_Seen.clear();
	m_Runs.clear();
	for (const Placed& placed : m_Placed)
	{
		if (!frustum.Touches(placed.Box))
			continue;
		if (m_Runs.empty() || m_Runs.back().Shader != placed.Shader)
			m_Runs.push_back({placed.Shader, Count(), 0});
		m_Runs.back().Count++;
		m_Seen.push_back(placed.Data);
	}
}

void DecalPainter::Write(nvrhi::IDevice* device, nvrhi::ICommandList* commands)
{
	if (!m_Seen.empty())
		m_Decals.Write(device, commands, m_Seen.data(), m_Seen.size());
}

nvrhi::IBindingSet* DecalPainter::Resources(nvrhi::IDevice* device, Pictures& pictures, nvrhi::ITexture* normals,
	nvrhi::ITexture* distances, nvrhi::IBuffer* exposure) const
{
	return pictures.Set.Get(device, m_Layout,
		nvrhi::BindingSetDesc()
			.addItem(BindingSetItem::StructuredBuffer_SRV(3, m_Decals.Get()))
			.addItem(BindingSetItem::Texture_SRV(4, normals))
			.addItem(BindingSetItem::Texture_SRV(5, distances))
			.addItem(BindingSetItem::StructuredBuffer_SRV(6, exposure)));
}

void DecalPainter::AddResources(nvrhi::BindingSetDesc& lighting, const Pictures* pictures) const
{
	lighting.addItem(BindingSetItem::Texture_SRV(37, pictures ? pictures->Color : m_None))
		.addItem(BindingSetItem::Texture_SRV(38, pictures ? pictures->Normals : m_None))
		.addItem(BindingSetItem::Texture_SRV(39, pictures ? pictures->Finish : m_None))
		.addItem(BindingSetItem::Texture_SRV(40, pictures ? pictures->Emission : m_None));
}

} // namespace Engine
