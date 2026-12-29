#pragma once
// Decals for the renderer: finds those that are seen and draws them into pictures of their own, out of which the solid
// surfaces under them take what they look like before light falls on them.
#include "Engine/Render/RenderAssets.h"
#include "Engine/Render/RenderScene.h"

#include <vector>

namespace Engine
{

class DecalPainter
{
public:
	struct Run // Those that follow each other with the same shader.
	{
		const GraphOnCard* Shader = nullptr; // Null: the engine's own.
		uint32_t First = 0, Count = 0;
	};
	struct Pictures // Of one view. There are none as long as its scene has no decals.
	{
		nvrhi::TextureHandle Color, Normals, Finish, Emission;
		nvrhi::FramebufferHandle Target;
		CachedBindings Set;

		// Of the size of this one, which hides decals. False: the card has no room for them.
		bool Make(nvrhi::IDevice* device, nvrhi::ITexture* depth);
		void Clear(nvrhi::ICommandList* commands) const;
	};

	Result<void> Create(nvrhi::IDevice* device);

	// Puts where they are to the other `instances`.
	void Gather(const RenderScene& scene, RenderAssets& assets, std::vector<Shaders::Instance>& instances);
	void Choose(const Frustum& frustum); // Those that will be drawn.
	void Write(nvrhi::IDevice* device, nvrhi::ICommandList* commands);

	const std::vector<Run>& Runs() const { return m_Runs; } // In the order in which they cover each other.
	uint32_t Count() const { return static_cast<uint32_t>(m_Seen.size()); }

	static constexpr uint32_t CornerCount = 36; // Of a box.
	nvrhi::IShader* VertexShader() const { return m_Vertex; }
	nvrhi::IShader* PixelShader() const { return m_Pixel; }
	nvrhi::IBindingLayout* Layout() const { return m_Layout; }
	nvrhi::IBindingSet* Resources(nvrhi::IDevice* device, Pictures& pictures, nvrhi::ITexture* normals,
		nvrhi::ITexture* distances, nvrhi::IBuffer* exposure) const;
	// What surfaces need of them. Null: there are none.
	void AddResources(nvrhi::BindingSetDesc& lighting, const Pictures* pictures) const;

private:
	struct Placed
	{
		Shaders::DecalData Data;
		const GraphOnCard* Shader = nullptr;
		Bounds Box;
		int SortOrder = 0;
	};

	nvrhi::ShaderHandle m_Vertex, m_Pixel;
	nvrhi::BindingLayoutHandle m_Layout;
	nvrhi::TextureHandle m_None;
	GrowingBuffer m_Decals{"Decals", sizeof(Shaders::DecalData)};
	std::vector<Placed> m_Placed;
	std::vector<Shaders::DecalData> m_Seen;
	std::vector<Run> m_Runs;
};

} // namespace Engine
