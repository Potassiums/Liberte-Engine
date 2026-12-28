#include "Editor/Window/ExportQuestion.h"

#include "Editor/Desktop.h"
#include "Editor/Export/Exporter.h"
#include "Editor/Window/Modelling/Modeller.h"
#include "Editor/Window/Widgets.h"
#include "Engine/Core/File.h"
#include "Engine/Core/Product.h"

#include <format>

namespace Engine::Editor::Ui
{

namespace
{

constexpr float s_Width = 520; // Points.
constexpr float s_MostWarnings = 260;

bool HasUnsaved(const Workspace& workspace)
{
	return workspace.Edited.IsModified() || workspace.Edited.IsProjectModified() || workspace.ModelTools().IsReady();
}

} // namespace

void ExportQuestion::Ask(Workspace& workspace)
{
	const KnownProject* const known = workspace.Known();
	m_Project = workspace.Edited.ProjectFolder();
	m_Folder = known ? known->ExportFolder : std::string();
	if (m_Folder.empty())
		m_Folder = PathToUtf8(DocumentsFolder() / (std::string(ProductFileName) + " games") /
							  PathFromUtf8(FileNameFrom(workspace.Edited.Project()->Name, "Game")));
	m_Problem.clear();
	m_Asks = true;
}

void ExportQuestion::Draw(Workspace& workspace, const std::function<void(std::function<void()> then)>& save)
{
	// Agents may open another project meanwhile, and that one must not take the place of this one's game.
	if (!workspace.Edited.Project() || workspace.Edited.ProjectFolder() != m_Project)
	{
		m_Asks = false;
		m_Pictures = -1;
	}
	DrawFolder(workspace, save);
	DrawOutcome(workspace);
	if (m_Pictures < 0)
		return;
	workspace.StayAwake();
	if (m_Pictures++ < s_PicturesOfWait)
		DrawWait(std::format("Exporting {}...", workspace.Edited.Project()->Name));
	else
		Export(workspace);
}

void ExportQuestion::DrawFolder(Workspace& workspace, const std::function<void(std::function<void()> then)>& save)
{
	if (std::exchange(m_Asks, false))
	{
		m_FolderSeen.clear(); // Something may have been put there since.
		ImGui::OpenPopup("export");
	}
	if (!BeginQuestion("export", "Export Game", s_Width))
		return;
	if (workspace.Edited.ProjectFolder() != m_Project)
	{
		ImGui::CloseCurrentPopup();
		EndQuestion();
		return;
	}
	const bool canChoose = static_cast<bool>(workspace.Dialogs.AskForFolder);
	const float side = canChoose ? Pixels(34) : 0;
	QuestionField("Folder", m_Folder, "", side);
	if (canChoose)
	{
		ImGui::SameLine(0, Pixels(6));
		if (Button("##choose folder", Icon::Folder, {.IsFlat = false, .Width = side - Pixels(6)}, "Choose a folder"))
			if (const auto folder = workspace.Dialogs.AskForFolder("The folder that the game is exported to"))
				m_Folder = PathToUtf8(*folder);
	}
	if (m_FolderSeen != m_Folder)
	{
		m_FolderSeen = m_Folder;
		m_IsTaken = HoldsExportedGame(PathFromUtf8(m_Folder));
	}
	if (m_IsTaken)
	{
		ImGui::PushStyleColor(ImGuiCol_Text, s_Colors.Warning);
		ImGui::TextUnformatted("There is already an exported game here. It will be replaced.");
		ImGui::PopStyleColor();
	}
	const Modeller& tools = workspace.ModelTools();
	if (tools.IsReady())
		ImGui::TextUnformatted(std::format("{} is not accepted yet. Saving accepts it.", tools.Text().Name).c_str());
	ProblemLine(m_Problem);
	const char* const answers[] = {HasUnsaved(workspace) ? "Save and Export" : "Export", "Cancel"};
	const int answer = Answers(answers, !m_Folder.empty());
	if (answer >= 0)
		ImGui::CloseCurrentPopup();
	EndQuestion();
	if (answer != 0)
		return;
	workspace.ModelTools().Accept();
	if (workspace.ModelTools().IsReady()) // It could not be accepted, and why has been said.
		return;
	if (HasUnsaved(workspace))
		save([this] { m_Pictures = 0; });
	else
		m_Pictures = 0;
}

void ExportQuestion::Export(Workspace& workspace)
{
	m_Pictures = -1;
	const Result<Json> done =
		workspace.Edited.Run("Project.Export", Json::MakeObject({{"Folder", m_Folder}, {"Overwrite", m_IsTaken}}));
	if (!done) // Said where it was asked.
	{
		m_Problem = done.GetError().Describe();
		m_Asks = true;
		return;
	}
	if (KnownProject* const known = workspace.Known())
		known->ExportFolder = m_Folder;
	m_Program = done->Find("Program")->AsString();
	m_Warnings.clear();
	for (const Json& problem : done->Find("Problems")->AsArray())
	{
		const Json* const file = problem.Find("File");
		m_Warnings.push_back((file ? file->AsString() + ": " : std::string()) + problem.Find("Message")->AsString());
	}
	m_Tells = true;
}

void ExportQuestion::DrawOutcome(Workspace& workspace)
{
	if (std::exchange(m_Tells, false))
		ImGui::OpenPopup("exported");
	const std::string title = std::format("{} has been exported", PathToUtf8(PathFromUtf8(m_Program).stem()));
	if (!BeginQuestion("exported", title.c_str(), s_Width))
		return;
	const float width = ImGui::GetContentRegionAvail().x;
	DrawWords(m_Program, s_Colors.Text, width);
	if (!m_Warnings.empty())
	{
		ImGui::Dummy({1, Pixels(4)});
		ImGui::SetNextWindowSizeConstraints({width, 0}, {width, Pixels(s_MostWarnings)});
		ImGui::BeginChild("problems", {width, 0}, ImGuiChildFlags_AutoResizeY);
		for (const std::string& warning : m_Warnings)
			DrawWords(warning, s_Colors.Warning, ImGui::GetContentRegionAvail().x);
		ImGui::Dummy({1, 1}); // Words alone do not make the room that they take.
		ImGui::EndChild();
	}
	const bool canShow = static_cast<bool>(workspace.Dialogs.Reveal);
	constexpr const char* answers[] = {"Show in Explorer", "Close"};
	const int answer = Answers(std::span(answers).subspan(canShow ? 0 : 1));
	if (answer >= 0)
		ImGui::CloseCurrentPopup();
	EndQuestion();
	if (answer == 0 && canShow)
		workspace.Dialogs.Reveal(PathFromUtf8(m_Program));
}

} // namespace Engine::Editor::Ui
