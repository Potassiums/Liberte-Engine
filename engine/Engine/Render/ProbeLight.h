#pragma once
// The probes of one world on the graphics card: what each of them sees, and the light that comes to it.
// docs/GLOBAL_ILLUMINATION.md tells how all of it works together.
#include "Engine/Core/Id.h"
#include "Engine/Render/BakedLight.h"
#include "Engine/Render/Passes.h"
#include "Engine/Render/ProbeGrid.h"
#include "Engine/Render/RayScene.h"
#include "Engine/Render/Shaders/ProbeTypes.hlsli"

#include <algorithm>
#include <memory>
#include <span>
#include <vector>

namespace Engine
{

inline constexpr uint32_t s_MostProbes = 32768; // Of all boxes together.

class CloudPainter;

struct ProbeVolumeSource
{
	EntityId Id;
	ProbeGrid Grid;
	float Intensity = 1;
	vec2 Fade{0.0f};                         // Along x and z, in metres inside of the sides of the grid.
	float GroundWidth = 0;                   // So wide the triangles are that rays know of a ground in it, in metres.
	std::shared_ptr<const BakedLight> Baked; // Null: its light is computed here.
};
// Of these as many as can be shown at once, those with the finest cells first: where several are, they have the say.
std::vector<ProbeVolumeSource> ThoseThatFit(std::vector<ProbeVolumeSource> sources);

struct ProbePasses // The same for all worlds.
{
	ComputePass Place, See, Trace, Resolve; // None of these where the card cannot trace rays.
	ComputePass Add, Pack, UnpackLight, UnpackSight;
	Result<void> Create(nvrhi::IDevice* device, nvrhi::IBindingLayout* textures, bool hasRays);
};

// Light that is computed for a file, with more rays than for a picture, and a little with each one so that nobody waits
// for it. LightBaker makes one and hands it on with each of its pictures.
struct ProbeBake
{
	EntityId Volume;
	uint32_t Budget = 8192; // So many probes send their rays with one picture.
	// What was done so far.
	uint32_t Looked = 0, Rounds = 0, Probes = 0;
	uvec3 Count{0};
	vec3 Spacing{1.0f};
	nvrhi::BufferHandle Sums, Words;
	nvrhi::BufferHandle Result; // To be read once the card is done with the picture that made it. Null: not yet.
	bool HasNoRoom = false;     // The box is one more than there may be.

	float Share() const; // 0 to 1.
};

struct ProbeSurroundings // All that light depends on, apart from what rays meet.
{
	std::span<const Shaders::LightData> Lights; // First the suns. FirstShadow is 0 if it throws shadows.
	uint32_t SunCount = 0;
	nvrhi::ITexture* SkyPicture = nullptr;
	nvrhi::ITexture* SkyDiffuse = nullptr;
	uint64_t SkyHash = 0;
	const CloudPainter* Clouds = nullptr; // Their shadows.
	float SkyLight = 1;
	vec3 SkyTurnX{1, 0, 0}, SkyTurnZ{0, 0, 1};
	nvrhi::IBuffer* Materials = nullptr;
	const std::vector<nvrhi::SamplerHandle>* Samplers = nullptr;
	nvrhi::IDescriptorTable* Textures = nullptr;
	bool HaveAssetsChanged = false;
};

class ProbeLight
{
public:
	explicit ProbeLight(nvrhi::IDevice* device);

	// `rays`: null where the card cannot trace any. `seconds` since the last time. Infinite: the light is computed from
	// the beginning until nothing changes any more, so that the same scene always gives the same; if that takes too
	// long for one picture, IsSettled is false and the next one goes on.
	void Update(nvrhi::ICommandList* commands, ProbePasses& passes, const RayScene* rays,
		std::span<const ProbeVolumeSource> sources, const ProbeSurroundings& around, float seconds, PassTimer& timer,
		ProbeBake* bake = nullptr);

	uint32_t Volumes() const { return static_cast<uint32_t>(m_Volumes.size()); }
	uint32_t Probes() const { return m_ProbeCount; }
	bool IsSettled() const { return m_RoundsLeft == 0; } // Nothing changes until the scene does.
	uint64_t RaysSent() const { return m_RaysSent; }     // With the last update, without those toward lamps.

	nvrhi::IBuffer* VolumeData() const { return m_VolumeData.Get(); }
	nvrhi::IBuffer* Places() const { return m_Places; }
	nvrhi::ITexture* Light() const { return m_Light; }
	nvrhi::ITexture* Sight() const { return m_Sight; }

private:
	struct Volume
	{
		ProbeVolumeSource Source;
		uint32_t First = 0;
	};
	struct Range // In the list of probes.
	{
		uint32_t First = 0, Count = 0;
	};

	bool TakeVolumes(std::span<const ProbeVolumeSource> sources);
	void Allocate(uint32_t probes);
	void MarkNear(std::span<const Bounds> boxes);
	void Look(nvrhi::ICommandList* commands, ProbePasses& passes, const RayScene& rays, size_t most);
	void Trace(nvrhi::ICommandList* commands, ProbePasses& passes, Range probes, uint32_t slot);
	void Resolve(nvrhi::ICommandList* commands, ProbePasses& passes, Range probes, uint32_t first, uint32_t count);
	// The next rounds of `all`, until `budget` probes have sent their rays.
	void Settle(nvrhi::ICommandList* commands, ProbePasses& passes, uint32_t all, uint32_t budget);
	void Bake(nvrhi::ICommandList* commands, ProbePasses& passes, const RayScene& rays, ProbeBake& bake);
	void Unpack(nvrhi::ICommandList* commands, ProbePasses& passes);
	uint32_t RoundsFor(uint32_t budget) const { return std::max(budget / std::max(m_LiveCount, 1u), 1u); }

	nvrhi::IDevice* m_Device;
	std::vector<Volume> m_Volumes; // The finest first.
	uint32_t m_ProbeCount = 0, m_Capacity = 0;
	uint32_t m_LiveCount = 0; // Of them, those that are not baked.
	GrowingBuffer m_VolumeData{"ProbeVolumes", sizeof(Shaders::ProbeVolume)};
	GrowingBuffer m_Lights{"ProbeLights", sizeof(Shaders::LightData)};
	GrowingBuffer m_LiveProbes{"Probes", sizeof(uint32_t)}, m_LookList{"ProbesThatLook", sizeof(uint32_t)};
	GrowingBuffer m_Words{"ProbeWords", sizeof(uint32_t)};
	nvrhi::BufferHandle m_Places, m_Slots;
	nvrhi::TextureHandle m_Light, m_Sight;
	nvrhi::SamplerHandle m_Smooth;
	CachedBindings m_PlaceSet, m_SeeSet, m_TraceSet, m_ResolveSet;
	nvrhi::BindingSetDesc m_TraceResources;
	std::vector<nvrhi::BindingSetItem> m_MaterialItems; // What it takes to read materials.
	Shaders::ProbePush m_Push{};

	std::vector<bool> m_HasToLook; // Something near these probes has changed.
	size_t m_LooksLeft = 0;
	uint32_t m_NextLook = 0; // The probe to begin with, so that each has its turn while much is moving.
	bool m_HaveAllLooked = false;
	uint64_t m_Hash = 0;     // Of all that light depends on.
	bool m_IsNew = true;     // The light is being computed from nothing, because nothing was known.
	bool m_IsExact = false;  // It was computed from nothing, and nothing has changed since.
	bool m_HasBegun = false; // That is being done, because it is wanted.
	uint32_t m_Settled = 0;  // So many rounds of it were.
	uint32_t m_RoundsLeft = 0;
	double m_RoundsOwed = 0;
	uint32_t m_Slot = 0;
	uint32_t m_Next = 0; // Which probe is the next of a round that takes more than one picture.
	uint64_t m_RaysSent = 0;
};

} // namespace Engine
