#include "Editor/Window/DetailsPanel.h"

#include "Editor/Window/AssetPictures.h"
#include "Editor/Window/CreateMenu.h"
#include "Editor/Window/ItemBook.h"
#include "Editor/Window/Widgets.h"
#include "Engine/Assets/Material.h"
#include "Engine/Assets/Mesh.h"
#include "Engine/Assets/Model.h"
#include "Engine/Audio/Sound.h"
#include "Engine/Particles/ParticleProgram.h"
#include "Engine/Script/Script.h"

#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <format>

namespace Engine::Editor::Ui
{

void DetailsPanel::Update(Workspace& workspace)
{
	m_Interface.Update();
	// Selected by whatever way: in the viewport, by going back a step or from outside.
	std::vector<EntityId> selected = workspace.Selected();
	if (selected == m_Selected)
		return;
	m_Selected = std::move(selected);
	if (!m_Selected.empty())
		workspace.IsAssetInDetails = false;
}

void DetailsPanel::Draw(Workspace& workspace)
{
	const AssetEntry* asset = workspace.IsAssetInDetails && !workspace.SelectedAssets.empty()
								  ? workspace.Edited.Assets().Find(workspace.SelectedAssets.back())
								  : nullptr;
	const Texture* picture = m_TexturePreview.Select(workspace.Edited, asset);
	const AssetId selected = asset ? asset->Id : AssetId{};
	if (std::exchange(m_SelectedAsset, selected) != selected)
		m_Angles = {};
	if (asset)
		DrawAsset(workspace, *asset, picture);
	else if (workspace.Selected().empty() && workspace.InUse != PanelId::Viewport && IsSeen(PanelId::GameInterface))
	{
		const float edge = Pixels(10);
		ImGui::SetCursorPos({edge, ImGui::GetCursorPosY() + Pixels(6)});
		ImGui::BeginGroup();
		InterfaceDetails::DrawKeys(ImGui::GetContentRegionAvail().x - edge);
		ImGui::EndGroup();
	}
	else if (workspace.Selected().empty())
		EmptyNote(Icon::Details, "Nothing is selected", "Click an item in the viewport or the Outliner");
	else
		DrawEntities(workspace);
	m_Sections.CarryOut();
}

void DetailsPanel::ForgetAsset()
{
	m_Asset = {};
	m_AssetValues.reset();
	m_AssetChanges = Json::MakeObject();
}

void DetailsPanel::DrawFilter(float reservedAtRight)
{
	const ImGuiWindow* window = ImGui::GetCurrentWindow();
	const float left = window->InnerRect.Min.x + Pixels(8), right = window->InnerRect.Max.x - Pixels(8),
				mark = Pixels(28);
	const ImVec2 at(left, ImGui::GetCursorScreenPos().y);
	SearchField("search properties", "Search...", m_Filter.Words, right - left - mark - Pixels(4) - reservedAtRight);
	ImGui::SetCursorScreenPos({right - mark - reservedAtRight, at.y});
	if (Button("##changed only", Icon::Filter, {.IsOn = m_Filter.HasOnlyChanged, .Width = mark},
			"Show only modified properties"))
		m_Filter.HasOnlyChanged = !m_Filter.HasOnlyChanged;
}

void DetailsPanel::DrawEntities(Workspace& workspace)
{
	const World& world = workspace.Edited.Shown();
	const std::vector<EntityId> selected = workspace.Selected();
	std::vector<Entity> entities;
	for (const EntityId id : selected)
		entities.push_back(world.Find(id));
	const Entity main = entities.back();
	const ImGuiWindow* window = ImGui::GetCurrentWindow();
	ImDrawList* list = window->DrawList;
	const float left = window->InnerRect.Min.x + Pixels(8), right = window->InnerRect.Max.x - Pixels(8),
				glyph = Pixels(18);

	// What it is.
	ImVec2 at(left, ImGui::GetCursorScreenPos().y + Pixels(7));
	const bool isOne = entities.size() == 1, isEditing = workspace.IsEditing();
	DrawIcon(list, isOne ? IconOfEntity(world, main) : Icon::Layers,
		{at.x, at.y + std::floor((FieldHeight() - glyph) / 2)}, glyph, s_Colors.Bright);
	const std::string kind = isOne ? KindOfEntity(world, main) : "";
	const float beside = isOne ? std::min(Pixels(130), TextWidth(kind)) + Pixels(10) : 0;
	ImGui::SetCursorScreenPos({at.x + glyph + Pixels(8), at.y});
	if (isOne)
	{
		ImGui::BeginDisabled(!isEditing);
		std::string name = world.NameOf(main);
		if (TextField("##name", name, right - beside - at.x - glyph - Pixels(8)))
			m_Sections.Rows().Later([&workspace, id = selected.back(), name]
				{ workspace.Run("Entity.Rename", Json::MakeObject({{"Entity", id.ToText()}, {"Name", name}})); });
		ImGui::EndDisabled();
		TextIn(list, {right - beside + Pixels(10), at.y}, {right, at.y + FieldHeight()}, kind, s_Colors.Dim, 1);
	}
	else
	{
		PushFace(Face::Strong);
		TextIn(list, {at.x + glyph + Pixels(8), at.y}, {right, at.y + FieldHeight()},
			std::format("{} items", entities.size()), s_Colors.Bright);
		PopFace();
	}
	at.y += FieldHeight() + Pixels(6);
	ImGui::SetCursorScreenPos(at);
	const bool isInCopy = isOne && m_Prefab.Draw(workspace, main, m_Sections.Rows());
	const PrefabPart* const part = isInCopy ? m_Prefab.Part() : nullptr;
	if (isInCopy)
		at.y += FieldHeight() + Pixels(6);
	ImGui::SetCursorScreenPos(at);
	const float add = Pixels(66);
	DrawFilter(add + Pixels(4));
	ImGui::SetCursorScreenPos({right - add, at.y});
	if (Button(
			"Add", Icon::Plus, {.IsEnabled = isEditing, .IsFlat = false, .Width = add}, "Add a component or a script"))
		m_Adding.Open();
	m_Adding.Draw(workspace, selected, {right - Pixels(282), at.y + FieldHeight() + Pixels(2)});
	ImGui::SetCursorScreenPos({window->InnerRect.Min.x, at.y + FieldHeight() + Pixels(6)});

	// The game has a world of its own, which ends with it, so nothing in it is to be changed by mistake.
	ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
	ImGui::BeginChild("rows", {0, 0}, 0, ImGuiWindowFlags_NoNavInputs);
	ImGui::BeginDisabled(!isEditing);
	const bool isDesigned =
		m_Filter.Words.empty() && !m_Filter.HasOnlyChanged && m_Interface.Knows(selected); // Else all of it is listed.
	if (isDesigned)
		m_Interface.Draw(ImGui::GetContentRegionAvail().x);
	// A folder that was just taken apart is gone.
	if (std::ranges::all_of(entities, [&](Entity entity) { return world.IsAlive(entity); }))
		DrawComponents(workspace, entities, part, isDesigned);
	ImGui::EndDisabled();
	ImGui::EndChild();
	ImGui::PopStyleVar();
	AcceptScripts(workspace, selected);
}

// `isDesigned`: only what the design above has not.
void DetailsPanel::DrawComponents(
	Workspace& workspace, const std::vector<Entity>& entities, const PrefabPart* part, bool isDesigned)
{
	const World& world = workspace.Edited.Shown();
	const Entity main = entities.back();
	const bool isOne = entities.size() == 1;
	const float top = ImGui::GetCursorScreenPos().y;
	size_t shown = 0, others = 0;
	const auto draw = [&](const ComponentType& type)
	{
		const std::span<const std::string_view> without =
			isDesigned ? m_Interface.Drawn(type.Name) : std::span<const std::string_view>();
		const size_t having = static_cast<size_t>(
			std::ranges::count_if(entities, [&](Entity entity) { return world.TryGet(entity, type) != nullptr; }));
		if (having == entities.size())
			shown += m_Sections.Draw(workspace, entities, type, m_Filter, {}, part, without);
		else
			others += having > 0 && without.empty();
	};
	// Where it is always comes first.
	const ComponentType* place = world.Registry().Find("Transform");
	if (place)
		draw(*place);
	for (const ComponentType* type : world.Registry().All())
		if (type != place)
			draw(*type);
	if (isOne)
		for (const KeptComponent& kept : world.KeptOf(main))
			m_Sections.DrawKept(workspace, main, kept);
	if (part && m_Filter.Words.empty())
		for (const std::string& component : part->Own.Removed)
			m_Sections.DrawRemoved(workspace, *part, component);
	const bool isFiltered = !m_Filter.Words.empty() || m_Filter.HasOnlyChanged;
	if (others > 0 && !isFiltered)
	{
		ImGui::SetCursorPos({Pixels(10), ImGui::GetCursorPosY() + Pixels(8)});
		ImGui::TextDisabled("%s",
			std::format("{} {} not all selected items have", others, others == 1 ? "component that" : "components that")
				.c_str());
	}
	if (shown == 0 && !isDesigned && (!isOne || world.KeptOf(main).empty()))
	{
		if (isFiltered)
			EmptyNote(Icon::Search, m_Filter.Words.empty() ? "No modified properties" : "No matching properties");
		else if (others == 0)
			EmptyNote(Icon::Details, "No components yet", "Click \"Add\" to add one");
	}
	ImGui::Dummy({1, Pixels(12)});
	if (shown) // Last, because it goes as far down as the rows.
		DragNamesWidth(workspace.Settings().NamesWidth, top);
}

// Anywhere in the panel. A field that takes a script itself is smaller, and goes before.
void DetailsPanel::AcceptScripts(Workspace& workspace, const std::vector<EntityId>& entities)
{
	const ImGuiPayload* payload = ImGui::GetDragDropPayload();
	if (!payload || !payload->IsDataType(s_AssetPayload) || !workspace.IsEditing())
		return;
	const auto isScript = [&](AssetId asset)
	{
		const AssetEntry* entry = workspace.Edited.Assets().Find(asset);
		return entry && entry->Kind == Script::s_AssetKind;
	};
	const AssetId held = *static_cast<const AssetId*>(payload->Data);
	if (!isScript(held) || !ImGui::BeginDragDropTargetCustom(
							   ImGui::GetCurrentWindow()->InnerRect, ImGui::GetID("scripts for what is selected")))
		return;
	if (ImGui::AcceptDragDropPayload(s_AssetPayload))
	{
		std::vector<AssetId> scripts = workspace.DraggedAssets;
		if (std::ranges::find(scripts, held) == scripts.end()) // It comes from another panel.
			scripts = {held};
		std::erase_if(scripts, [&](AssetId asset) { return !isScript(asset); });
		m_Sections.Rows().Later(
			[&workspace, entities, scripts]
			{
				for (const AssetId script : scripts)
					GiveScript(workspace, entities, script);
			});
	}
	ImGui::EndDragDropTarget();
}

void DetailsPanel::DrawAsset(Workspace& workspace, const AssetEntry& entry, const Texture* picture)
{
	AssetDatabase& assets = workspace.Edited.Assets();
	const ImGuiWindow* window = ImGui::GetCurrentWindow();
	ImDrawList* list = window->DrawList;
	const float left = window->InnerRect.Min.x + Pixels(8), right = window->InnerRect.Max.x - Pixels(8),
				glyph = Pixels(18);
	ImVec2 at(left, ImGui::GetCursorScreenPos().y + Pixels(7));
	const AssetPicture thumbnail = workspace.Pictures().Find(entry.Id);
	DrawAssetSign(list, thumbnail, IconOfAsset(entry.Kind), {at.x, at.y + std::floor((FieldHeight() - glyph) / 2)},
		glyph, s_Colors.Bright);
	std::string kind = WordsOf(entry.Kind);
	if (picture)
	{
		const uvec2 size = picture->Size();
		kind = std::format("{} · Original {} × {}{}", kind, size.x, size.y, picture->IsHdr() ? " HDR" : "");
	}
	const float beside = TextWidth(kind) + Pixels(10);
	PushFace(Face::Strong);
	TextIn(list, {at.x + glyph + Pixels(8), at.y}, {right - beside, at.y + FieldHeight()}, entry.Name, s_Colors.Bright);
	PopFace();
	TextIn(list, {right - beside, at.y}, {right, at.y + FieldHeight()}, kind, s_Colors.Dim, 1);
	at.y += FieldHeight() + Pixels(2);
	TextIn(list, {at.x, at.y}, {right, at.y + FieldHeight()},
		entry.Path.empty()       ? "Built-in"
		: entry.Provider.empty() ? entry.Path
								 : std::format("{} ({})", entry.Path, entry.Provider),
		s_Colors.Dim);
	at.y += FieldHeight() + Pixels(4);
	if (entry.Kind == Sound::s_AssetKind && entry.Problem.empty())
	{
		ImGui::SetCursorScreenPos({window->InnerRect.Min.x, at.y - Pixels(4)});
		m_SoundPlayer.Draw(workspace, entry.Id);
		at.y = ImGui::GetCursorScreenPos().y + Pixels(4);
	}
	ImGui::SetCursorScreenPos(at);
	const AssetId id = entry.Id;
	const bool canReplace = m_Replacing.Draw(workspace, entry);
	if (assets.Find(id) != &entry)
		return; // Its place is taken: there is another picture in a moment.
	at.y = ImGui::GetCursorScreenPos().y;
	if (entry.Kind == Script::s_AssetKind && entry.Problem.empty())
	{
		m_Script.Draw(workspace, entry, m_Sections.Rows());
		return;
	}
	if (entry.Kind == ParticleEffect::s_AssetKind && entry.Problem.empty())
	{
		DrawEffect(workspace, entry);
		return;
	}
	if (entry.Kind == Prefab::s_AssetKind)
	{
		DrawPrefab(workspace, entry, m_Sections.Rows());
		return;
	}

	const Type* type = assets.CanChange(entry.Id) ? assets.EditableTypeOf(entry.Id) : nullptr;
	const bool hasModelSettings = entry.Kind == Model::s_AssetKind && type == &TypeOf<ModelSettings>();
	if (!type && m_AssetValues) // It was replaced, maybe in the middle of a drag, whose end nobody would tell.
	{
		if (!m_AssetChanges.AsObject().empty())
			workspace.EndDrag();
		ForgetAsset();
	}
	if (type && (m_Asset != entry.Id || (m_AssetRevision != assets.Revision() && m_AssetChanges.AsObject().empty())))
	{
		m_Asset = entry.Id;
		m_AssetRevision = assets.Revision();
		m_AssetProblem.clear();
		m_AssetValues.reset();
		m_AssetChanges = Json::MakeObject();
		if (hasModelSettings)
			m_Materials.ReadParts(assets, entry.Id);
		if (Result<AnyValue> values = assets.ReadValues(entry.Id))
			m_AssetValues.emplace(values.Take());
		else
			m_AssetProblem = values.GetError().Describe();
	}
	const std::string problem = !entry.Problem.empty() ? entry.Problem : type ? m_AssetProblem : "";
	if (!problem.empty())
	{
		ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - Pixels(10));
		ImGui::PushStyleColor(ImGuiCol_Text, s_Colors.Warning);
		ImGui::TextUnformatted(problem.c_str());
		ImGui::PopStyleColor();
		ImGui::PopTextWrapPos();
	}
	const bool canSet = type && m_AssetValues && &m_AssetValues->GetType() == type;
	// A glTF file can have just materials or animations.
	const bool isMesh = entry.Kind == Mesh::s_AssetKind ||
						(entry.Kind == Model::s_AssetKind && (!hasModelSettings || m_Materials.HasMesh()));
	const bool hasPreview = isMesh || entry.Kind == Material::s_AssetKind;
	const float available = window->InnerRect.Max.y - at.y;
	const float height = std::floor(std::clamp(
		canSet ? available * 0.45f - FieldHeight() - Pixels(4) : available * 0.85f, Pixels(110), Pixels(300)));
	if (picture && !picture->IsHdr() && problem.empty())
	{
		const auto preview = m_TexturePreview.DrawChoice(workspace, right - left);
		at.y += FieldHeight() + Pixels(4);
		ImGui::SetCursorScreenPos(at);
		at.y += m_Cutter.Draw(workspace, entry.Id, height, canSet, preview) + Pixels(6);
		ImGui::SetCursorScreenPos(at);
	}
	else if (problem.empty() && hasPreview)
	{
		// Leave room for the model's material slots, or for the material's fields through Roughness.
		float room = height;
		if (canSet)
			room = isMesh ? std::clamp(std::floor(available * 0.55f), Pixels(110), Pixels(300))
						  : std::clamp(available - Pixels(344), Pixels(96), height);
		DrawPreview(workspace, {right - left, std::min(room, right - left)}, thumbnail, isMesh);
		at.y = ImGui::GetCursorScreenPos().y;
	}
	else if (problem.empty() && picture && picture->IsHdr())
	{
		const ImVec2 high(right, at.y + height);
		DrawAssetPicture(list, thumbnail, at, high, Pixels(4));
		NamePlace({(left + right) / 2, at.y + height / 2}, "texture preview");
		at.y = high.y + Pixels(6);
		ImGui::SetCursorScreenPos(at);
	}
	if (!canSet)
	{
		if (problem.empty() && PluginDetails::HasAnyFor(workspace, entry))
			DrawPluginRows(workspace, entry);
		else if (problem.empty() && !canReplace && !picture && !hasPreview)
			EmptyNote(IconOfAsset(entry.Kind), "Nothing to set here");
		else
			ImGui::Dummy({0, 0});
		return;
	}
	if (hasModelSettings)
	{
		DrawModel(workspace, entry);
		return;
	}
	DrawFilter(0);
	ImGui::SetCursorScreenPos({window->InnerRect.Min.x, at.y + FieldHeight() + Pixels(6)});

	// Kinds that are made here are shown as they change. How a file is imported counts when the mouse lets go, because
	// reading it anew takes its time.
	const AssetImporter* importer = assets.ImporterFor(entry.Path);
	const bool isLive = importer && importer->Content;
	const AnyValue standard(*type);
	const PropertySource source{.Name = entry.Kind,
		.What = type,
		.Values = {m_AssetValues->Data()},
		.Standard = standard.Data(),
		.Set = [this, &workspace, type, isLive, id = entry.Id](const PropertyChange& change)
		{
			for (const Json::Member& member : change.Values.AsObject())
				m_AssetChanges.Set(member.Name, member.Value);
			if (!change.Values.AsObject().empty() && m_AssetValues)
				if (const Result<void> good =
						SetFields(*type, m_AssetValues->Data(), change.Values, "Asset.Set.Values");
					!good)
				{
					workspace.Say(good.GetError().Describe(), LogLevel::Warning);
					m_AssetChanges = Json::MakeObject();
				}
			if ((isLive || change.IsDone) && !m_AssetChanges.AsObject().empty())
			{
				workspace.Run("Asset.Set",
					Json::MakeObject(
						{{"Asset", id.ToText()}, {"Values", std::exchange(m_AssetChanges, Json::MakeObject())}}),
					{.MergeKey = workspace.DragKey()});
				if (change.IsDone)
					m_Asset = {}; // As it is in the file now, whatever came of it.
			}
			if (change.IsDone)
				workspace.EndDrag();
		}};
	ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
	ImGui::BeginChild("rows", {0, 0}, 0, ImGuiWindowFlags_NoNavInputs);
	ImGui::BeginDisabled(!workspace.IsEditing());
	const size_t changed = PropertyRows::CountChanged(source);
	size_t listed = 0;
	if (m_Sections.BeginSection("asset " + entry.Kind, isLive ? kind : "Import", IconOfAsset(entry.Kind),
			changed ? std::format("{} changed", changed) : "", false))
		listed = m_Sections.Rows().Draw(workspace, source, m_Filter);
	if (m_Filter.Words.empty() && !m_Filter.HasOnlyChanged)
		m_OfPlugins.DrawBelow(workspace, entry);
	ImGui::EndDisabled();
	ImGui::Dummy({1, Pixels(12)});
	if (listed)
		DragNamesWidth(workspace.Settings().NamesWidth);
	ImGui::EndChild();
	ImGui::PopStyleVar();
}

void DetailsPanel::DrawPreview(Workspace& workspace, ImVec2 size, const AssetPicture& thumbnail, bool isMesh)
{
	const float left = ImGui::GetCursorScreenPos().x;
	bool& open = isMesh ? m_ShowsMesh : m_ShowsMaterial;
	if (!Section("Preview", open, isMesh ? Icon::Mesh : Icon::Sphere, open ? "Drag to rotate" : "") || size.x < 1)
	{
		ImGui::SetCursorScreenPos({left, ImGui::GetCursorScreenPos().y});
		return;
	}
	const ImVec2 low(left, ImGui::GetCursorScreenPos().y), high(left + size.x, low.y + size.y);
	ImGui::SetCursorScreenPos(low);
	const char* name = isMesh ? "mesh preview" : "material preview";
	ImGui::InvisibleButton(name, size);
	NameItem(ImGui::GetItemID(), name);
	if (ImGui::IsItemHovered() || ImGui::IsItemActive())
		ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
	if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
		m_Angles = {};
	else if (ImGui::IsItemActive() && !ImGui::IsItemActivated())
	{
		const ImVec2 delta = ImGui::GetIO().MouseDelta;
		const float degrees = glm::degrees(0.011f) / ThemeScale();
		m_Angles.Yaw = std::remainder(m_Angles.Yaw - delta.x * degrees, 360.0f);
		m_Angles.Pitch = std::clamp(m_Angles.Pitch - delta.y * degrees, -89.0f, 89.0f);
	}
	Hint("Drag to rotate. Double-click to reset the view.");
	const AssetPicture preview = workspace.Pictures().Find(m_SelectedAsset, m_Angles);
	DrawAssetPicture(ImGui::GetWindowDrawList(), preview ? preview : thumbnail, low, high, Pixels(4));
	ImGui::SetCursorScreenPos({left, high.y + Pixels(6)});
}

void DetailsPanel::DrawModel(Workspace& workspace, const AssetEntry& entry)
{
	ImGui::SetCursorScreenPos({ImGui::GetCurrentWindow()->InnerRect.Min.x, ImGui::GetCursorScreenPos().y});
	ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
	ImGui::BeginChild("rows", {0, 0}, 0, ImGuiWindowFlags_NoNavInputs);
	ImGui::BeginDisabled(!workspace.IsEditing());
	const AssetId id = entry.Id;
	m_Materials.Draw(workspace, id, *static_cast<const ModelSettings*>(m_AssetValues->Data()));
	if (workspace.Edited.Assets().Find(id) == &entry)
		m_OfPlugins.DrawBelow(workspace, entry);
	ImGui::EndDisabled();
	ImGui::Dummy({1, Pixels(12)});
	ImGui::EndChild();
	ImGui::PopStyleVar();
}

void DetailsPanel::DrawPluginRows(Workspace& workspace, const AssetEntry& entry)
{
	ImGui::SetCursorScreenPos({ImGui::GetCurrentWindow()->InnerRect.Min.x, ImGui::GetCursorScreenPos().y});
	ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
	ImGui::BeginChild("rows", {0, 0}, 0, ImGuiWindowFlags_NoNavInputs);
	ImGui::BeginDisabled(!workspace.IsEditing());
	m_OfPlugins.DrawBelow(workspace, entry);
	ImGui::EndDisabled();
	ImGui::Dummy({1, Pixels(12)});
	DragNamesWidth(workspace.Settings().NamesWidth);
	ImGui::EndChild();
	ImGui::PopStyleVar();
}

void DetailsPanel::DrawEffect(Workspace& workspace, const AssetEntry& entry)
{
	const Result<std::shared_ptr<const ParticleEffect>> effect =
		workspace.Edited.Assets().Load<ParticleEffect>(entry.Id);
	if (!effect)
	{
		EmptyNote(Icon::Warning, "The effect cannot be read", effect.GetError().Describe().c_str());
		return;
	}
	const ImGuiWindow* window = ImGui::GetCurrentWindow();
	const float left = window->InnerRect.Min.x + Pixels(8), width = window->InnerRect.GetWidth() - Pixels(16),
				names = std::min(TextWidth("Parameters") + Pixels(14), width / 2);
	float y = ImGui::GetCursorScreenPos().y;
	ImGui::SetCursorScreenPos({left, y});
	if (Button("Edit in VFX", Icon::Effect, {.IsFlat = false, .Width = width},
			"Opens the effect and its emitters on the VFX page"))
		workspace.Show(PanelId::Effects);
	y += FieldHeight() + Pixels(8);
	const auto line = [&](const char* name, const std::string& text)
	{
		TextIn(window->DrawList, {left, y}, {left + names, y + FieldHeight()}, name, s_Colors.Dim);
		TextIn(window->DrawList, {left + names, y}, {left + width, y + FieldHeight()}, text, s_Colors.Text);
		y += FieldHeight();
	};
	const auto listed = [](const auto& all)
	{
		std::string text;
		for (const auto& each : all)
			text += (text.empty() ? "" : ", ") + each.Name;
		return text.empty() ? "None" : text;
	};
	const ParticleSpan span = SpanOf(**effect, {});
	line("Emitters", listed((*effect)->Emitters));
	line("Parameters", listed((*effect)->Parameters));
	line("Duration",
		std::isfinite(span.Emission) ? std::format("{:.3g} s", span.Emission + span.Life) : "Until stopped");
	ImGui::SetCursorScreenPos({left, y});
	ImGui::Dummy({0, 0});
}

} // namespace Engine::Editor::Ui
