#pragma once
// What a plugin adds to the panel Details: rows of its own below those of a component, or below what is said of an
// asset.
#include "Editor/PluginApi/PanelView.h"
#include "Engine/Core/Id.h"
#include "Engine/PluginApi/WorldAccess.h"

namespace Engine::Editor
{

struct DetailsPartText
{
	std::string_view Id; // Letters and digits: "Swing". Everywhere else it is called "<plugin>/Swing".
	// One of these two: below the fields of this component, "Transform" or "example.buoys/Buoy", or below what can be
	// set of an asset of this kind, "Texture" or "example.buoys/Wave". If another plugin brings the component, that one
	// has to be among those that this one requires.
	std::string_view Component = {};
	std::string_view AssetKind = {};
};

struct DetailsSubject // What is selected.
{
	const WorldView& World;                  // Where the entities are: while a game is played that of the game.
	std::span<const EntityId> Entities = {}; // All of them have the component. The main one is the last.
	AssetId Asset = {};
};

// Draws one part. EditorRegistrar::AddDetailsPart takes it.
class DetailsPart
{
public:
	virtual ~DetailsPart() = default;
	// In every picture in which it can be seen. What it throws ends it until somebody tries it again. It lies among
	// other rows: a list without a number of rows is a few rows high here, and all of it is greyed out while a game is
	// played. Only view.Run changes anything: EditorHost::Run refuses everything but queries here.
	virtual void Draw(PanelView& view, const DetailsSubject& subject) = 0;
};

} // namespace Engine::Editor
