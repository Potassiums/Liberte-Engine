#include "Editor/Window/AssetField.h"

#include "Editor/Window/AssetPictures.h"
#include "Editor/Window/Widgets.h"

#include <algorithm>
#include <format>

namespace Engine::Editor::Ui
{

namespace
{

bool Fits(const AssetEntry& entry, std::string_view kinds)
{
	if (kinds.empty() || kinds == AnyAssetKind)
		return true;
	for (size_t from = 0; from < kinds.size();)
	{
		const size_t end = std::min(kinds.find('|', from), kinds.size());
		if (kinds.substr(from, end - from) == entry.Kind)
			return true;
		from = end + 1;
	}
	return false;
}

} // namespace

bool DropAsset(Workspace& workspace, AssetId& asset, std::string_view kind)
{
	if (!ImGui::BeginDragDropTarget())
		return false;
	const ImGuiPayload* payload = ImGui::GetDragDropPayload();
	const AssetEntry* dragged = payload && payload->IsDataType(s_AssetPayload)
									? workspace.Edited.Assets().Find(*static_cast<const AssetId*>(payload->Data))
									: nullptr;
	const bool isDropped = dragged && Fits(*dragged, kind) && ImGui::AcceptDragDropPayload(s_AssetPayload);
	if (isDropped)
	{
		asset = dragged->Id;
		workspace.NoteUse(dragged->Id);
	}
	ImGui::EndDragDropTarget();
	return isDropped;
}

bool PickAsset(Workspace& workspace, AssetId& asset, std::string_view kind, bool isPressed, std::string& words,
	float width, const AssetFieldLook& look)
{
	const AssetDatabase& assets = workspace.Edited.Assets();
	const AssetId id = asset;
	bool isChanged = false;
	if (!BeginPicker("assets", isPressed, words, width))
		return false;
	ImGui::BeginChild("list", {width, Pixels(320)});
	if (look.HasNone && ChoiceRow(look.None, Icon::None, !id && !look.IsMixed))
	{
		asset = {};
		isChanged = true;
		ImGui::CloseCurrentPopup();
	}
	std::vector<const AssetEntry*> found;
	for (const AssetEntry* entry : assets.All())
		if (Fits(*entry, kind) && HasWords(entry->Name + " " + entry->Path, words))
			found.push_back(entry);
	ImGuiListClipper clipper;
	clipper.Begin(static_cast<int>(found.size()));
	while (clipper.Step())
		for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; i++)
		{
			const AssetEntry& entry = *found[static_cast<size_t>(i)];
			if (ChoiceRow(std::format("{}###{}", entry.Name, entry.Id.ToText()).c_str(), IconOfAsset(entry.Kind),
					entry.Id == id && !look.IsMixed, entry.Path.empty() ? "Built-in" : entry.Path, 0, nullptr,
					workspace.Pictures().Find(entry.Id)))
			{
				asset = entry.Id;
				isChanged = true;
				workspace.NoteUse(entry.Id);
				ImGui::CloseCurrentPopup();
			}
		}
	ImGui::EndChild();
	EndPopupMenu();
	return isChanged;
}

bool AssetField::Draw(
	Workspace& workspace, AssetId& asset, std::string_view kind, float width, const AssetFieldLook& look)
{
	const AssetId id = asset;
	const AssetEntry* now = workspace.Edited.Assets().Find(id);
	const float show = now && !look.IsMixed ? Pixels(26) : 0;
	const bool isSeen = ImGui::IsRectVisible({width, FieldHeight()});
	const bool isPressed = Button(std::format("{}###asset", look.IsMixed ? "Mixed"
															: !id        ? look.None
															: now        ? now->Name
																		 : "Missing")
									  .c_str(),
		now && !look.IsMixed ? IconOfAsset(now->Kind) : Icon::None,
		{.IsFlat = false,
			.Opens = true,
			.Width = width - show,
			.IconColor = id && !now ? s_Colors.Bad : 0,
			.Picture = look.IsMixed || !isSeen ? AssetPicture() : workspace.Pictures().Find(id)},
		now ? now->Path.empty() ? "Built-in" : now->Path : std::string());
	bool isChanged = DropAsset(workspace, asset, kind);
	isChanged |= PickAsset(workspace, asset, kind, isPressed, m_Words, std::max(width, Pixels(260)), look);
	if (show == 0)
		return isChanged;
	ImGui::SameLine(0, Pixels(2));
	if (Button("##show asset", Icon::Browser, {.Width = Pixels(24), .IconSize = 14, .IconColor = s_Colors.Dim},
			"Show in Content Browser"))
		workspace.ShowAsset(id);
	return isChanged;
}

} // namespace Engine::Editor::Ui
