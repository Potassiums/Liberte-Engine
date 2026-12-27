#pragma once
// What the panel of a plugin is drawn with, or its part of Details: PanelView, made of what all other panels are made
// of. It remembers what is folded, scrolled or typed there from one picture to the next. Everything in it may be left
// by an exception of the plugin, so nothing of Dear ImGui is left open around a call into it.
#include "Editor/PluginApi/PanelView.h"
#include "Editor/Window/PanelPictures.h"
#include "Editor/Window/PropertyRows.h"
#include "Editor/Window/SettingRows.h"

#include <unordered_map>
#include <unordered_set>

namespace Engine::Editor::Ui
{

class PanelParts final : public PanelView
{
public:
	explicit PanelParts(Workspace& workspace)
		: m_Workspace(workspace)
	{
	}

	enum class Room : uint8_t
	{
		Panel, // All of a window.
		Rows,  // Among the rows of others: as much as it needs, and there is no end to fill.
	};
	// Draws all of it, and hands on what it wants to have run. What goes wrong is told: then it runs nothing, because
	// it was not done with thinking. `id`: whose it is.
	Result<void> Draw(const std::string& id, const std::function<EditorHost&()>& host, Room room,
		const std::function<Result<void>()>& draw);
	PanelPictures& Pictures() { return m_Pictures; }

	EditorHost& Host() override;
	void Run(std::string_view command, const Json& arguments) override;
	bool IsPlaying() const override { return m_Workspace.IsPlaying(); }
	void DrawAgainIn(double seconds) override { m_Workspace.DrawAgainIn(std::max(0.0, seconds)); }

	bool Section(std::string_view id, std::string_view label, ViewIcon icon, std::string_view remark) override;
	void SideBySide(int count, float last) override;

	void Text(std::string_view text, TextTone tone) override;
	void Value(std::string_view label, std::string_view value, std::string_view note) override;
	void Progress(std::string_view label, double share, std::string_view text) override;
	void Nothing(ViewIcon icon, std::string_view text, std::string_view more) override;
	bool Picture(std::string_view id, const Image& image, float height) override;

	bool Button(std::string_view id, std::string_view label, const ViewButton& look) override;
	bool CheckBox(std::string_view id, std::string_view label, bool& isOn, const ViewField& look) override;
	ViewEdit TextField(std::string_view id, std::string_view label, std::string& text, const ViewField& look) override;
	bool Choice(std::string_view id, std::string_view label, int& index, std::span<const std::string> names,
		const ViewField& look) override;
	ViewEdit Color(std::string_view id, std::string_view label, vec3& color, const ViewField& look) override;
	ViewEdit Color(std::string_view id, std::string_view label, vec4& color, const ViewField& look) override;
	bool Search(std::string_view id, std::string& words, std::string_view hint) override;
	ViewPick List(std::string_view id, size_t count, const std::function<ViewEntry(size_t)>& entry,
		std::optional<size_t>& chosen, int rows) override;
	ViewPick Tree(std::string_view id, const std::function<std::vector<uint64_t>(uint64_t)>& children,
		const std::function<ViewEntry(uint64_t)>& entry, uint64_t& chosen, int rows) override;

protected:
	ViewEdit DrawNumber(
		std::string_view id, std::string_view label, double& value, const ViewNumber& look, bool isWhole) override;
	ViewFields DrawFields(std::string_view id, const Type& type, void* value, bool isEnabled) override;

private:
	void Begin();
	void End();
	struct Cell // Where one part lies: over the whole width, or beside others.
	{
		float Left = 0, Right = 0, Top = 0;
		bool IsAlone = true;
		float Width() const { return Right - Left; }
	};
	struct ListState
	{
		std::optional<uint64_t> Revealed;  // What was chosen when it was last scrolled to.
		std::unordered_set<uint64_t> Open; // Of a tree.
	};
	struct TreeLine
	{
		uint64_t Number = 0;
		int Depth = 0;
	};

	// The same id for the same part in every picture, and never one for two of them.
	std::string Named(std::string_view id);
	Cell BeginCell();
	void EndCell(const Cell& cell, float height);
	void EndSideBySide(); // Also if some of them never came.
	// A row with a name at its left. `draw`: with what SettingRows wants to know of it.
	void Row(std::string_view id, std::string_view label, const ViewField& look,
		const std::function<void(const char* name, const RowLook& look)>& draw);
	float HeightOfList(const Cell& cell, int rows);
	std::vector<TreeLine> LinesOf(
		const std::function<std::vector<uint64_t>(uint64_t)>& children, const ListState& state) const;

	Workspace& m_Workspace;
	const std::function<EditorHost&()>* m_Host = nullptr; // Only while it is drawn.
	Room m_Room = Room::Panel;
	std::vector<std::pair<std::string, Json>> m_Asked;

	std::unordered_map<std::string, int> m_Names; // Of the parts of this picture, and how often each was wanted.
	std::optional<float> m_NamesTop;              // Where the first row with a name at its left is.
	bool m_IsFull = false;                        // A list takes all that was left of the panel.
	struct
	{
		int Count = 0; // 0: they lie below each other.
		int Index = 0;
		float Last = 0, Top = 0, Bottom = 0;
	} m_Beside;

	SettingRows m_Rows;
	PropertyRows m_Fields;
	PanelPictures m_Pictures;
	std::unordered_set<std::string> m_Folded;
	std::unordered_map<std::string, ListState> m_Lists;
};

Icon IconOf(ViewIcon icon);
// What went wrong, in the place of what should be there. True: it is to be tried again.
bool DrawProblem(const std::string& problem);

} // namespace Engine::Editor::Ui
