#pragma once
// The panel of the Terrain Mode: its tools with their settings, the layers to paint with, and what is done to the whole
// terrain at once.
#include "Editor/Window/Panel.h"
#include "Editor/Window/SettingRows.h"
#include "Editor/Window/Terrain/TerrainQuestion.h"

namespace Engine::Editor::Ui
{

class TerrainPanel final : public Panel
{
public:
	void Draw(Workspace& workspace) override;

private:
	void DrawTools(TerrainTools& tools);
	void DrawLayers(Workspace& workspace);
	void DrawBrush(Workspace& workspace);
	void DrawWhole(Workspace& workspace);

	SettingRows m_Rows;
	TerrainQuestion m_Question;
	bool m_AreToolsOpen = true, m_AreLayersOpen = true, m_IsBrushOpen = true, m_IsWholeOpen = true;
	std::string m_Words; // By which a material is looked for.
};

} // namespace Engine::Editor::Ui
