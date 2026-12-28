#include "Editor/Window/PrefabParts.h"

#include "Editor/Window/CreateMenu.h"
#include "Editor/Window/ItemBook.h"
#include "Editor/Window/Widgets.h"
#include "Engine/Animation/Animator.h"
#include "Engine/Core/File.h"
#include "Engine/Particles/ParticleSource.h"
#include "Engine/Physics/PhysicsComponents.h"
#include "Engine/Script/Script.h"

#include <imgui_internal.h>

#include <algorithm>
#include <format>

namespace Engine::Editor::Ui
{

namespace
{

std::string TextOf(const Json& value)
{
	if (value.IsNull())
		return "nothing";
	// A value of a script has places for each kind of thing.
	if (value.IsObject() && value.Find("Name"))
		for (const char* const place : {"Value", "Entity", "Asset"})
			if (const Json* const in = value.Find(place); in && !in->IsNull())
				return TextOf(*in);
	const std::string text = value.IsString() ? value.AsString() : WriteJson(value, JsonStyle::Compact);
	return text.size() > 80 ? text.substr(0, 77) + "..." : text;
}

std::string TextAt(const Json& change, const char* name)
{
	const Json* value = change.Find(name);
	return value && value->IsString() ? value->AsString() : "";
}

// "Point Light, Intensity", of a script "Lantern, Word", of what a graph or an effect is told "Animator, Speed", and of
// a character that falls "Ragdoll, LeftForearm".
std::string PlaceOf(const AssetDatabase& assets, const Json& change)
{
	const std::string component = TextAt(change, "Component"), field = TextAt(change, "Field");
	if (component == TypeOf<Scripts>().Name && field.starts_with("List["))
	{
		const size_t end = field.find(']');
		const std::optional<AssetId> id = AssetId::Parse(field.substr(5, end - 5));
		const AssetEntry* const script = id ? assets.Find(*id) : nullptr;
		const std::string name = script ? script->Name : "Missing script", rest = field.substr(end + 1);
		const std::string_view values = ".Values[";
		return rest.empty() ? name
			   : rest.starts_with(values)
				   ? std::format("{}, {}", name, rest.substr(values.size(), rest.size() - values.size() - 1))
				   : std::format("{}, {}", name, WordsOf(rest.substr(1)));
	}
	const std::string name = WordsOf(component);
	const std::string_view list = component == TypeOf<Animator>().Name || component == TypeOf<ParticleSource>().Name
									  ? "Parameters["
								  : component == TypeOf<Ragdoll>().Name ? "Parts["
																		: "";
	if (!list.empty() && field.starts_with(list))
		return std::format("{}, {}", name, field.substr(list.size(), field.size() - list.size() - 1));
	return field.empty() ? name : std::format("{}, {}", name, WordsOf(field));
}

std::string TextOfChange(const AssetDatabase& assets, const Json& change, const std::string& copy)
{
	const std::string kind = TextAt(change, "Kind"), name = TextAt(change, "Name");
	if (kind == "Name")
		return std::format("{} was renamed to {}", TextAt(change, "Original"), name);
	if (kind == "Deleted")
		return name.empty() ? "A deleted item that is no longer in the prefab" : std::format("{} was deleted", name);
	if (kind == "New")
		return std::format("{} was added", name);
	const std::string entity = TextAt(change, "Entity"), place = PlaceOf(assets, change),
					  whose = entity == copy ? "" : (name.empty() ? "No longer in the prefab" : name) + ": ";
	return whose + place + (kind == "Added" ? " was added" : kind == "Removed" ? " was removed" : "");
}

// What Prefab.Apply and Prefab.Revert want to know about it. Null: it is of a part that is not there.
Json Chosen(const Json& change, const std::string& copy)
{
	const std::string kind = TextAt(change, "Kind"), entity = TextAt(change, "Entity");
	if (kind == "Deleted")
		return Json::MakeObject({{"Entity", copy}, {"Part", TextAt(change, "Part")}});
	if (entity.empty())
		return {};
	Json chosen = Json::MakeObject({{"Entity", entity}});
	for (const char* const what : {"Component", "Field"})
		if (const std::string value = TextAt(change, what); !value.empty())
			chosen.Set(what, value);
	if (kind == "Name")
		chosen.Set("Field", "Name");
	return chosen;
}

constexpr const char* s_ApplyNote = "Applies it to the prefab, and so to all other instances";

} // namespace

void MakePrefab(Workspace& workspace, EntityId entity, const std::string& folder)
{
	const World& world = workspace.Edited.Scene();
	const Entity at = world.Find(entity);
	if (at == Entity::None)
		return;
	const std::string name = world.NameOf(at),
					  path = FreePath(workspace.Edited, folder, FileNameFrom(name, "Prefab") + ".prefab");
	const std::optional<Json> made =
		workspace.Run("Prefab.Create", Json::MakeObject({{"Entity", entity.ToText()}, {"Path", path}}));
	if (!made)
		return;
	std::string lost;
	for (const Json& place : made->Find("OnlyInScene")->AsArray())
		lost += (lost.empty() ? "" : ", ") + place.AsString();
	if (lost.empty())
		workspace.Say(std::format("\"{}\" is now an instance of {}", name, path));
	else
		workspace.Say(std::format("Created {}. References to items outside the prefab stay on this instance only: {}",
						  path, lost),
			LogLevel::Warning);
}

bool CanOpenPrefab(const Workspace& workspace, AssetId prefab)
{
	const AssetEntry* const entry = workspace.Edited.Assets().Find(prefab);
	return entry && !entry->Path.empty() && entry->Provider.empty() && workspace.IsEditing();
}

void OpenPrefab(Workspace& workspace, AssetId prefab)
{
	if (CanOpenPrefab(workspace, prefab))
		workspace.SceneToOpen = workspace.Edited.Assets().Find(prefab)->Path;
}

std::function<void()> PrefabMenu(Workspace& workspace)
{
	const World& world = workspace.Edited.Shown();
	const std::vector<EntityId> selected = workspace.Selected();
	const bool isPossible = workspace.IsEditing() && workspace.Edited.Project() && selected.size() == 1;
	if (!BeginMenu("Prefab", Icon::Prefab, isPossible))
		return {};
	std::function<void()> chosen;
	const auto item = [&](const char* name, Icon icon, const char* note, bool isEnabled, std::function<void()> run)
	{
		if (MenuItem(name, icon, nullptr, false, isEnabled))
			chosen = std::move(run);
		Hint(note);
	};
	const Entity entity = world.Find(selected[0]), copy = FindCopy(world, entity);
	item("Make Prefab", Icon::Plus,
		"Saves this item and everything under it as a prefab file, which you can place any number of times",
		copy == Entity::None || copy == entity, [&workspace, id = selected[0]] { MakePrefab(workspace, id); });
	if (copy != Entity::None)
	{
		const PrefabLink& link = *world.LinkOf(copy);
		const auto run = [&workspace, id = world.IdOf(copy).ToText()](const char* command)
		{ return [&workspace, id, command] { workspace.Run(command, Json::MakeObject({{"Entity", id}})); }; };
		const bool isRead = link.Content != nullptr;
		ImGui::Separator();
		item("Open Prefab", Icon::Prefab, "Opens the prefab for editing. Changes apply to all of its instances",
			CanOpenPrefab(workspace, link.Prefab),
			[&workspace, prefab = link.Prefab] { OpenPrefab(workspace, prefab); });
		item("Show in Content Browser", Icon::Browser, "", isRead,
			[&workspace, prefab = link.Prefab] { workspace.ShowAsset(prefab); });
		ImGui::Separator();
		item("Apply All", Icon::Check, "Applies all changes of this instance to the prefab", isRead,
			run("Prefab.Apply"));
		item("Revert All", Icon::Reset, "Removes all changes of this instance", isRead, run("Prefab.Revert"));
		item("Unpack", Icon::Layers, "Turns this instance into ordinary items that no longer follow the prefab", isRead,
			run("Prefab.Unpack"));
	}
	EndMenu();
	return chosen;
}

void DrawPrefab(Workspace& workspace, const AssetEntry& entry, PropertyRows& rows)
{
	const World& world = workspace.Edited.Shown();
	std::vector<EntityId> copies;
	for (const World::OutlineEntry& each : world.Outline())
		if (const PrefabLink* const link = world.LinkOf(each.At); link && link->Prefab == entry.Id)
			copies.push_back(world.IdOf(each.At));
	const ImGuiWindow* window = ImGui::GetCurrentWindow();
	const float left = window->InnerRect.Min.x + Pixels(8), right = window->InnerRect.Max.x - Pixels(8),
				gap = Pixels(6), half = std::floor((right - left - gap) / 2);
	const ImVec2 at = ImGui::GetCursorScreenPos();
	if (Button("Open", Icon::Prefab, {.IsEnabled = CanOpenPrefab(workspace, entry.Id), .IsFlat = false, .Width = half},
			"Opens the prefab for editing. Changes apply to all of its instances"))
		rows.Later([&workspace, id = entry.Id] { OpenPrefab(workspace, id); });
	ImGui::SetCursorScreenPos({left + half + gap, at.y});
	if (Button("Add to Scene", Icon::CreateNew,
			{.IsEnabled = CanPlaceAsset(workspace, entry.Id), .IsFlat = false, .Width = half}))
		workspace.AssetToPlace = entry.Id;
	float y = at.y + FieldHeight() + gap;
	ImGui::SetCursorScreenPos({left, y});
	if (Button(copies.empty() ? "No instances in this scene###copies"
							  : std::format("Select {} in this scene###copies",
									copies.size() == 1 ? "the instance" : std::format("{} instances", copies.size()))
									.c_str(),
			Icon::Select, {.IsEnabled = !copies.empty(), .IsFlat = false, .Width = right - left}))
		rows.Later([&workspace, copies] { workspace.Select(copies); });
	y += FieldHeight() + Pixels(8);
	ImGui::SetCursorScreenPos({window->InnerRect.Min.x, y});

	const Result<std::shared_ptr<const PrefabContent>> content = workspace.Edited.Prefabs().Get(entry.Id);
	if (!content)
	{
		EmptyNote(Icon::Warning, "It could not be read", content.GetError().Describe().c_str());
		return;
	}
	const World& prefab = *(*content)->Entities;
	const std::vector<World::OutlineEntry>& all = prefab.Outline();
	ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
	ImGui::BeginChild("parts", {0, 0}, 0, ImGuiWindowFlags_NoNavInputs);
	ImDrawList* list = ImGui::GetWindowDrawList();
	const float height = RowHeight(), glyph = Pixels(15);
	ImGuiListClipper clipper;
	clipper.Begin(static_cast<int>(all.size()), height);
	while (clipper.Step())
		for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; i++)
		{
			const auto& [entity, depth] = all[static_cast<size_t>(i)];
			const float from = ImGui::GetCursorScreenPos().y, x = left + static_cast<float>(depth) * Pixels(14);
			const bool isCopy = prefab.LinkOf(entity) != nullptr;
			DrawIcon(list, isCopy ? Icon::Prefab : IconOfEntity(prefab, entity),
				{x, from + std::floor((height - glyph) / 2)}, glyph, isCopy ? s_Colors.Prefab : s_Colors.Dim);
			TextIn(list, {x + Pixels(21), from}, {right, from + height}, prefab.NameOf(entity), s_Colors.Text);
			ImGui::Dummy({1, height});
		}
	ImGui::EndChild();
	ImGui::PopStyleVar();
}

// --- in Details ------------------------------------------------------------------------------------------------------

void PrefabRow::Compare(Workspace& workspace, Entity copy, Entity entity)
{
	const World& world = workspace.Edited.Shown();
	const std::shared_ptr<const PrefabLink>& link = world.Links().at(copy);
	Stamp now{&world, link, world.Revision(), workspace.Edited.GetHistory().State(), world.IdOf(entity)};
	if (m_Stamp == now)
		return;
	m_Stamp = std::move(now);
	m_Part.reset();
	if (link->Content)
		m_Part = {
			world.IdOf(entity), link->Content, FindOriginal(world, copy, entity), ReadChangesOf(world, copy, entity)};
	const Result<Json> changes =
		workspace.Edited.Run("Prefab.Changes", Json::MakeObject({{"Entity", world.IdOf(copy).ToText()}}));
	m_Changes = changes ? *changes->Find("Changes") : Json::MakeArray();
}

bool PrefabRow::Draw(Workspace& workspace, Entity entity, PropertyRows& rows)
{
	const World& world = workspace.Edited.Shown();
	const Entity copy = FindCopy(world, entity);
	if (copy == Entity::None)
	{
		m_Part.reset();
		m_Stamp = {};
		return false;
	}
	Compare(workspace, copy, entity);
	const PrefabLink& link = *world.LinkOf(copy);
	const AssetEntry* const entry = workspace.Edited.Assets().Find(link.Prefab);
	const bool isRead = link.Content != nullptr, isPart = copy != entity;
	const ImGuiWindow* window = ImGui::GetCurrentWindow();
	ImDrawList* list = window->DrawList;
	const float left = window->InnerRect.Min.x + Pixels(8), right = window->InnerRect.Max.x - Pixels(8),
				high = FieldHeight(), glyph = Pixels(16), gap = Pixels(4);
	const ImVec2 at(left, ImGui::GetCursorScreenPos().y);
	const ImU32 ink = isRead ? s_Colors.Prefab : s_Colors.Warning;
	const std::string copyId = world.IdOf(copy).ToText();
	const size_t count = m_Changes.AsArray().size();
	const std::string changes =
		count == 0 ? "No changes" : std::format("{} {}", count, count == 1 ? "change" : "changes");
	const float changesWide = TextWidth(changes) + Pixels(34), openWide = TextWidth("Open") + Pixels(18),
				end = right - changesWide - openWide - 2 * gap;
	ImGui::PushID("prefab");
	list->AddRectFilled(at, {right, at.y + high}, Mixed(s_Colors.Panel, ink, 0.12f), Pixels(3));
	DrawIcon(list, isRead ? Icon::Prefab : Icon::Warning, {at.x + Pixels(7), at.y + std::floor((high - glyph) / 2)},
		glyph, ink);

	// What it is a copy of. Of a part a click leads to the whole.
	const std::string name = entry ? entry->Name : "Missing prefab";
	const float from = at.x + glyph + Pixels(14);
	ImGui::SetCursorScreenPos(at);
	if (ImGui::InvisibleButton("name", {std::max(1.0f, end - at.x), high}))
	{
		if (isPart)
			rows.Later([&workspace, id = world.IdOf(copy)] { workspace.Select({id}); });
		else if (entry)
			workspace.ShowAsset(link.Prefab);
	}
	Hint(!isRead ? "The prefab could not be read. The instance is kept as it was and will work again once the file does"
		 : isPart
			 ? std::format("Part of \"{}\", an instance of {}\nClick to select the whole instance", world.NameOf(copy),
				   entry ? entry->Path : name)
			 : std::format("An instance of {}\nClick to show it in the Content Browser", entry ? entry->Path : name));
	const std::string text = isPart ? std::format("Part of {}", name) : name;
	TextIn(list, {from, at.y}, {end, at.y + high}, text, ImGui::IsItemHovered() ? s_Colors.Bright : ink);

	ImGui::SetCursorScreenPos({end + gap, at.y});
	if (Button("Open", Icon::None,
			{.IsEnabled = CanOpenPrefab(workspace, link.Prefab), .IsFlat = false, .Width = openWide},
			"Opens the prefab for editing. Changes apply to all of its instances"))
		rows.Later([&workspace, prefab = link.Prefab] { OpenPrefab(workspace, prefab); });
	ImGui::SetCursorScreenPos({right - changesWide, at.y});
	if (Button(std::format("{}###changes", changes).c_str(), Icon::None,
			{.IsEnabled = isRead, .IsFlat = false, .Opens = true, .Width = changesWide},
			"The changes of this instance.\nThey stay when the prefab changes"))
		ImGui::OpenPopup("changes");
	DrawChanges(workspace, copyId, {right - Pixels(372), at.y + high + Pixels(2)}, rows);
	ImGui::PopID();
	return true;
}

void PrefabRow::DrawChanges(Workspace& workspace, const std::string& copy, ImVec2 at, PropertyRows& rows)
{
	if (!BeginPopupMenu("changes", at))
		return;
	const float width = Pixels(360);
	const Json::Array& all = m_Changes.AsArray();
	const int count = static_cast<int>(all.size());
	MenuHeading(count > 0 ? "Changes to the Prefab" : "No Changes to the Prefab");
	ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
	if (count > 0)
	{
		ImGui::BeginChild("list", {width, static_cast<float>(std::min(count, 14)) * RowHeight()});
		ImGuiListClipper clipper;
		clipper.Begin(count, RowHeight());
		while (clipper.Step())
			for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; i++)
			{
				ImGui::PushID(i);
				DrawChange(workspace, copy, all[static_cast<size_t>(i)], ImGui::GetContentRegionAvail().x, rows);
				ImGui::PopID();
			}
		ImGui::EndChild();
	}
	ImGui::PopStyleVar();
	ImGui::Dummy({width, Pixels(4)});
	const float gap = Pixels(6), third = std::floor((width - 2 * gap) / 3);
	const bool isEditing = workspace.IsEditing();
	const auto button = [&](const char* name, Icon icon, bool isEnabled, const char* note, const char* command)
	{
		if (Button(name, icon, {.IsEnabled = isEnabled && isEditing, .IsFlat = false, .Width = third}, note))
		{
			rows.Later([&workspace, copy, command] { workspace.Run(command, Json::MakeObject({{"Entity", copy}})); });
			ImGui::CloseCurrentPopup();
		}
	};
	button("Apply All", Icon::Check, count > 0, "Applies all changes to the prefab, and so to all other instances",
		"Prefab.Apply");
	ImGui::SameLine(0, gap);
	button("Revert All", Icon::Reset, count > 0, "Removes all changes. Items that were added under it stay",
		"Prefab.Revert");
	ImGui::SameLine(0, gap);
	button("Unpack", Icon::Layers, true, "Turns this instance into ordinary items that no longer follow the prefab",
		"Prefab.Unpack");
	EndPopupMenu();
}

void PrefabRow::DrawChange(
	Workspace& workspace, const std::string& copy, const Json& change, float width, PropertyRows& rows)
{
	const std::string kind = TextAt(change, "Kind"), text = TextOfChange(workspace.Edited.Assets(), change, copy);
	const Json chosen = Chosen(change, copy);
	const ImVec2 at = ImGui::GetCursorScreenPos();
	const float height = RowHeight(), button = Pixels(24);
	ImDrawList* list = ImGui::GetWindowDrawList();
	const bool isHovered = ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem) &&
						   ImGui::IsMouseHoveringRect(at, {at.x + width, at.y + height});
	if (isHovered)
		list->AddRectFilled(at, {at.x + width, at.y + height}, s_Colors.Hover, Pixels(3));
	ImGui::SetNextItemAllowOverlap();
	if (ImGui::InvisibleButton("change", {std::max(1.0f, width - 2 * button), height}))
		if (const std::optional<EntityId> entity = EntityId::Parse(TextAt(change, "Entity")))
			rows.Later([&workspace, id = *entity] { workspace.Select({id}); });
	NameItem(ImGui::GetItemID(), text.c_str());
	std::string hint = text;
	if (kind == "Value")
		hint += std::format(
			"\nHere: {}\nIn the prefab: {}", TextOf(*change.Find("Value")), TextOf(*change.Find("Original")));
	Hint(hint);
	const ImVec2 high(at.x + width - 2 * button - Pixels(4), at.y + height);
	TextIn(list, {at.x + Pixels(7), at.y}, high, text, isHovered ? s_Colors.Bright : s_Colors.Text);

	const auto choose = [&](const char* command)
	{ rows.Later([&workspace, chosen, command] { workspace.Run(command, chosen); }); };
	const bool isPossible = workspace.IsEditing() && chosen.IsObject(),
			   isForgotten = kind == "Deleted" && TextAt(change, "Name").empty();
	const float y = at.y + std::floor((height - FieldHeight()) / 2);
	ImGui::SetCursorScreenPos({at.x + width - 2 * button, y});
	if (!isForgotten &&
		Button("##apply", Icon::Check, {.IsEnabled = isPossible, .Width = button, .IconSize = 14}, s_ApplyNote))
		choose("Prefab.Apply");
	ImGui::SetCursorScreenPos({at.x + width - button, y});
	if (kind != "New" &&
		Button("##revert", Icon::Reset, {.IsEnabled = isPossible, .Width = button, .IconSize = 13}, "Revert to prefab"))
		choose("Prefab.Revert");
	ImGui::SetCursorScreenPos(at);
	ImGui::Dummy({1, height});
}

} // namespace Engine::Editor::Ui
