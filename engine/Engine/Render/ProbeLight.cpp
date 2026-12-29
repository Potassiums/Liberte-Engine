#include "Engine/Render/ProbeLight.h"

#include "Engine/Core/Hash.h"
#include "Engine/Render/CloudPainter.h"

#include <algorithm>
#include <cmath>

#include "Shaders/ProbeFileAddMain.h"
#include "Shaders/ProbeFileLightMain.h"
#include "Shaders/ProbeFilePackMain.h"
#include "Shaders/ProbeFileSightMain.h"
#include "Shaders/ProbeTracePlaceMain.h"
#include "Shaders/ProbeTraceResolveMain.h"
#include "Shaders/ProbeTraceSeeMain.h"
#include "Shaders/ProbeTraceTraceMain.h"

namespace Engine
{

using nvrhi::BindingSetItem;
using nvrhi::ResourceStates;

static_assert(sizeof(Shaders::ProbeVolume) == 128 && sizeof(Shaders::ProbePush) == 64);

// Light takes eight rounds to be new everywhere, and more for what bounces more than once.
static constexpr double s_RoundsPerSecond = 120;
// After a change, until nobody can see a difference any more, even in a closed room where all is white: there light
// bounces some eighty times until only a fiftieth of it is left.
static constexpr uint32_t s_RoundsToSettle = 384;
static constexpr uint32_t s_RoundsAveraged = 40;
static constexpr uint32_t s_RoundsFromNothing = 128 + s_RoundsAveraged;
static constexpr uint32_t s_RoundsInOnePicture = 4;     // At most, however slowly pictures follow each other.
static constexpr uint32_t s_ProbesInOnePicture = 16384; // The same, of all rounds together.
static constexpr uint32_t s_ProbesAtOnce = 131072;      // The same, for light that is computed from nothing.
static constexpr uint32_t s_SetsInFile = 16;            // Of all rounds, each with other rays: the noise is a quarter.
static constexpr size_t s_LooksInOnePicture = 4096;

Result<void> ProbePasses::Create(nvrhi::IDevice* device, nvrhi::IBindingLayout* textures, bool hasRays)
{
	for (const Result<void>& created : {
			 Add.Create(device, {"AddMain", s_ProbeFileAddMain}),
			 Pack.Create(device, {"PackMain", s_ProbeFilePackMain}),
			 UnpackLight.Create(device, {"LightMain", s_ProbeFileLightMain}),
			 UnpackSight.Create(device, {"SightMain", s_ProbeFileSightMain}),
		 })
		if (!created)
			return created;
	if (!hasRays)
		return {};
	for (const Result<void>& created : {
			 Place.Create(device, {"PlaceMain", s_ProbeTracePlaceMain}, textures),
			 See.Create(device, {"SeeMain", s_ProbeTraceSeeMain}),
			 Trace.Create(device, {"TraceMain", s_ProbeTraceTraceMain}, textures),
			 Resolve.Create(device, {"ResolveMain", s_ProbeTraceResolveMain}),
		 })
		if (!created)
			return created;
	return {};
}

ProbeLight::ProbeLight(nvrhi::IDevice* device)
	: m_Device(device),
	  m_Smooth(device->createSampler(nvrhi::SamplerDesc().setAllAddressModes(nvrhi::SamplerAddressMode::Clamp)))
{
}

std::vector<ProbeVolumeSource> ThoseThatFit(std::vector<ProbeVolumeSource> sources)
{
	std::ranges::stable_sort(sources, {}, [](const ProbeVolumeSource& source)
		{ return source.Grid.Spacing.x * source.Grid.Spacing.y * source.Grid.Spacing.z; });
	uint32_t probes = 0;
	size_t fitting = 0;
	for (; fitting < sources.size() && fitting < Shaders::MostProbeVolumes; fitting++)
	{
		probes += sources[fitting].Grid.Probes();
		if (probes > s_MostProbes)
			break;
	}
	sources.resize(fitting);
	return sources;
}

// Whether they are other ones than before, so that nothing that is known of the light fits any longer.
bool ProbeLight::TakeVolumes(std::span<const ProbeVolumeSource> sources)
{
	std::vector<Volume> volumes;
	uint32_t probes = 0;
	for (const ProbeVolumeSource& source : sources)
	{
		volumes.push_back({source, probes});
		probes += source.Grid.Probes();
	}
	bool areOthers = volumes.size() != m_Volumes.size();
	for (size_t i = 0; i < volumes.size() && !areOthers; i++)
		areOthers = volumes[i].Source.Id != m_Volumes[i].Source.Id ||
					volumes[i].Source.Grid.Count != m_Volumes[i].Source.Grid.Count ||
					volumes[i].Source.Baked != m_Volumes[i].Source.Baked;
	if (!areOthers)
		for (size_t i = 0; i < volumes.size(); i++)
			if (volumes[i].Source.Grid != m_Volumes[i].Source.Grid && !volumes[i].Source.Baked)
				for (uint32_t probe = 0; probe < volumes[i].Source.Grid.Probes(); probe++)
				{
					m_LooksLeft += m_HasToLook[volumes[i].First + probe] ? 0 : 1;
					m_HasToLook[volumes[i].First + probe] = true;
				}
	m_Volumes = std::move(volumes);
	m_ProbeCount = probes;
	return areOthers;
}

void ProbeLight::Allocate(uint32_t probes)
{
	if (probes <= m_Capacity)
		return;
	m_Capacity = std::max(probes, std::min(m_Capacity * 2, s_MostProbes));
	const auto buffer = [&](const char* name, uint32_t stride, uint64_t count)
	{
		return m_Device->createBuffer(nvrhi::BufferDesc()
				.setDebugName(name)
				.setByteSize(count * stride)
				.setStructStride(stride)
				.setCanHaveUAVs(true)
				.enableAutomaticStateTracking(ResourceStates::ShaderResource));
	};
	m_Places = buffer("ProbePlaces", sizeof(vec4), m_Capacity);
	m_Slots = buffer("ProbeSlots", sizeof(uvec2),
		uint64_t(m_Capacity) * Shaders::ProbeSlots * Shaders::ProbeTexels * Shaders::ProbeTexels);
	const auto rows = [](uint32_t count, uint32_t inRow) { return (count + inRow - 1) / inRow; };
	m_Light = m_Device->createTexture(nvrhi::TextureDesc()
			.setDebugName("ProbeLight")
			.setWidth(Shaders::ProbeTilesAcross * Shaders::ProbeTexels)
			.setHeight(rows(m_Capacity, Shaders::ProbeTilesAcross) * Shaders::ProbeTexels)
			.setFormat(nvrhi::Format::RGBA32_FLOAT)
			.setIsUAV(true)
			.enableAutomaticStateTracking(ResourceStates::ShaderResource));
	m_Sight = m_Device->createTexture(nvrhi::TextureDesc()
			.setDebugName("ProbeSight")
			.setDimension(nvrhi::TextureDimension::Texture3D)
			.setWidth(Shaders::SightsAcross * Shaders::SightSize)
			.setHeight(std::min(rows(m_Capacity, Shaders::SightsAcross), Shaders::SightsDown) * Shaders::SightSize)
			.setDepth(rows(m_Capacity, Shaders::SightsAcross * Shaders::SightsDown) * Shaders::SightSize)
			.setFormat(nvrhi::Format::R8_UNORM)
			.setIsUAV(true)
			.enableAutomaticStateTracking(ResourceStates::ShaderResource));
}

void ProbeLight::MarkNear(std::span<const Bounds> boxes)
{
	for (const Volume& volume : m_Volumes)
		for (const Bounds& box : boxes)
		{
			if (volume.Source.Baked)
				break;
			const ProbeRange range = ProbesNear(volume.Source.Grid, box);
			const uvec3 count = volume.Source.Grid.Count;
			for (uint32_t z = range.First.z; z < range.End.z; z++)
				for (uint32_t y = range.First.y; y < range.End.y; y++)
					for (uint32_t x = range.First.x; x < range.End.x; x++)
					{
						const size_t probe = volume.First + (size_t(z) * count.y + y) * count.x + x;
						m_LooksLeft += m_HasToLook[probe] ? 0 : 1;
						m_HasToLook[probe] = true;
					}
		}
}

void ProbeLight::Look(nvrhi::ICommandList* commands, ProbePasses& passes, const RayScene& rays, size_t most)
{
	if (m_LooksLeft == 0)
		return;
	std::vector<uint32_t> list;
	for (uint32_t seen = 0; seen < m_ProbeCount && list.size() < most; seen++)
	{
		if (m_NextLook >= m_ProbeCount)
		{
			m_NextLook = 0;
			m_HaveAllLooked = true;
		}
		if (m_HasToLook[m_NextLook])
		{
			list.push_back(m_NextLook);
			m_HasToLook[m_NextLook] = false;
		}
		m_NextLook++;
	}
	m_LooksLeft -= list.size();
	m_HaveAllLooked |= m_LooksLeft == 0 || m_NextLook >= m_ProbeCount;
	m_LookList.Write(m_Device, commands, list.data(), list.size());
	const auto pushed = BindingSetItem::PushConstants(0, sizeof(m_Push));
	const auto structure = BindingSetItem::RayTracingAccelStruct(3, rays.Structure());
	const auto surfaces = BindingSetItem::StructuredBuffer_SRV(4, rays.Surfaces());
	const auto volumes = BindingSetItem::StructuredBuffer_SRV(8, m_VolumeData.Get());
	const auto listed = BindingSetItem::StructuredBuffer_SRV(12, m_LookList.Get());
	const auto count = static_cast<uint32_t>(list.size());
	m_Push.FirstListed = 0;
	nvrhi::BindingSetDesc place;
	place.addItem(pushed).addItem(structure).addItem(surfaces).addItem(volumes).addItem(listed);
	place.addItem(BindingSetItem::StructuredBuffer_UAV(3, m_Places));
	for (const BindingSetItem& item : m_MaterialItems)
		place.addItem(item);
	passes.Place.Run(commands, m_PlaceSet.Get(passes.Place, place), m_Push, count);
	passes.See.Run(commands,
		m_SeeSet.Get(passes.See, nvrhi::BindingSetDesc()
									 .addItem(pushed)
									 .addItem(structure)
									 .addItem(surfaces)
									 .addItem(volumes)
									 .addItem(BindingSetItem::StructuredBuffer_SRV(9, m_Places))
									 .addItem(listed)
									 .addItem(BindingSetItem::Texture_UAV(2, m_Sight))),
		m_Push, 27, count);
	m_RaysSent += uint64_t(count) * Shaders::SightSize * Shaders::SightSize * Shaders::SightSize;
}

void ProbeLight::Trace(nvrhi::ICommandList* commands, ProbePasses& passes, Range probes, uint32_t slot)
{
	m_Push.FirstListed = probes.First;
	m_Push.Slot = slot;
	passes.Trace.Run(commands, m_TraceSet.Get(passes.Trace, m_TraceResources), m_Push, probes.Count);
	m_RaysSent += uint64_t(probes.Count) * Shaders::ProbeRays;
}

void ProbeLight::Resolve(
	nvrhi::ICommandList* commands, ProbePasses& passes, Range probes, uint32_t first, uint32_t count)
{
	m_Push.FirstListed = probes.First;
	m_Push.Slot = first;
	m_Push.Slots = count;
	passes.Resolve.Run(commands,
		m_ResolveSet.Get(passes.Resolve, nvrhi::BindingSetDesc()
											 .addItem(BindingSetItem::PushConstants(0, sizeof(m_Push)))
											 .addItem(BindingSetItem::StructuredBuffer_SRV(12, m_LiveProbes.Get()))
											 .addItem(BindingSetItem::StructuredBuffer_UAV(0, m_Slots))
											 .addItem(BindingSetItem::Texture_UAV(1, m_Light))),
		m_Push, probes.Count);
}

// From nothing. First each round sees only what the last one found, so that light gets around corners quickly; then
// more and more of them count together, which takes out the noise.
void ProbeLight::Settle(nvrhi::ICommandList* commands, ProbePasses& passes, uint32_t all, uint32_t budget)
{
	const Range probes{0, m_LiveCount};
	const uint32_t quick = all > s_RoundsAveraged ? all - s_RoundsAveraged : 0;
	if (m_Settled == 0)
		Resolve(commands, passes, probes, 0, 0);
	for (uint32_t left = RoundsFor(budget); left > 0 && m_Settled < all; left--)
	{
		const uint32_t slot = m_Settled % Shaders::ProbeSlots;
		Trace(commands, passes, probes, slot);
		if (m_Settled < quick)
			Resolve(commands, passes, probes, slot, 1);
		else
			Resolve(commands, passes, probes, 0, std::min(m_Settled + 1, uint32_t(Shaders::ProbeSlots)));
		m_Settled++;
	}
	m_Slot = m_Settled % Shaders::ProbeSlots;
	m_Next = 0;
	m_RoundsOwed = 0;
}

float ProbeBake::Share() const
{
	if (Result)
		return 1;
	const float looked = Probes == 0 ? 0.0f : static_cast<float>(Looked) / static_cast<float>(Probes);
	return 0.1f * looked + 0.9f * static_cast<float>(Rounds) /
							   static_cast<float>(s_RoundsFromNothing + s_SetsInFile * Shaders::ProbeSlots);
}

// First until nothing changes any more, as for a picture. Then the rounds go on with other rays, and the average of all
// these is what the file gets.
void ProbeLight::Bake(nvrhi::ICommandList* commands, ProbePasses& passes, const RayScene& rays, ProbeBake& bake)
{
	const auto volume = std::ranges::find(m_Volumes, bake.Volume, [](const Volume& one) { return one.Source.Id; });
	const uint32_t probes = volume->Source.Grid.Probes();
	if (!bake.Sums)
	{
		m_HasToLook.assign(m_ProbeCount, false);
		for (const Volume& one : m_Volumes)
			for (uint32_t i = 0; i < one.Source.Grid.Probes() && !one.Source.Baked; i++)
				m_HasToLook[one.First + i] = true;
		m_LooksLeft = m_LiveCount;
		m_Settled = 0;
		bake.Probes = m_LiveCount;
		bake.Count = volume->Source.Grid.Count;
		bake.Spacing = volume->Source.Grid.Spacing;
		const auto buffer = [&](const char* name, uint32_t stride, uint64_t count)
		{
			return m_Device->createBuffer(nvrhi::BufferDesc()
					.setDebugName(name)
					.setByteSize(count * stride)
					.setStructStride(stride)
					.setCanHaveUAVs(true)
					.enableAutomaticStateTracking(ResourceStates::UnorderedAccess));
		};
		bake.Sums = buffer("ProbeSums", sizeof(vec4), uint64_t(probes) * Shaders::ProbeTexels * Shaders::ProbeTexels);
		bake.Words = buffer("ProbeWordsOut", sizeof(uint32_t), uint64_t(probes) * Shaders::ProbeWords);
		commands->clearBufferUInt(bake.Sums, 0);
	}
	if (m_LooksLeft > 0)
	{
		Look(commands, passes, rays, s_LooksInOnePicture);
		bake.Looked = bake.Probes - static_cast<uint32_t>(m_LooksLeft);
		return;
	}
	if (bake.Rounds < s_RoundsFromNothing)
	{
		Settle(commands, passes, s_RoundsFromNothing, bake.Budget);
		bake.Rounds = m_Settled;
		return;
	}
	const Shaders::ProbeFilePush push{volume->First, s_SetsInFile};
	const Range all{0, m_LiveCount};
	const uint32_t end = s_RoundsFromNothing + s_SetsInFile * Shaders::ProbeSlots;
	for (uint32_t left = RoundsFor(bake.Budget); left > 0 && bake.Rounds < end; left--)
	{
		const uint32_t round = bake.Rounds - s_RoundsFromNothing;
		const uint32_t slot = round % Shaders::ProbeSlots, set = round / Shaders::ProbeSlots;
		m_Push.RayOffset = (set + 1) * Shaders::ProbeSlots * Shaders::ProbeRays;
		Trace(commands, passes, all, slot);
		Resolve(commands, passes, all, 0, Shaders::ProbeSlots);
		m_Push.RayOffset = 0;
		if (slot + 1 == Shaders::ProbeSlots)
			passes.Add.Run(commands,
				passes.Add.Bind(nvrhi::BindingSetDesc()
						.addItem(BindingSetItem::PushConstants(0, sizeof(push)))
						.addItem(BindingSetItem::Texture_SRV(10, m_Light))
						.addItem(BindingSetItem::StructuredBuffer_UAV(4, bake.Sums))),
				push, probes);
		bake.Rounds++;
	}
	if (bake.Rounds < end)
		return;
	passes.Pack.Run(commands,
		passes.Pack.Bind(nvrhi::BindingSetDesc()
				.addItem(BindingSetItem::PushConstants(0, sizeof(push)))
				.addItem(BindingSetItem::StructuredBuffer_SRV(9, m_Places))
				.addItem(BindingSetItem::Texture_SRV(11, m_Sight))
				.addItem(BindingSetItem::StructuredBuffer_UAV(0, bake.Words))
				.addItem(BindingSetItem::StructuredBuffer_UAV(4, bake.Sums))),
		push, probes, (Shaders::ProbeWords + 63) / 64);
	const uint64_t bytes = bake.Words->getDesc().byteSize;
	bake.Result = m_Device->createBuffer(nvrhi::BufferDesc()
			.setDebugName("ProbeWordsRead")
			.setByteSize(bytes)
			.setCpuAccess(nvrhi::CpuAccessMode::Read)
			.enableAutomaticStateTracking(ResourceStates::CopyDest));
	commands->copyBuffer(bake.Result, 0, bake.Words, 0, bytes);
}

// What was baked, into the same textures as what is computed.
void ProbeLight::Unpack(nvrhi::ICommandList* commands, ProbePasses& passes)
{
	for (const Volume& volume : m_Volumes)
	{
		if (!volume.Source.Baked)
			continue;
		const std::vector<uint32_t>& words = volume.Source.Baked->Words;
		m_Words.Write(m_Device, commands, words.data(), words.size());
		const Shaders::ProbeFilePush push{volume.First, 0};
		const uint32_t probes = volume.Source.Grid.Probes();
		const auto resources = [&]
		{
			return nvrhi::BindingSetDesc()
				.addItem(BindingSetItem::PushConstants(0, sizeof(push)))
				.addItem(BindingSetItem::StructuredBuffer_SRV(13, m_Words.Get()));
		};
		passes.UnpackLight.Run(commands,
			passes.UnpackLight.Bind(resources()
					.addItem(BindingSetItem::Texture_UAV(1, m_Light))
					.addItem(BindingSetItem::StructuredBuffer_UAV(3, m_Places))),
			push, probes);
		passes.UnpackSight.Run(commands,
			passes.UnpackSight.Bind(resources().addItem(BindingSetItem::Texture_UAV(2, m_Sight))), push, 27, probes);
	}
}

void ProbeLight::Update(nvrhi::ICommandList* commands, ProbePasses& passes, const RayScene* rays,
	std::span<const ProbeVolumeSource> sources, const ProbeSurroundings& around, float seconds, PassTimer& timer,
	ProbeBake* bake)
{
	m_RaysSent = 0;
	const bool areOthers = TakeVolumes(sources);
	if (bake && std::ranges::none_of(m_Volumes, [&](const Volume& one) { return one.Source.Id == bake->Volume; }))
		bake->HasNoRoom = true;
	if (m_Volumes.empty() || (bake && bake->HasNoRoom))
		return;
	if (areOthers)
	{
		Allocate(m_ProbeCount);
		std::vector<uint32_t> live;
		m_HasToLook.assign(m_ProbeCount, false);
		for (const Volume& volume : m_Volumes)
			for (uint32_t i = 0; i < volume.Source.Grid.Probes() && !volume.Source.Baked; i++)
			{
				live.push_back(volume.First + i);
				m_HasToLook[live.back()] = true;
			}
		m_LiveCount = static_cast<uint32_t>(live.size());
		m_LooksLeft = m_LiveCount;
		if (m_LiveCount > 0)
			m_LiveProbes.Write(m_Device, commands, live.data(), live.size());
		// Until they have looked around nobody asks them: their places say that they are of no use.
		commands->clearBufferUInt(m_Places, 0);
		Unpack(commands, passes);
		m_IsNew = true;
		m_HasBegun = m_HaveAllLooked = false;
		m_NextLook = 0;
		m_Settled = 0;
	}
	if (rays)
		MarkNear(rays->Changes());

	std::vector<Shaders::ProbeVolume> data;
	for (const Volume& volume : m_Volumes)
	{
		const ProbeGrid& grid = volume.Source.Grid;
		const mat4 rows = glm::transpose(grid.GridFromWorld());
		// From both sides at most as far as the middle.
		const vec2 fade = glm::min(
			volume.Source.Fade / vec2(grid.Spacing.x, grid.Spacing.z), vec2(grid.Count.x, grid.Count.z) * 0.5f);
		data.push_back({rows[0], rows[1], rows[2], vec3(grid.WorldFromBox[0]), volume.Source.Intensity,
			vec3(grid.WorldFromBox[1]), volume.First, vec3(grid.WorldFromBox[2]), fade.x, grid.Spacing, fade.y,
			grid.Count, volume.Source.GroundWidth});
	}
	m_VolumeData.Write(m_Device, commands, data.data(), data.size());
	if (m_LiveCount == 0 || !rays)
	{
		m_RoundsLeft = 0;
		return;
	}

	uint64_t hash = HashBytes(std::as_bytes(around.Lights), around.SkyHash);
	const float sky[] = {around.SkyLight, around.SkyTurnX.x, around.SkyTurnX.z, around.SkyTurnZ.x, around.SkyTurnZ.z};
	hash = HashBytes(std::as_bytes(std::span(sky)), hash ^ rays->Version() * 0x9e3779b97f4a7c15u);
	for (Shaders::ProbeVolume& volume : data)
	{
		volume.Intensity = volume.FadeX = volume.FadeZ = 0; // These only count where the light is looked at.
		hash = HashBytes(std::as_bytes(std::span(&volume, 1)), hash);
	}
	if (hash != m_Hash || around.HaveAssetsChanged)
	{
		m_IsExact = false;
		m_HasBegun = false;
		m_RoundsLeft = s_RoundsToSettle;
	}
	m_Hash = hash;
	if (m_LooksLeft > 0)
		m_RoundsLeft = s_RoundsToSettle;
	const bool isExactWanted = !std::isfinite(seconds);
	if (!m_IsNew && !bake && (isExactWanted ? m_IsExact : m_RoundsLeft == 0))
		return;

	// --- what the passes are given ---

	std::vector<Shaders::LightData> lights(around.Lights.begin(), around.Lights.end());
	if (lights.empty())
		lights.emplace_back(); // An empty buffer cannot be bound.
	m_Lights.Write(m_Device, commands, lights.data(), lights.size());
	m_MaterialItems = {BindingSetItem::StructuredBuffer_SRV(2, around.Materials)};
	for (uint32_t i = 0; i < Shaders::SamplerCount; i++)
		m_MaterialItems.push_back(BindingSetItem::Sampler(0, (*around.Samplers)[i]).setArrayElement(i));
	m_TraceResources = {};
	m_TraceResources.addItem(BindingSetItem::PushConstants(0, sizeof(m_Push)))
		.addItem(BindingSetItem::RayTracingAccelStruct(3, rays->Structure()))
		.addItem(BindingSetItem::StructuredBuffer_SRV(4, rays->Surfaces()))
		.addItem(BindingSetItem::StructuredBuffer_SRV(5, m_Lights.Get()))
		.addItem(BindingSetItem::Texture_SRV(6, around.SkyPicture))
		.addItem(BindingSetItem::Texture_SRV(7, around.SkyDiffuse))
		.addItem(BindingSetItem::StructuredBuffer_SRV(8, m_VolumeData.Get()))
		.addItem(BindingSetItem::StructuredBuffer_SRV(9, m_Places))
		.addItem(BindingSetItem::Texture_SRV(10, m_Light))
		.addItem(BindingSetItem::Texture_SRV(11, m_Sight))
		.addItem(BindingSetItem::StructuredBuffer_SRV(12, m_LiveProbes.Get()))
		.addItem(BindingSetItem::StructuredBuffer_SRV(13, rays->Layers()))
		.addItem(BindingSetItem::Sampler(18, m_Smooth))
		.addItem(BindingSetItem::Sampler(19, around.Clouds->Wrap()))
		.addItem(BindingSetItem::StructuredBuffer_UAV(0, m_Slots));
	around.Clouds->AddShadow(m_TraceResources, 1, 20, 21);
	for (const BindingSetItem& item : m_MaterialItems)
		m_TraceResources.addItem(item);
	passes.Place.UseTextures(around.Textures);
	passes.Trace.UseTextures(around.Textures);
	m_Push.SunCount = around.SunCount;
	m_Push.LightCount = static_cast<uint32_t>(around.Lights.size());
	m_Push.VolumeCount = Volumes();
	m_Push.SkyLight = around.SkyLight;
	m_Push.SkyTurnX = around.SkyTurnX;
	m_Push.SkyTurnZ = around.SkyTurnZ;
	// In which a pixel is about as large as what one of 512 rays stands for.
	const auto width = static_cast<float>(around.SkyPicture->getDesc().width);
	m_Push.SkyMip = std::max(0.5f * std::log2(6 * width * width / (Shaders::ProbeSlots * Shaders::ProbeRays)), 0.0f);

	// --- the rays ---

	if (bake)
	{
		if (around.HaveAssetsChanged) // An average of what it was and what it is would be neither.
			*bake = {.Volume = bake->Volume, .Budget = bake->Budget};
		timer.Begin(commands, "ProbeRays");
		Bake(commands, passes, *rays, *bake);
		timer.End(commands);
		m_IsNew = false;
		m_IsExact = false;
		return;
	}
	if (isExactWanted && !m_HasBegun)
		m_Settled = 0;
	m_HasBegun = isExactWanted;
	const bool isFromNothing = m_IsNew || isExactWanted;
	timer.Begin(commands, "ProbeSight");
	Look(commands, passes, *rays, isFromNothing ? s_LooksInOnePicture * 2 : s_LooksInOnePicture);
	timer.End(commands);
	if (isExactWanted ? m_LooksLeft > 0 : !m_HaveAllLooked) // The next picture goes on.
	{
		m_RoundsLeft = s_RoundsToSettle;
		return;
	}
	timer.Begin(commands, "ProbeRays");
	if (isFromNothing)
	{
		// In a game all slots have to be filled at least, and from then on the light gets better while one looks at it.
		const uint32_t rounds =
			isExactWanted ? s_RoundsFromNothing
						  : std::clamp(RoundsFor(s_ProbesAtOnce), uint32_t(Shaders::ProbeSlots), s_RoundsFromNothing);
		Settle(commands, passes, rounds, s_ProbesAtOnce);
		m_IsNew &= m_Settled < rounds;
		m_IsExact = m_Settled == s_RoundsFromNothing && (isExactWanted || areOthers);
		m_RoundsLeft = m_IsExact ? 0 : s_RoundsToSettle;
	}
	else
	{
		m_RoundsOwed = std::min(m_RoundsOwed + double(seconds) * s_RoundsPerSecond, double(s_RoundsInOnePicture));
		uint32_t budget = s_ProbesInOnePicture;
		while (m_RoundsOwed >= 1 && budget > 0 && m_RoundsLeft > 0)
		{
			const Range some{m_Next, std::min(m_LiveCount - m_Next, budget)};
			Trace(commands, passes, some, m_Slot);
			Resolve(commands, passes, some, 0, Shaders::ProbeSlots);
			budget -= some.Count;
			m_Next += some.Count;
			if (m_Next < m_LiveCount)
				continue;
			m_Next = 0;
			m_Slot = (m_Slot + 1) % Shaders::ProbeSlots;
			m_RoundsOwed -= 1;
			m_RoundsLeft--;
		}
	}
	timer.End(commands);
}

} // namespace Engine
