#pragma once
// The Terrain Mode: hills, valleys and layers that the mouse makes on a terrain in the viewport. Whatever it does goes
// through the commands that an agent uses as well, and each stroke is one step to undo.
#include "Editor/Window/Tiles/TileTools.h"
#include "Engine/Render/SceneRenderer.h"
#include "Engine/Terrain/Terrain.h"

namespace Engine::Editor::Ui
{

enum class TerrainToolId : uint8_t // In the panel's order.
{
	Raise,
	Lower,
	Smooth,
	Flatten,
	Noise,
	Ramp,
	Paint,
	Count
};
inline constexpr size_t s_TerrainToolCount = static_cast<size_t>(TerrainToolId::Count);

struct TerrainToolText
{
	const char* Name; // Also what Terrain.Sculpt calls it.
	Icon Look;
	ImGuiKey Key;
	const char* Note;
	const char* Step; // In the history.
};
const TerrainToolText& TextOf(TerrainToolId tool);

class TerrainTools
{
public:
	explicit TerrainTools(Workspace& workspace)
		: m_Workspace(workspace)
	{
	}

	bool IsInUse() const;    // Its mode is chosen, and nothing is played.
	bool CanBeUsed() const;  // Not in a flat scene, which is played from its front.
	void Update();           // Once in every picture, before anything is drawn.
	bool UseKeys();          // True: none are left for the rest of the window.
	bool TakesWheel() const; // So the view is not to be moved by it.
	const char* Help() const;

	TerrainToolId Tool() const { return m_Tool; }
	void Choose(TerrainToolId tool) { m_Tool = tool; }
	int Layer() const { return m_Layer; } // From 0.
	void ChooseLayer(int layer);          // To paint with.

	// What only counts for what is being done just now. The rest is TerrainSettings.
	struct Choices
	{
		bool IsLine = false;      // Drawn from one end to the other, and done when the button is let go.
		bool KeepsHeight = false; // Flatten brings the ground to Height, and else to where a stroke begins.
		float Height = 0;
		float SlopeFrom = 0, SlopeTo = 90; // Degrees. Only ground as steep as that is painted.
	};
	Choices Chosen;

	// The one that the panel is about: the one that is selected, or was worked on last, or the first. Null: there is
	// none, and the first stroke makes one.
	EntityId Painted() const;
	// For this place, with this ground or a new one, and beside those that are there already. Null: it was refused,
	// which has been said then.
	EntityId Make(const char* label, vec3 place, AssetId ground = {});
	EntityId PaintedOrNew(const char* label); // In one step with what follows until Workspace::EndDrag.
	void SetMaterial(int layer, AssetId material);

	using Look = TileTools::Look;
	void Use(const Look& look);
	std::vector<RenderLine> Lines(const ViewPicture& seen) const; // The brush, on the ground.
	void DrawOver(const Look& look) const;

private:
	struct Target
	{
		EntityId Terrain; // Null: where the first one will be.
		vec3 Place{0.0f};
	};
	struct Stroke
	{
		TerrainToolId Tool;
		bool Erases, IsLine;
		EntityId Terrain;
		PlacedGround Ground; // As it was when the stroke began, or the brush would creep up what it makes.
		vec3 First;
		std::optional<vec3> Last = {}; // None: the pointer was beside the ground.
	};

	std::vector<EntityId> Terrains(bool isHidden) const;
	std::optional<PlacedGround> PlacedNow(EntityId terrain) const;
	std::optional<Target> TargetAt(const Look& look, ImVec2 pointer) const;
	bool IsCovered(vec3 place, vec3 middle) const; // By something that is drawn at the same height.
	vec3 BesideOthers(vec3 middle, vec2 size) const;
	std::string WhatIsMissing() const; // From the terrains that are shown, if nothing can be done to any of them.
	AssetId GroundToUseAgain() const;

	TerrainToolId ToolNow() const; // With what is held.
	bool Erases() const;
	bool Picks() const;
	void Resize(float times);

	void WorkOn(EntityId terrain);
	void Begin();
	void GoOn();
	void Finish();
	void TakeBack();
	void Pick();
	void Dab(vec3 to, float seconds);
	bool Send(const std::vector<vec3>& points, float amount, bool isSpray); // False: it was refused.
	float AmountOf(TerrainToolId tool, float seconds) const;

	Workspace& m_Workspace;
	TerrainToolId m_Tool = TerrainToolId::Raise;
	int m_Layer = 1;    // A new terrain is of the first one everywhere, so painting that would show nothing.
	EntityId m_Terrain; // That was worked on last.
	std::optional<Target> m_Pointed;
	std::optional<Stroke> m_Stroke;
	bool m_HasTurnedWheel = false; // Since Ctrl is held: it does not pick then.
	int m_Seed = 0;
	double m_SizeChangedAt = -1000;
	struct MadeGround
	{
		AssetId Id;
		std::shared_ptr<const Ground> AsMade;
		uint64_t Scene = 0; // The first state of its history.
	};
	std::optional<MadeGround> m_Made;
};

} // namespace Engine::Editor::Ui
