#pragma once
// Meshes, materials and textures on the graphics card. They get there when something that is drawn needs them, and
// again when their file changed. What cannot be loaded is said once in the log and drawn so that nobody overlooks it:
// checkered in magenta.
#include "Engine/Assets/AssetDatabase.h"
#include "Engine/Assets/Material.h"
#include "Engine/Assets/Mesh.h"
#include "Engine/Assets/Texture.h"
#include "Engine/Core/Shared.h"
#include "Engine/Modelling/EditMesh.h"
#include "Engine/Render/BakedLight.h"
#include "Engine/Render/CompressedTexture.h"
#include "Engine/Render/GraphShaders.h"
#include "Engine/Render/Mips.h"
#include "Engine/Render/Passes.h"
#include "Engine/Render/Shaders/SharedTypes.hlsli"
#include "Engine/Render/SpriteShape.h"

#include <optional>
#include <unordered_map>
#include <unordered_set>

namespace Engine
{

inline constexpr uint32_t s_VertexAttributesSize = 36; // All of a vertex but its position.

struct MeshOnCard
{
	uint32_t Number = 0; // For sorting: the same in every run.
	uint32_t Version = 0;
	nvrhi::BufferHandle Positions, Attributes, Indices;
	std::vector<MeshPart> Parts;
	std::vector<float> EdgeGaps; // How narrow each part's triangles are, on average. A view of lines asks for it.
	Bounds Box;
	uint32_t VertexCount = 0;
	nvrhi::BufferHandle Weights; // Null: it is bound to no joints.
	std::vector<SkinJoint> SkinJoints;
};

struct MaterialOnCard
{
	uint32_t Index = 0; // In the buffer of materials.
	MaterialMode Mode = MaterialMode::Opaque;
	bool IsTwoSided = false;
	const GraphOnCard* Shader = nullptr; // Null: it has none, or none that can be drawn with yet.
};

struct SheetOnCard // A texture as sprites and tiles use it.
{
	uint32_t FirstFrame = 0; // In the buffer of frames.
	std::vector<FrameShape> Frames;
	float PixelsPerMeter = 1;
	bool IsPlain = false;                // There is no texture: every frame is the same, a white square.
	std::vector<SpriteClip> MovingTiles; // Those that are played wherever their first frame is a tile.
};

struct SkyPicture
{
	nvrhi::TextureHandle Picture; // Null: there is none.
	bool IsMissing = false;       // One is asked for, but cannot be loaded.
};

class RenderAssets
{
public:
	RenderAssets(nvrhi::IDevice* device, AssetDatabase& assets);
	bool IsQuiet = false; // Then nothing is written to the log.
	// Meshes, materials and textures are asked for there from now on.
	void TakeFrom(AssetView& source) { m_Source = &source; }
	AssetView& Source() { return *m_Source; }
	void TakeTexturesFrom(CompressedTextures& copies) { m_Copies = &copies; }
	uint64_t TextureBytes() const;

	// Between these two anything may be asked for; `commands` takes it to the card. Returns whether assets have changed
	// since the last time: what was remembered of a mesh may be of one that is gone.
	bool Begin(nvrhi::ICommandList* commands);
	void End();
	// Another number each time that Begin found changes: nothing that was got before holds any longer.
	uint64_t Generation() const { return m_Generation; }
	// Another number when something has changed that things may look like: a mesh, a texture, a material or a shader.
	uint64_t LookVersion() const { return m_LookVersion; }

	const MeshOnCard& GetMesh(AssetId id);
	const MeshOnCard& GetMesh(const Shared<EditMesh>& mesh); // Until it is gone or another was put in its place.
	// No id: the engine's grey one. That of a shader: a material that has it and is plain otherwise.
	MaterialOnCard GetMaterial(AssetId id);
	// The same without the shader that it may have, for what is drawn with one of its own. Its index.
	uint32_t GetPlainMaterial(AssetId id);
	// Where it is, as SampleTexture in Scene.hlsli takes it.
	uint32_t GetTexture(AssetId id, TextureUse use, bool& hasFailed);
	SkyPicture GetSkyPicture(AssetId id);
	SkyPicture GetSkyPicture(const std::shared_ptr<const Texture>& own); // One that is no asset.
	const SheetOnCard& GetSheet(AssetId id);                             // No id: a plain one.
	// Only if somebody has asked for it already. Several threads may ask at once.
	const SheetOnCard* FindSheet(AssetId id) const
	{
		const auto found = m_Sheets.find(id);
		return found == m_Sheets.end() ? nullptr : &found->second;
	}
	std::shared_ptr<const BakedLight> GetBakedLight(AssetId id); // Null: it cannot be loaded.
	// Which of the frames in the buffer it is, and its shape. If the sheet has none of this number, that is said once
	// and it is the one that nobody overlooks.
	struct FrameOnCard
	{
		uint32_t Index = 0;
		FrameShape Shape;
	};
	FrameOnCard GetFrame(AssetId id, const SheetOnCard& sheet, int number);
	// Pixels that are others all the time, for which `who` keeps a texture and a frame in the buffer. They go to the
	// card when their number is another one. Nothing: they are not as many as they should be, or the table is full.
	std::optional<uint32_t> GetMovingFrame(uint64_t who, const Image& pixels, uint64_t number);

	// Room in the table for a texture that somebody else keeps, and which nothing may drop while it is looked at there.
	// Nothing: the table is full.
	std::optional<uint32_t> TakePlace(nvrhi::ITexture* texture);
	void FreePlace(uint32_t place) { m_FreePlaces.push_back(place); }
	// One more in the buffer, between Begin and End: as another one, but with these textures alone.
	uint32_t AddPlainMaterial(uint32_t like, uint32_t color, uint32_t metalRough, uint32_t emission);

	GraphShaders& Shaders() { return m_Shaders; }
	const GraphShaders& Shaders() const { return m_Shaders; }
	nvrhi::IBuffer* Materials() const { return m_Materials.Get(); }
	nvrhi::IBuffer* Frames() const { return m_Frames.Get(); }
	nvrhi::IBindingLayout* TextureLayout() const { return m_TextureLayout; }
	nvrhi::IDescriptorTable* Textures() const { return m_Table; }
	const std::vector<nvrhi::SamplerHandle>& Samplers() const { return m_Samplers; }

private:
	struct HashKey
	{
		size_t operator()(const TextureCopy& key) const { return key.Id.Value * 4 + static_cast<size_t>(key.Use); }
	};
	struct TextureOnCard
	{
		nvrhi::TextureHandle Texture;
		uint32_t Place = 0; // In the table.
		uint32_t Sampler = 0;
		uint32_t Version = 0;
		bool IsTemporary = false;
	};

	struct MovingOnCard
	{
		nvrhi::TextureHandle Texture;
		uvec2 Size{0};
		uint32_t Place = 0;
		uint32_t Frame = 0;
		uint64_t Generation = 0; // In which it got that frame.
		uint64_t Number = 0;     // Of the pixels that are there.
		uint64_t LastUse = 0;
	};

	void Complain(AssetId id, const Error& error);
	void DropMoving(); // Those that nobody has asked for lately.
	void DropWhatChanged();
	void SwapTextures();
	nvrhi::TextureHandle Upload(const CompressedTexture& texture, const std::string& name);
	MeshOnCard Upload(const Mesh& mesh);
	nvrhi::TextureHandle Upload(const Texture& texture, TextureUse use, const std::string& name);
	uint32_t AddMaterial(const Material& material);
	MaterialOnCard AddWithShader(const Material& material);

	nvrhi::IDevice* m_Device;
	AssetView* m_Source;
	bool m_HasRays; // The card can trace them, through these meshes too.
	nvrhi::ICommandList* m_Commands = nullptr;
	uint64_t m_Revision = 0;
	uint64_t m_Generation = 0;
	uint64_t m_LookVersion = 0, m_LookHash = 0;

	std::unordered_map<AssetId, MeshOnCard> m_Meshes;
	struct EditedOnCard
	{
		std::weak_ptr<const EditMesh> Source;
		MeshOnCard Mesh;
	};
	std::unordered_map<const EditMesh*, EditedOnCard> m_EditedMeshes;
	uint32_t m_MeshCount = 0;
	CompressedTextures* m_Copies = nullptr;
	uint64_t m_CopyRevision = 0;
	std::unordered_map<TextureCopy, TextureOnCard, HashKey> m_TexturesOnCard;
	std::unordered_map<AssetId, MaterialOnCard> m_MaterialsOnCard;
	std::unordered_map<AssetId, uint32_t> m_PlainMaterials;                     // As they are without a shader.
	std::unordered_map<AssetId, std::pair<SkyPicture, uint32_t>> m_SkyPictures; // With their versions.
	std::pair<std::shared_ptr<const Texture>, SkyPicture> m_OwnSky;             // The last one.
	std::vector<Shaders::MaterialData> m_MaterialData;
	GrowingBuffer m_Materials{"Materials", sizeof(Shaders::MaterialData)};
	bool m_MaterialsChanged = false;
	GraphShaders m_Shaders;
	std::unordered_map<AssetId, SheetOnCard> m_Sheets;
	std::unordered_map<uint64_t, MovingOnCard> m_Moving;
	uint64_t m_Uses = 0; // How often it was begun.
	std::unordered_map<AssetId, std::pair<std::shared_ptr<const BakedLight>, uint32_t>> m_BakedLights;
	std::vector<Shaders::FrameData> m_FrameData;
	GrowingBuffer m_Frames{"Frames", sizeof(Shaders::FrameData)};
	bool m_FramesChanged = false;
	std::unordered_set<AssetId> m_Complained;

	nvrhi::BindingLayoutHandle m_TextureLayout;
	nvrhi::DescriptorTableHandle m_Table;
	std::vector<uint32_t> m_FreePlaces;
	uint32_t m_NextPlace = 0;
	std::vector<nvrhi::SamplerHandle> m_Samplers;
};

} // namespace Engine
