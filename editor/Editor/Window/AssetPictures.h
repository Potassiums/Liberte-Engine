#pragma once
// Small pictures of assets, for the Content Browser and wherever one is chosen: a texture as it is, a material on a
// ball, the whole of a mesh, a model or a prefab, a font in its own letters, a terrain from above, and what plugins
// paint for the kinds that they bring. They are made
// between two pictures of the window, one after the other and only of what can be seen, and made anew when anything of
// it changes. Until then the icon is shown, or how it was before.
#include "Editor/Window/AssetPicture.h"
#include "Editor/Window/AssetShelf.h"
#include "Editor/Window/Workspace.h"
#include "Engine/Render/Passes.h"
#include "Engine/Render/SceneRenderer.h"

#include <chrono>
#include <optional>

namespace Engine::Editor::Ui
{

class AssetPictures
{
public:
	explicit AssetPictures(Workspace& workspace);

	// While the interface is made, for one that can be seen. Good for this picture of the window.
	// Details can request a material, mesh or model at a particular angle, even if too large for browsing.
	AssetPicture Find(AssetId asset, std::optional<PreviewAngles> preview = {});
	// Between two pictures of it: makes one or two of those that are not there yet or have changed.
	void Draw(nvrhi::ICommandList* commands);
	bool IsBusy() const { return m_HasMore || !m_Wishes.empty(); } // Something that is seen is not as it should be yet.

private:
	struct Use
	{
		AssetId Asset;
		uint32_t Version = 0; // 0: it is missing.
	};
	struct Entry
	{
		nvrhi::TextureHandle Texture;      // Null: there is none, or not yet.
		std::optional<PreviewAngles> View; // Only for the separate preview in Details.
		vec2 Shape{1.0f};
		bool HasGround = false;
		uint64_t Painter = 0; // Which plugin's painter made it. 0: none, the engine did.
		bool IsDone = false;  // It is what comes of these:
		std::vector<Use> Uses;
		// Of the terrains in it, which change without their assets.
		std::vector<std::pair<AssetId, std::weak_ptr<const void>>> Grounds;
		bool LacksGround = false;      // One of them is too large to be drawn for this.
		std::vector<Use> Prefabs;      // If it is one: itself and all that are in it, as they were read.
		bool IsLargePrefab = false;    // Together they are too much to be read.
		std::vector<AssetId> TooLarge; // Of what it needs. So there is no picture until somebody has read them.
		uint64_t SeenAssets = 0;       // Their revision when that was last known.
		uint64_t LastSeen = 0;
		uint64_t LastWish = 0;
		uint64_t LastPreview = 0;
		// When it may be tried again. Not by ImGui's time, which almost stands still while the window rests.
		std::chrono::steady_clock::time_point NotBefore;
	};
	struct Wish
	{
		AssetId Id;
		bool IsPreview = false;
	};
	enum class Outcome : uint8_t
	{
		Waits, // Until something is read or compiled.
		Read,  // A prefab was, which is enough for now.
		Copied,
		Drawn,
		Nothing,
		NoRoom, // On the graphics card, for a terrain. It is tried again a little later.
	};

	bool IsGameRunning() const;
	bool AreSame(const std::vector<Use>& uses) const;
	bool IsFresh(Entry& entry);
	void WatchGrounds(Entry& entry);
	void ReadPrefab(AssetId id, Entry& entry);
	bool HasAll(Entry& entry, std::vector<AssetId> assets);
	Outcome Make(AssetId id, Entry& entry, nvrhi::ICommandList* commands);
	// By a plugin. On this thread, because only here its code can be called.
	Outcome Paint(const AssetEntry& asset, const PluginThumbnail& painter, Entry& entry, nvrhi::ICommandList* commands);
	std::unique_ptr<World> Arrange(const AssetEntry& asset, const PrefabContent* prefab);
	bool Prepare();
	Outcome Show(const World& world, bool isBall, std::optional<PreviewAngles> view, nvrhi::ICommandList* commands);
	nvrhi::TextureHandle Shrink(nvrhi::ICommandList* commands, nvrhi::TextureHandle texture);
	void LetGo();

	Workspace& m_Workspace;
	AssetShelf m_Shelf;
	std::unordered_map<AssetId, Entry> m_Entries;
	AssetId m_PreviewId;
	Entry m_Preview; // One separate view for Details. Turning it leaves all the browser thumbnails alone.
	std::vector<Wish> m_Wishes;
	bool m_HasMore = false;
	std::vector<nvrhi::TextureHandle> m_Before; // What it may still show, although nothing else needs it any more.
	uint64_t m_Now = 1;                         // Which picture of the window it is.
	uint64_t m_LastLook = 0;                    // At a prefab, for which the session keeps it a while. 0: it does not.
	uint64_t m_SeenAssets = 0;

	std::unique_ptr<SceneRenderer> m_Renderer;
	bool m_IsImpossible = false; // There is not enough of the card.
	std::shared_ptr<ViewBuffers> m_Buffers;
	nvrhi::TextureHandle m_Large; // What is drawn, before it is shrunk.
	nvrhi::FramebufferHandle m_Target;
	ScreenPass m_Shrink;
	nvrhi::SamplerHandle m_Smooth;
	std::shared_ptr<const Texture> m_Room;
	SpriteRenderer m_Wall;
};

} // namespace Engine::Editor::Ui
