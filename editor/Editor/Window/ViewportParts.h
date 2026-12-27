#pragma once
// What plugins show in the viewport: their lines and faces go into the picture of the scene, and their icons, words and
// handles lie over it. In each picture all of them are asked anew. The mouse is at what they showed the last time.
#include "Editor/Plugin/WindowRegistry.h"
#include "Editor/View/Gizmo.h"
#include "Editor/Window/Workspace.h"
#include "Engine/Render/SceneRenderer.h"

#include <imgui.h>

#include <functional>
#include <map>
#include <unordered_set>

namespace Engine::Editor::Ui
{

class ViewportParts
{
public:
	struct Look
	{
		ViewPicture Seen;
		ImVec2 Low;           // Its corner in the window.
		bool IsFree = false;  // The pointer is over the picture, and nothing else there wants it.
		bool CanDrag = false; // The scene is edited, and with none of the tools that have the mouse for themselves.
	};

	// Whether the pointer is at a handle that it can drag. The engine's own ones leave it alone then: they are larger,
	// and there is room on them beside it.
	bool IsAtHandle(const Look& look) const;
	// What the mouse does with one of them. True: it is at one, so that a click is for nothing else.
	bool Use(Workspace& workspace, const Look& look);
	// All that there is to be seen now.
	void Ask(Workspace& workspace, const Look& look);
	void Forget(); // Instead of both, while nothing of them is shown.
	bool IsHeld() const { return m_Held.has_value(); }

	const Bounds& Reach() const { return m_Reach; } // Around all lines and faces that were shown last.
	void AddTo(RenderOverlay& overlay) const;
	// `isCovered`: whether something else stands there, up to so far from a place in the picture.
	void DrawOver(ImDrawList* list, const Look& look, const std::function<bool(ImVec2 at, float reach)>& isCovered);
	// After it, and after the engine's own handles: what can be dragged lies on top.
	void DrawHandles(Workspace& workspace, ImDrawList* list, const Look& look);
	// One for each, by which it is switched off or tried again.
	void DrawMenuItems(Workspace& workspace);

private:
	friend class PartView;

	struct Spot // Something at which the pointer can be.
	{
		std::string Key;  // Whose it is and its id.
		std::string Name; // For tests.
		vec3 At{0.0f};
		vec2 Point{0.0f}; // In the picture.
		bool IsHandle = false;
		ViewIcon Icon = ViewIcon::None;
		vec3 Color{1.0f};
		std::string Label, Note;
		EntityId Entity;
		bool IsOn = false, IsEnabled = true;
		vec3 Along{0.0f}, Across{0.0f};
	};
	struct Words
	{
		vec2 Point{0.0f};
		std::string Text;
		vec3 Color{1.0f};
	};
	struct Shown
	{
		std::vector<RenderLine> Lines;
		std::vector<RenderFace> Faces;
		std::vector<Spot> Spots;
		std::vector<Words> Texts;
	};
	struct Held // A handle.
	{
		std::string Key;
		vec2 PressedAt{0.0f};          // In the picture.
		int Waits = 0;                 // So many pictures until the drag begins.
		std::optional<GizmoDrag> Drag; // None: it has not begun.
		vec3 Before{0.0f}, Now{0.0f};
		bool HasPulled = false;
		bool IsNew = false;     // Its part is to be told that it is somewhere else,
		bool IsDone = false;    // and that it stays there.
		bool IsSeen = false;    // Its part still has it.
		std::string Part;       // By its id, once it has said that it has it.
		uint64_t StepAfter = 0; // The last step before it. See Workspace::GivenUpDrag.
		bool IsGivenUp = false;
	};
	struct State // Of a part.
	{
		uint64_t Number = 0;
		std::string Problem; // Then it is not asked again until somebody wants that.
	};

	static float ReachOf(const Spot& spot);
	const Spot* SpotAt(vec2 point, bool canDrag) const;
	void BeginDrag(Workspace& workspace, const Look& look);
	void Pull(Workspace& workspace, const Look& look);
	void DrawSpots(ImDrawList* list, const Look& look, bool areHandles) const;
	void DrawSpot(ImDrawList* list, const Spot& spot, ImVec2 at) const;

	Shown m_Shown;
	Bounds m_Reach;
	std::unordered_set<EntityId> m_Selected; // While the parts are asked: that may be often.
	std::map<std::string, State> m_States;
	std::string m_Hot; // The key of what the pointer is at. Empty: it is at none.
	float m_HotFor = 0;
	std::string m_Pressed; // An icon, for a click.
	ImVec2 m_PressedAt;
	std::string m_Clicked; // For this picture only.
	std::optional<Held> m_Held;
};

} // namespace Engine::Editor::Ui
