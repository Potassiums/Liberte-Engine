#pragma once
// A field that says which asset is meant. Clicked it opens a list to choose another one from; one from the Content
// Browser can be dropped on it as well.
#include "Editor/Window/Workspace.h"

namespace Engine::Editor::Ui
{

struct AssetFieldLook
{
	bool IsMixed = false;      // Of several things that have different ones.
	const char* None = "None"; // What it is called when there is none.
	bool HasNone = true;       // Whether that can be chosen.
};

// The two halves of the field, for whatever else says which asset is meant. Both are about the last item, and true if
// another one was chosen: one from the Content Browser that is dropped on it, and the list that opens below it.
bool DropAsset(Workspace& workspace, AssetId& asset, std::string_view kind);
bool PickAsset(Workspace& workspace, AssetId& asset, std::string_view kind, bool isPressed, std::string& words,
	float width, const AssetFieldLook& look = {});

class AssetField
{
public:
	// True: another one was chosen. `kind`: empty for any, "Mesh|Model" for one of these.
	bool Draw(
		Workspace& workspace, AssetId& asset, std::string_view kind, float width, const AssetFieldLook& look = {});

private:
	std::string m_Words; // That are searched for in the list.
};

} // namespace Engine::Editor::Ui
