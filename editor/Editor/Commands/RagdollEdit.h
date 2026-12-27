#pragma once
// Changes parts of a Ragdoll. What was found stays found: of each part only what is other than that is kept, so
// whatever is found better tomorrow, or in a new version of the model, still counts for the rest.
#include "Engine/Physics/RagdollShape.h"

#include <functional>
#include <span>

namespace Engine::Editor
{

class RagdollEdit
{
public:
	// `measure`: what a figure is with these changes. See FindRagdoll.
	using Measure = std::function<Result<std::shared_ptr<const RagdollShape>>(const std::vector<RagdollChange>&)>;

	static Result<RagdollEdit> Begin(std::vector<RagdollChange> changes, Measure measure);

	// `values`: fields of RagdollPartValues by their paths, as for SetFields. `onBothSides`: the part across from it in
	// the body gets the same, mirrored. One in the middle has none across, which is no mistake.
	Result<void> Set(const std::string& joint, const Json& values, bool onBothSides);
	// As it was found. `fields`: only these; none: all that there is of it, also for a joint that is not there anymore.
	Result<void> Reset(const std::string& joint, std::span<const std::string> fields, bool onBothSides);
	Result<void> ResetAll(std::span<const std::string> fields); // The same of all parts.

	const std::vector<RagdollChange>& Changes() const { return m_Changes; }
	const RagdollShape& Shape() const { return *m_Shape; }

private:
	RagdollEdit(std::vector<RagdollChange> changes, Measure measure)
		: m_Changes(std::move(changes)),
		  m_Measure(std::move(measure))
	{
	}
	static Result<void> CheckFields(std::span<const std::string> fields);
	Result<void> Refresh();
	Json& ValuesFor(const std::string& joint);
	void DropEmpty();

	Result<size_t> FindJoint(const std::string& joint) const;   // In the skeleton.
	Result<std::string> Across(const std::string& joint) const; // Empty: it is in the middle.
	Result<void> SetStructure(const std::string& joint, const Json& values);
	Result<void> SetNumbers(const std::string& joint, const Json& values);
	Result<void> Restore(const std::string& joint, std::span<const std::string> fields);
	void KeepDifferences(const std::string& joint);
	RagdollPartValues Mirrored(size_t from, size_t to) const; // Of these parts.

	std::vector<RagdollChange> m_Changes;
	Measure m_Measure;
	std::shared_ptr<const RagdollShape> m_Shape;
};

// The names of the fields that are other than they were found, in their order.
std::vector<std::string> ChangedFields(const RagdollChange& change);
// How far it bends does not count for the first part: it hangs on nothing.
bool IsBend(std::string_view field);

} // namespace Engine::Editor
