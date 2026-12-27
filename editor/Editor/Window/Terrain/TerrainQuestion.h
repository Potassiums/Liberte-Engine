#pragma once
// What is done to a whole terrain at once: each asks for a few numbers first.
#include "Editor/Window/SettingRows.h"
#include "Editor/Window/Workspace.h"

namespace Engine::Editor::Ui
{

enum class TerrainAction : uint8_t
{
	Import,
	Generate,
	Resize,
	Fill,
	Smooth,
	Flatten,
	Count
};
inline constexpr size_t s_TerrainActionCount = static_cast<size_t>(TerrainAction::Count);

struct TerrainActionText
{
	const char* Name; // Of the button that asks,
	Icon Look;
	const char* Note;
	const char* Title; // and of the question.
	const char* Answer;
	const char* Command;
	const char* Step; // In the history.
	bool MakesOne;    // A terrain, if there is none.
};
const TerrainActionText& TextOf(TerrainAction action);

class TerrainQuestion
{
public:
	void Ask(Workspace& workspace, TerrainAction action);
	void Draw(Workspace& workspace);

private:
	struct Form // Stays as it was when it is asked again.
	{
		std::string File;
		double Lowest = 0, Highest = 100;
		bool Resizes = true, FlipsZ = false, IsBigEndian = false;
		int RawWidth = 0;

		int Seed = 1;
		double Height = 60, Hills = 250;
		double Roughness = 50, Ridges = 30; // Percent.
		bool Adds = false;

		int Blocks[4]{}; // At the west, the east, the north and the south.

		int Layer = 0;
		double SlopeFrom = 0, SlopeTo = 90;
		bool HasHeights = false;
		double HeightFrom = 0, HeightTo = 100;
		double Amount = 100;

		double Smoothing = 4;
		double Level = 0;
	};

	void DrawImport(Workspace& workspace);
	void DrawRows(Workspace& workspace);
	bool IsPossible() const;
	Json Arguments() const;
	bool Do(Workspace& workspace); // False: it was refused, and the question says why.
	bool IsRaw() const;
	void MeasureFile(const Workspace& workspace);

	TerrainAction m_Action = TerrainAction::Import;
	Form m_Form;
	std::string m_Problem;
	bool m_Asks = false;
	ivec2 m_Cells{0}; // Of the terrain, when it was asked.
	double m_Spacing = 1;
	std::pair<std::string, int> m_Measured; // The file and the width it was told, for which the next one was found out.
	std::optional<ivec2> m_FileCells;       // That the terrain would get. None: it cannot be read.
};

} // namespace Engine::Editor::Ui
