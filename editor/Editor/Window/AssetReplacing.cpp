#include "Editor/Window/AssetReplacing.h"

#include "Editor/Commands/AssetCommands.h"
#include "Engine/Assets/Gltf.h"
#include "Engine/Assets/Material.h"
#include "Engine/Assets/Mesh.h"
#include "Engine/Assets/Model.h"
#include "Engine/Core/Text.h"

#include <imgui_internal.h>

#include <algorithm>
#include <format>
#include <set>

namespace Engine::Editor::Ui
{

namespace
{

Json IdsOf(const std::vector<AssetId>& assets)
{
	Json list = Json::MakeArray();
	for (const AssetId asset : assets)
		list.Append(asset.ToText());
	return list;
}

bool CanChange(const Workspace& workspace)
{
	return workspace.IsEditing() && workspace.Edited.Project();
}

void Copy(Workspace& workspace, const std::vector<AssetId>& assets, bool replaces)
{
	const std::optional<Json> made =
		workspace.Run("Asset.MakeEditable", Json::MakeObject({{"Assets", IdsOf(assets)}, {"Replaces", replaces}}));
	if (!made)
		return;
	// The next thing to do is to change it, so it is shown with what can be set of it.
	const Json::Array& copies = made->Find("Assets")->AsArray();
	const std::optional<AssetId> first = AssetId::Parse(copies.front().Find("Asset")->AsString());
	workspace.ShowAsset(*first);
	std::set<std::string> leftOut;
	for (const Json& copy : copies)
		if (const Json* const parts = copy.Find("LeftOut"))
			for (const Json& part : parts->AsArray())
				leftOut.insert(part.AsString());
	const std::string without =
		leftOut.empty() ? "" : " without its " + JoinWords(std::vector(leftOut.begin(), leftOut.end()));
	workspace.Say(copies.size() == 1 ? std::format("Copied to {}{}", copies.front().Find("Path")->AsString(), without)
									 : std::format("Copied {} assets to the project{}", copies.size(), without));
}

void PutInPlaceOf(Workspace& workspace, const std::vector<AssetId>& assets, AssetId by)
{
	workspace.Run(
		"Asset.Replace", Json::MakeObject({{"Assets", IdsOf(assets)}, {"By", by ? Json(by.ToText()) : Json()}}));
}

} // namespace

void ReplacingItems(Workspace& workspace, const std::vector<AssetId>& assets,
	const std::function<void(std::function<void()> run)>& later)
{
	const AssetDatabase& database = workspace.Edited.Assets();
	std::vector<AssetId> fixed, plain, replaced; // That can be copied, of those what nothing replaces, and what is.
	for (const AssetId asset : assets)
	{
		const AssetEntry* const entry = database.Find(asset);
		if (!entry)
			continue;
		const bool isReplaced = static_cast<bool>(entry->ReplacedBy);
		if (CanMakeEditable(database, *entry))
		{
			fixed.push_back(asset);
			if (!isReplaced)
				plain.push_back(asset);
		}
		if (isReplaced)
			replaced.push_back(asset);
	}
	if (fixed.empty() && replaced.empty())
		return;
	const bool canChange = CanChange(workspace);
	ImGui::Separator();
	if (!plain.empty() && MenuItem("Make Editable", Icon::Rename, nullptr, false, canChange))
		later([&workspace, plain] { Copy(workspace, plain, true); });
	if (!fixed.empty() && MenuItem("Copy to Project", Icon::Copy, nullptr, false, canChange))
		later([&workspace, fixed] { Copy(workspace, fixed, false); });
	if (replaced.size() == 1 && MenuItem("Show Replacement", Icon::Browser))
		later([&workspace, by = database.Find(replaced.front())->ReplacedBy] { workspace.ShowAsset(by); });
	if (!replaced.empty() && MenuItem("Restore Original", Icon::Reset, nullptr, false, canChange))
		later([&workspace, replaced] { PutInPlaceOf(workspace, replaced, {}); });
}

bool ReplacingRows::Draw(Workspace& workspace, const AssetEntry& entry)
{
	const AssetDatabase& assets = workspace.Edited.Assets();
	const bool isFixed = !entry.Provider.empty() || entry.Whole || entry.Path.empty();
	if (!isFixed && !entry.ReplacedBy)
		return false;
	const AssetId id = entry.Id;
	const bool canCopy = !entry.ReplacedBy && CanMakeEditable(assets, entry).IsOk();
	const ImGuiWindow* window = ImGui::GetCurrentWindow();
	const float left = window->InnerRect.Min.x + Pixels(8), width = window->InnerRect.GetWidth() - Pixels(16);
	const float top = ImGui::GetCursorScreenPos().y;
	ImGui::BeginDisabled(!CanChange(workspace));
	if (canCopy)
	{
		ImGui::SetCursorScreenPos({left, top});
		if (Button("Make Editable", Icon::Rename, {.IsFlat = false, .Width = width},
				"Copies it to the project. The copy replaces the original everywhere"))
			Copy(workspace, {id}, true);
	}
	const AssetEntry* const still = assets.Find(id); // It may be another one now.
	ImGui::SetCursorScreenPos({window->InnerRect.Min.x, top + (canCopy ? FieldHeight() + Pixels(6) : 0)});
	if (still)
	{
		m_Rows.Begin(workspace);
		AssetId by = still->ReplacedBy;
		const std::string kinds = still->Kind == Mesh::s_AssetKind
									  ? std::format("{}|{}", Mesh::s_AssetKind, Model::s_AssetKind)
									  : still->Kind;
		if (m_Rows.Asset("Replaced By", by, kinds, "None", {.Note = "Used instead of this asset everywhere"}))
			PutInPlaceOf(workspace, {id}, by);
		m_Rows.End();
	}
	ImGui::EndDisabled();
	ImGui::SetCursorScreenPos({left, ImGui::GetCursorScreenPos().y + Pixels(6)});
	return true;
}

bool ModelMaterials::Fits(const Workspace& workspace, const AssetEntry& entry)
{
	return entry.Kind == Model::s_AssetKind &&
		   workspace.Edited.Assets().EditableTypeOf(entry.Id) == &TypeOf<ModelSettings>();
}

void ModelMaterials::Draw(Workspace& workspace, const AssetEntry& model)
{
	AssetDatabase& assets = workspace.Edited.Assets();
	std::vector<std::string> names;
	for (const AssetEntry* const entry : assets.All())
		if (entry->Whole == model.Id && entry->Kind == Material::s_AssetKind)
			names.push_back(entry->Name);
	const Result<AnyValue> values = assets.ReadValues(model.Id);
	if (names.empty() || !values)
		return;
	ModelSettings settings = *static_cast<const ModelSettings*>(values->Data());
	const AssetId id = model.Id;
	bool isChanged = false;
	m_Rows.Begin(workspace);
	if (m_Rows.Section("Materials"))
		for (const std::string& name : names)
		{
			const auto slot = std::ranges::find(settings.Materials, name, &MaterialSlot::Name);
			AssetId material = slot == settings.Materials.end() ? AssetId() : slot->Material;
			if (!m_Rows.Asset(name.c_str(), material, Material::s_AssetKind, "From File"))
				continue;
			if (!material && slot == settings.Materials.end())
				continue; // It was chosen already.
			isChanged = true;
			if (!material)
				settings.Materials.erase(slot);
			else if (slot == settings.Materials.end())
				settings.Materials.push_back({name, material});
			else
				slot->Material = material;
		}
	m_Rows.End();
	if (isChanged)
		workspace.Run("Asset.Set", Json::MakeObject({{"Asset", id.ToText()}, {"Values", ToJson(settings)}}));
}

} // namespace Engine::Editor::Ui
