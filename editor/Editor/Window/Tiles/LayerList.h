#pragma once
// The tile maps of the scene as layers, the uppermost first: which one is painted, what covers what, and which are
// seen.
#include "Editor/Tiles/LayerOrder.h"
#include "Editor/Window/Workspace.h"

#include <optional>

namespace Engine::Editor::Ui
{

class LayerList
{
public:
	void Draw(Workspace& workspace);

private:
	void DrawHead(Workspace& workspace);
	void DrawRow(Workspace& workspace, const TileLayer& layer, size_t row, float width);
	void DrawMenu(Workspace& workspace);
	void Follow(Workspace& workspace, const std::vector<TileLayer>& layers, ImVec2 corner, float width); // The drag.
	static void Add(Workspace& workspace);
	static void Move(Workspace& workspace, const std::vector<TileLayer>& layers, size_t from, size_t to);
	static void Rename(Workspace& workspace, EntityId map);

	EntityId m_Held; // That is dragged.
	bool m_IsMoved = false;
	bool m_OpensMenu = false;
};

} // namespace Engine::Editor::Ui
