#pragma once
// What plugins add to the editor's window: pages, panels, viewport parts, Details parts, thumbnails of assets
// and icons. The window looks here in every picture for what there is, so nobody has to tell it that a plugin came or
// went.
#include "Editor/PluginApi/DetailsPart.h"
#include "Editor/PluginApi/PanelView.h"
#include "Editor/PluginApi/ViewportView.h"
#include "Engine/Core/Result.h"

namespace Engine::Editor
{

struct PluginPart // What all of them have.
{
	std::string Id; // "<plugin>/<Panel>"
	std::string Label;
	std::string Note;
	std::string Owner; // The plugin's id.
	ViewIcon Icon = ViewIcon::Panel;
	uint64_t Number = 0; // Another one each time it is added, also when its plugin is only loaded anew.
	std::function<EditorHost&()> Host;
};

struct PluginPage : PluginPart
{
	std::string Opens; // A kind of asset, or empty.
};

// Everything here goes through the plugin's guard.
struct PluginPanel : PluginPart
{
	std::string Page; // The id of the page it belongs to. Empty: it lies beside Details.
	std::function<Result<void>(PanelView& view)> Draw;
	std::function<Result<void>(AssetId asset)> Open;
	std::function<Result<bool>(const AssetEntry& asset)> CanOpen; // Empty: nothing.
};

struct PluginViewportPart : PluginPart
{
	std::function<Result<void>(ViewportView& view)> Draw;
};

struct PluginDetailsPart : PluginPart
{
	std::string Component, AssetKind; // One of the two.
	std::function<Result<void>(PanelView& view, const DetailsSubject& subject)> Draw;
};

struct PluginThumbnail
{
	std::string Kind;
	std::string Owner;
	uint64_t Number = 0;
	std::function<Result<Image>(const void* asset, uint32_t side)> Paint;
};

struct PluginIcon
{
	std::string Name; // Of a component or of a kind of asset.
	std::string Owner;
	ViewIcon Icon = ViewIcon::None;
};

class WindowRegistry
{
public:
	// The ids are those from the texts, without the plugin's.
	Result<void> AddPage(std::string_view owner, const PageText& text);
	Result<void> AddPanel(std::string_view owner, const PanelText& text, std::function<EditorHost&()> host,
		std::function<Result<void>(PanelView& view)> draw, std::function<Result<void>(AssetId asset)> open = {},
		std::function<Result<bool>(const AssetEntry& asset)> canOpen = {});
	Result<void> AddViewportPart(std::string_view owner, const ViewportPartText& text,
		std::function<EditorHost&()> host, std::function<Result<void>(ViewportView& view)> draw);
	Result<void> AddDetailsPart(std::string_view owner, const DetailsPartText& text, std::function<EditorHost&()> host,
		std::function<Result<void>(PanelView& view, const DetailsSubject& subject)> draw);
	Result<void> AddThumbnail(std::string_view owner, std::string_view kind,
		std::function<Result<Image>(const void* asset, uint32_t side)> paint);
	Result<void> AddIcon(std::string_view owner, std::string_view name, ViewIcon icon);
	void RemoveOwner(std::string_view owner);

	// All as they were added.
	const std::vector<PluginPage>& Pages() const { return m_Pages; }
	const std::vector<PluginPanel>& Panels() const { return m_Panels; }
	const std::vector<PluginViewportPart>& ViewportParts() const { return m_ViewportParts; }
	const std::vector<PluginDetailsPart>& DetailsParts() const { return m_DetailsParts; }
	const std::vector<PluginThumbnail>& Thumbnails() const { return m_Thumbnails; }
	const std::vector<PluginIcon>& Icons() const { return m_Icons; }

	const PluginPage* FindPage(std::string_view id) const;       // Null: there is none, or no panel lies on it.
	const PluginPage* PageFor(std::string_view assetKind) const; // The first that opens these. Null: none does.
	const PluginThumbnail* ThumbnailFor(std::string_view assetKind) const;
	static bool HasOwnThumbnail(std::string_view assetKind); // One that the engine makes.
	ViewIcon IconFor(std::string_view name) const; // Of a component or a kind of asset. None: nobody gave it one.

private:
	std::vector<PluginPage> m_Pages;
	std::vector<PluginPanel> m_Panels;
	std::vector<PluginViewportPart> m_ViewportParts;
	std::vector<PluginDetailsPart> m_DetailsParts;
	std::vector<PluginThumbnail> m_Thumbnails;
	std::vector<PluginIcon> m_Icons;
	uint64_t m_LastNumber = 0;
};

} // namespace Engine::Editor
