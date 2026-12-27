#pragma once
// The parts of a Ragdoll in Details, below its other values and in place of its list of Parts: all that were found, not
// only those that somebody changed. A click on one chooses it, here and in the viewport, and shows what can be set.
#include "Editor/View/RagdollFigure.h"
#include "Editor/Window/PropertyRows.h"

namespace Engine::Editor::Ui
{

class RagdollRows
{
public:
	// As ParameterRows::Draw. Only one character at a time has its parts listed: others have other joints.
	size_t Draw(Workspace& workspace, const std::vector<EntityId>& entities, const PropertySource& component,
		PropertyRows& rows, const PropertyRows::Filter& filter, bool isShown = true);
	// How many parts are other than found, or than the prefab has them.
	static size_t CountChanged(const PropertySource& component);

private:
	struct Shown; // What is known while they are drawn.

	void DrawPart(const Shown& shown, size_t part, PropertyRows& rows, const PropertyRows::Filter& filter);
	void DrawHandles(const Shown& shown, size_t part);
	// One that is no part: it was left out, or the skeleton does not have it.
	void DrawOther(const Shown& shown, const RagdollChange& change, PropertyRows& rows);
	void DrawAdding(const Shown& shown, PropertyRows& rows);

	bool m_IsFolded = false;
	std::string m_LastChosen; // Of the picture before: a click in the viewport brings its row into sight.
	std::string m_Words;      // What a joint is searched by.
};

} // namespace Engine::Editor::Ui
