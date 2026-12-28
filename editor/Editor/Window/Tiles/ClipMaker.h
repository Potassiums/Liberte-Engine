#pragma once
// The clips of a sheet, made over its picture in Details. What a drag goes over is a clip at once: it is played below
// the picture, and its frames lie there in a row to be moved, doubled and removed.
#include "Editor/Window/Tiles/SheetView.h"

#include <optional>
#include <string>
#include <vector>

namespace Engine::Editor::Ui
{

class ClipMaker
{
public:
	// The mouse on the picture and what is marked there, between the view's Begin and its End.
	void ChooseOver(
		Workspace& workspace, AssetId texture, const SheetView& view); // Does nothing while a game is played.
	// What is below the picture, as high as it says.
	float HeightOf(Workspace& workspace, AssetId texture, float width) const;
	void Draw(Workspace& workspace, AssetId texture, float width);
	const std::string& Open() const { return m_Open; }

private:
	enum class Drag : uint8_t
	{
		None,
		New,  // Over the picture: a clip of its own,
		More, // or frames for the one that is open.
		Move, // Of frames in the row.
	};

	static std::vector<SpriteClip> ClipsOf(Workspace& workspace, AssetId texture);
	static void Write(
		Workspace& workspace, AssetId texture, const std::vector<SpriteClip>& clips, const std::string& label);
	// Does something to the open clip, as one step.
	template <class Change>
	void ChangeOpen(Workspace& workspace, AssetId texture, const char* label, Change&& change);
	void Follow(Workspace& workspace, AssetId texture); // To another picture, and to what was undone.
	void Take(std::string name);
	void Forget(); // What was chosen and begun in the clip that was open.
	void EndDrag();
	void Make(Workspace& workspace, AssetId texture, std::vector<int> frames);
	void ClickOn(Workspace& workspace, AssetId texture, int frame);
	void MarkFrames(const SheetView& view) const;

	std::vector<ImVec4> PlaceNames(const std::vector<SpriteClip>& clips, float width) const; // Where, and how large.
	void DrawNames(const std::vector<SpriteClip>& clips, float width);
	void DrawPreview(Workspace& workspace, AssetId texture, const SpriteClip& clip, ImVec2 at, float size);
	void DrawSettings(Workspace& workspace, AssetId texture, const SpriteClip& clip, ImVec2 at, float width);
	void DrawRow(Workspace& workspace, AssetId texture, const SpriteClip& clip, float width);
	void UseKeys(Workspace& workspace, AssetId texture);
	void Double(Workspace& workspace, AssetId texture);
	void RemoveChosen(Workspace& workspace, AssetId texture);
	void DrawEventBox(
		Workspace& workspace, AssetId texture, ImVec2 at); // The name of what the chosen frame tells scripts.

	AssetId m_Texture;
	std::string m_Open;             // The clip's name. Empty: none is.
	std::vector<int> m_Chosen;      // Places in the open clip.
	std::optional<int> m_LastPlace; // That was clicked, from where Shift goes on.
	std::optional<int> m_LastFrame; // The same in the picture. Nothing: it goes on from the end of the clip.
	std::optional<int> m_Start;     // The same when it made the clip that is open, if that is taken back.
	int m_LastDrawn = 0;            // The number of the window's picture in which it was.
	Drag m_Drag = Drag::None;
	vec2 m_From{0};               // In the picture's pixels.
	std::vector<int> m_Going;     // Frames under the drag.
	std::optional<int> m_Target;  // Where the frames that are moved would go.
	std::optional<double> m_Rate; // While it is dragged.
	double m_Seconds = 0;         // Of the preview.
	bool m_IsPaused = false;
	std::string m_EventName; // While it is typed.
	std::string m_EventWas;  // Before.
	bool m_AsksForEvent = false;
};

} // namespace Engine::Editor::Ui
