#pragma once
// The clouds that somebody has put somewhere (Cloud.h), for the graphics card. Each has a few small tables, which are
// only made again when it or its light has changed, not when it is moved. CloudPainter draws them together with those
// of the sky.
#include "Engine/Render/Passes.h"
#include "Engine/Render/RenderScene.h"
#include "Engine/Render/Shaders/SharedTypes.hlsli"

#include <vector>

namespace Engine
{

class PlacedClouds
{
public:
	struct Sources // What CloudPainter has made already.
	{
		nvrhi::ITexture* Noise;
		nvrhi::ITexture* SkyShadows;
		nvrhi::ISampler* Wrap;
	};

	Result<void> Create(nvrhi::IDevice* device);
	// Those that can be seen at all. If there are too many of them, those that look largest from the eye.
	void Gather(const RenderScene& scene, vec3 eye);
	bool HasAny() const { return !m_Clouds.empty(); }
	size_t Count() const { return m_Clouds.size(); }
	// `sky`: what shines on them, and the layers of the sky, whose shadows fall on them.
	void Update(nvrhi::ICommandList* commands, const Shaders::CloudSky& sky, const Sources& sources);
	uint64_t Hash(uint64_t seed) const;                  // Another number whenever they cast other shadows.
	uint32_t TablesMade() const { return m_TablesMade; } // For the last picture.

	// Which of them are seen where in a picture. Empty: none is.
	std::vector<uvec4> TilesOf(const Shaders::FrameConstants& frame) const;
	void AddToShadow(Shaders::CloudShadow& shadow) const;
	// For Shaders/PlacedShadow.hlsli: three numbers from this one on.
	void AddShadow(nvrhi::BindingSetDesc& desc, uint32_t first) const;
	void AddShapes(nvrhi::BindingSetDesc& desc, uint32_t shapes, uint32_t others) const;
	void AddForView(nvrhi::BindingSetDesc& desc) const; // Shaders/CloudView.hlsl.

private:
	struct Placed
	{
		Shaders::PlacedCloud Data;
		mat4 WorldFromBox{1.0f};
		vec3 Middle{0.0f};
		float Reach = 0;   // From there to its farthest corner.
		size_t Number = 0; // Among all of the scene.
	};
	struct Slot // What its tables were made for.
	{
		uint64_t Shape = 0, Light = 0, Others = 0;
		bool IsTaken = false;
	};

	bool MakeTables(uint32_t slots);
	void ChooseSlots(const std::vector<uint64_t>& shapes, const std::vector<uint64_t>& lights);
	void FillCells(vec3 toLight);

	nvrhi::IDevice* m_Device = nullptr;
	ComputePass m_MakeShape, m_MakeCoarse, m_MakeLight, m_MakeOthers;
	nvrhi::SamplerHandle m_Clamp;
	nvrhi::BufferHandle m_CalmSky;
	nvrhi::TextureHandle m_Shapes, m_Coarse, m_Light, m_Others, m_None;
	CachedBindings m_ShapeSet, m_CoarseSet, m_LightSet, m_OthersSet;
	GrowingBuffer m_CloudBuffer{"PlacedClouds", sizeof(Shaders::PlacedCloud)},
		m_CellBuffer{"PlacedCells", sizeof(uvec4)};
	std::vector<Placed> m_Clouds;
	std::vector<uint32_t> m_SlotOf; // For each of them.
	std::vector<Slot> m_Slots;
	std::vector<uvec4> m_Cells;
	uint32_t m_TablesMade = 0;
	Shaders::CloudShadow m_Shadow{}; // Only what is about them.
};

} // namespace Engine
