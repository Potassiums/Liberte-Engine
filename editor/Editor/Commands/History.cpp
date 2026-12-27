#include "Editor/Commands/History.h"

namespace Engine::Editor
{

void History::Add(std::string label, ChangeList changes, const std::string& mergeKey, std::vector<EntityId> selected,
	std::string about)
{
	changes.RemoveUnchanged();
	if (changes.IsEmpty())
		return;
	m_Steps.resize(m_Position);
	const uint64_t state = changes.TouchesScene() ? ++m_LastState : State();
	if (!mergeKey.empty() && m_Position > 0 && m_Steps.back().MergeKey == mergeKey)
	{
		m_Steps.back().Changes.Append(std::move(changes));
		m_Steps.back().State = state;
		m_Steps.back().Changes.RemoveUnchanged();
		if (m_Steps.back().Changes.IsEmpty()) // Dragged there and back again: nothing was done.
		{
			m_Steps.pop_back();
			m_Position--;
		}
		else
		{
			m_Steps.back().LargeBytes = m_Steps.back().Changes.LargeBytes();
			MakeRoom();
		}
		return;
	}
	m_Steps.push_back({std::move(label), std::move(about), std::move(changes), mergeKey, state, ++m_LastNumber,
		std::move(selected), {}});
	m_Steps.back().LargeBytes = m_Steps.back().Changes.LargeBytes();
	m_Position++;
	MakeRoom();
}

void History::MakeRoom()
{
	size_t bytes = 0, first = m_Steps.size();
	while (first > 0 && m_Steps.size() - first < MostSteps)
	{
		bytes += m_Steps[first - 1].LargeBytes;
		if (bytes > MostBytes && first < m_Steps.size())
			break;
		first--;
	}
	if (first == 0)
		return;
	m_FirstState = m_Steps[first - 1].State;
	m_Steps.erase(m_Steps.begin(), m_Steps.begin() + static_cast<ptrdiff_t>(first));
	m_Position -= first;
}

void History::EndMerging()
{
	if (m_Position > 0)
		m_Steps[m_Position - 1].MergeKey.clear();
}

void History::GiveUp(
	const Document& document, const std::string& mergeKey, uint64_t after, std::vector<EntityId>& selected)
{
	if (mergeKey.empty() || m_Position == 0 || m_Steps[m_Position - 1].MergeKey != mergeKey ||
		NumberAt(m_Position - 1) != after)
		return;
	Undo(document, selected);
	m_Steps.resize(m_Position);
}

void History::Clear()
{
	m_Steps.clear();
	m_Position = 0;
	m_FirstState = ++m_LastState;
}

void History::Undo(const Document& document, std::vector<EntityId>& selected)
{
	assert(CanUndo());
	EndMerging();
	Step& step = m_Steps[--m_Position];
	step.Changes.Undo(document);
	step.SelectedAfter = std::exchange(selected, step.SelectedBefore);
}

void History::Redo(const Document& document, std::vector<EntityId>& selected)
{
	assert(CanRedo());
	const Step& step = m_Steps[m_Position++];
	step.Changes.Redo(document);
	selected = step.SelectedAfter;
}

} // namespace Engine::Editor
