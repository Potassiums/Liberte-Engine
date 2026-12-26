#pragma once
// Asks where a game is to be exported to, does it, and says how it went.
#include "Editor/Window/Workspace.h"

namespace Engine::Editor::Ui
{

class ExportQuestion
{
public:
	void Ask(Workspace& workspace);
	// `save`: saves what is not saved yet, asking for a name if it has to, and goes on after that.
	void Draw(Workspace& workspace, const std::function<void(std::function<void()> then)>& save);

private:
	void DrawFolder(Workspace& workspace, const std::function<void(std::function<void()> then)>& save);
	void DrawOutcome(Workspace& workspace);
	void Export(Workspace& workspace);

	std::filesystem::path m_Project; // It is asked about.
	std::string m_Folder;
	std::string m_FolderSeen; // For which the next one was found out.
	bool m_IsTaken = false;   // By a game that was exported before.
	std::string m_Problem;
	bool m_Asks = false;
	int m_Pictures = -1;   // In how many it was said that it is being done. -1: it is not.
	std::string m_Program; // That was made.
	std::vector<std::string> m_Warnings;
	bool m_Tells = false;
};

} // namespace Engine::Editor::Ui
