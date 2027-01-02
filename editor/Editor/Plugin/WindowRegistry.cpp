#include "Editor/Plugin/WindowRegistry.h"

#include "Engine/Animation/Animation.h"
#include "Engine/Animation/AnimationGraph.h"
#include "Engine/Animation/Skeleton.h"
#include "Engine/Assets/Material.h"
#include "Engine/Assets/Mesh.h"
#include "Engine/Assets/Model.h"
#include "Engine/Assets/Texture.h"
#include "Engine/Audio/Sound.h"
#include "Engine/Core/Log.h"
#include "Engine/Interface/Font.h"
#include "Engine/Particles/ParticleEffect.h"
#include "Engine/Render/BakedLight.h"
#include "Engine/Script/Script.h"
#include "Engine/ShaderGraph/ShaderGraph.h"
#include "Engine/Terrain/Ground.h"
#include "Engine/World/PrefabAsset.h"

#include <algorithm>
#include <format>

namespace Engine::Editor
{

namespace
{

struct OwnKind // Of asset, that the engine itself brings.
{
	std::string_view Name;
	bool HasThumbnail = false;
	bool HasDetails = true; // Of the usual sort, with room below for more.
};
constexpr OwnKind s_OwnKinds[] = {
	{Animation::s_AssetKind},
	{AnimationGraph::s_AssetKind},
	{BakedLight::s_AssetKind},
	{Font::s_AssetKind, true},
	{Ground::s_AssetKind, true},
	{Material::s_AssetKind, true},
	{Mesh::s_AssetKind, true},
	{Model::s_AssetKind, true},
	{ParticleEffect::s_AssetKind, false, false},
	{Prefab::s_AssetKind, true, false},
	{Script::s_AssetKind, false, false},
	{ShaderGraph::s_AssetKind, true},
	{Skeleton::s_AssetKind},
	{Sound::s_AssetKind},
	{Texture::s_AssetKind, true},
};
const OwnKind* FindOwnKind(std::string_view kind) // Null: it is none of them.
{
	const auto found = std::ranges::find(s_OwnKinds, kind, &OwnKind::Name);
	return found == std::end(s_OwnKinds) ? nullptr : &*found;
}

// The others are "<plugin>/<Kind>". Whether there is such a one cannot be known: another plugin may bring it later.
Result<void> CheckKind(std::string_view kind)
{
	const size_t slash = kind.find('/');
	if (FindOwnKind(kind) || (slash != std::string_view::npos && slash > 0 && IsGoodName(kind.substr(slash + 1))))
		return {};
	return Error{
		std::format("there is no asset kind '{}'. Those from plugins have names such as <plugin>/<Kind>", kind)};
}

// `what`: "panel".
template <class T>
Result<T> Begin(const std::vector<T>& all, const char* what, std::string_view owner, std::string_view id,
	std::string_view label, uint64_t number)
{
	T part;
	part.Id = std::format("{}/{}", owner, id);
	part.Label = std::string(label);
	part.Owner = std::string(owner);
	part.Number = number;
	if (!IsGoodName(id))
		return Error{
			std::format("'{}' is not a valid name for a {}: use letters and digits, starting with a letter", id, what)};
	if (label.empty())
		return Error{std::format("the {} {} needs a Label", what, part.Id)};
	if (std::ranges::find(all, part.Id, &T::Id) != all.end())
		return Error{std::format("there is already a {} '{}'", what, part.Id)};
	return part;
}

// Two plugins that do not know of each other may both want the same thing. That is no reason to do without all of the
// second one, so the first keeps it. One that says the same twice has made a mistake, whoever else came before.
template <class T>
bool HasOwn(const std::vector<T>& all, std::string_view owner, std::string T::* what, std::string_view name)
{
	return std::ranges::any_of(all, [&](const T& one) { return one.Owner == owner && one.*what == name; });
}

} // namespace

Result<void> WindowRegistry::AddPage(std::string_view owner, const PageText& text)
{
	Result<PluginPage> page = Begin(m_Pages, "page", owner, text.Id, text.Label, ++m_LastNumber);
	if (!page)
		return page.GetError();
	if (const Result<void> good = text.Opens.empty() ? Result<void>() : CheckKind(text.Opens); !good)
		return Error{std::format("the page {} cannot open these assets: {}", page->Id, good.GetError().Message)};
	if (FindOwnKind(text.Opens))
		return Error{std::format(
			"the page {} cannot open '{}', which belongs to the engine. Pages can only open asset kinds from plugins",
			page->Id, text.Opens)};
	if (!text.Opens.empty() && HasOwn(m_Pages, owner, &PluginPage::Opens, text.Opens))
		return Error{
			std::format("the page {} cannot open '{}': another page of {} already does", page->Id, text.Opens, owner)};
	if (const PluginPage* const other = PageFor(text.Opens))
		Log::Warning("Plugin",
			"a double click on a '{}' opens the page {} instead of {}, because it was registered first", text.Opens,
			other->Id, page->Id);
	page->Note = std::string(text.Note);
	page->Icon = text.Icon;
	page->Opens = std::string(text.Opens);
	m_Pages.push_back(page.Take());
	return {};
}

Result<void> WindowRegistry::AddPanel(std::string_view owner, const PanelText& text, std::function<EditorHost&()> host,
	std::function<Result<void>(PanelView&)> draw, std::function<Result<void>(AssetId)> open,
	std::function<Result<bool>(const AssetEntry&)> canOpen)
{
	Result<PluginPanel> panel = Begin(m_Panels, "panel", owner, text.Id, text.Label, ++m_LastNumber);
	if (!panel)
		return panel.GetError();
	if (!text.Page.empty())
	{
		panel->Page = std::format("{}/{}", owner, text.Page);
		if (std::ranges::find(m_Pages, panel->Page, &PluginPage::Id) == m_Pages.end())
			return Error{std::format("the panel {} belongs to the page '{}', which does not exist. Add the page first",
				panel->Id, text.Page)};
	}
	panel->Note = std::string(text.Note);
	panel->Icon = text.Icon;
	panel->Host = std::move(host);
	panel->Draw = std::move(draw);
	panel->Open = std::move(open);
	panel->CanOpen = std::move(canOpen);
	m_Panels.push_back(panel.Take());
	return {};
}

Result<void> WindowRegistry::AddViewportPart(std::string_view owner, const ViewportPartText& text,
	std::function<EditorHost&()> host, std::function<Result<void>(ViewportView&)> draw)
{
	Result<PluginViewportPart> part =
		Begin(m_ViewportParts, "viewport part", owner, text.Id, text.Label, ++m_LastNumber);
	if (!part)
		return part.GetError();
	part->Note = std::string(text.Note);
	part->Icon = text.Icon;
	part->Host = std::move(host);
	part->Draw = std::move(draw);
	m_ViewportParts.push_back(part.Take());
	return {};
}

Result<void> WindowRegistry::AddDetailsPart(std::string_view owner, const DetailsPartText& text,
	std::function<EditorHost&()> host, std::function<Result<void>(PanelView&, const DetailsSubject&)> draw)
{
	Result<PluginDetailsPart> part = Begin(m_DetailsParts, "Details part", owner, text.Id, text.Id, ++m_LastNumber);
	if (!part)
		return part.GetError();
	if (text.Component.empty() == text.AssetKind.empty())
		return Error{std::format("the Details part {} needs either a Component or an AssetKind", part->Id)};
	if (const Result<void> good = text.AssetKind.empty() ? Result<void>() : CheckKind(text.AssetKind); !good)
		return Error{std::format("the Details part {} would never be shown: {}", part->Id, good.GetError().Message)};
	if (const OwnKind* own = FindOwnKind(text.AssetKind); own && !own->HasDetails)
		return Error{std::format(
			"the Details part {} would never be shown: Details has its own view for a {}", part->Id, own->Name)};
	part->Component = std::string(text.Component);
	part->AssetKind = std::string(text.AssetKind);
	part->Host = std::move(host);
	part->Draw = std::move(draw);
	m_DetailsParts.push_back(part.Take());
	return {};
}

Result<void> WindowRegistry::AddThumbnail(
	std::string_view owner, std::string_view kind, std::function<Result<Image>(const void*, uint32_t)> paint)
{
	if (const Result<void> good = CheckKind(kind); !good)
		return good;
	if (const OwnKind* own = FindOwnKind(kind); own && own->HasThumbnail)
		return Error{std::format("the engine itself makes the thumbnails of '{}' assets", kind)};
	if (HasOwn(m_Thumbnails, owner, &PluginThumbnail::Kind, kind))
		return Error{std::format("this plugin already makes the thumbnails of '{}' assets", kind)};
	if (const PluginThumbnail* const other = ThumbnailFor(kind))
		Log::Warning("Plugin",
			"the thumbnails of '{}' assets are made by {} instead of {}, because it was registered first", kind,
			other->Owner, owner);
	m_Thumbnails.push_back(
		{.Kind = std::string(kind), .Owner = std::string(owner), .Number = ++m_LastNumber, .Paint = std::move(paint)});
	return {};
}

Result<void> WindowRegistry::AddIcon(std::string_view owner, std::string_view name, ViewIcon icon)
{
	const size_t slash = name.find('/');
	if (slash == 0 || slash == std::string_view::npos || !IsGoodName(name.substr(slash + 1)))
		return Error{std::format("'{}' cannot have an icon from a plugin: only components and asset kinds from "
								 "plugins can, by their full names, such as '{}/Name'",
			name, owner)};
	if (HasOwn(m_Icons, owner, &PluginIcon::Name, name))
		return Error{std::format("this plugin already gives an icon to '{}'", name)};
	if (const auto other = std::ranges::find(m_Icons, name, &PluginIcon::Name); other != m_Icons.end())
		Log::Warning("Plugin", "'{}' has the icon from {} instead of the one from {}, because it was registered first",
			name, other->Owner, owner);
	m_Icons.push_back({std::string(name), std::string(owner), icon});
	return {};
}

void WindowRegistry::RemoveOwner(std::string_view owner)
{
	const auto remove = [&](auto& all) { std::erase_if(all, [&](const auto& one) { return one.Owner == owner; }); };
	remove(m_Pages);
	remove(m_Panels);
	remove(m_ViewportParts);
	remove(m_DetailsParts);
	remove(m_Thumbnails);
	remove(m_Icons);
}

const PluginPage* WindowRegistry::FindPage(std::string_view id) const
{
	const auto found = std::ranges::find(m_Pages, id, &PluginPage::Id);
	return found != m_Pages.end() && std::ranges::find(m_Panels, id, &PluginPanel::Page) != m_Panels.end() ? &*found
																										   : nullptr;
}

const PluginPage* WindowRegistry::PageFor(std::string_view assetKind) const
{
	for (const PluginPage& page : m_Pages)
		if (!assetKind.empty() && page.Opens == assetKind && FindPage(page.Id))
			return &page;
	return nullptr;
}

const PluginThumbnail* WindowRegistry::ThumbnailFor(std::string_view assetKind) const
{
	const auto found = std::ranges::find(m_Thumbnails, assetKind, &PluginThumbnail::Kind);
	return found == m_Thumbnails.end() ? nullptr : &*found;
}

bool WindowRegistry::HasOwnThumbnail(std::string_view assetKind)
{
	const OwnKind* own = FindOwnKind(assetKind);
	return own && own->HasThumbnail;
}

ViewIcon WindowRegistry::IconFor(std::string_view name) const
{
	const auto found = std::ranges::find(m_Icons, name, &PluginIcon::Name);
	return found == m_Icons.end() ? ViewIcon::None : found->Icon;
}

} // namespace Engine::Editor
