#include "Engine/Script/ScriptWorld.h"

#include "Engine/Script/ScriptGame.h"

namespace Engine
{

ScriptWorld::ScriptWorld(const ScriptParts& parts, double secondsPerStep, ScriptOptions options)
	: m_Parts(parts),
	  m_SecondsPerStep(secondsPerStep),
	  m_Options(std::move(options))
{
	m_Parts.Scripts = this;
}

ScriptWorld::~ScriptWorld() = default;

ScriptGame& ScriptWorld::Wake()
{
	if (!m_Game)
		m_Game = std::make_unique<ScriptGame>(m_Parts, m_SecondsPerStep, m_Step, m_Options);
	return *m_Game;
}

void ScriptWorld::BeginStep()
{
	if (m_Game)
		m_Game->BeginStep();
}

void ScriptWorld::StepBefore(uint64_t step)
{
	m_Step = step;
	if (!m_Game)
	{
		if (m_Parts.Content.Revision() == m_SeenWorld)
			return;
		m_SeenWorld = m_Parts.Content.Revision();
		if (!m_Parts.Content.HasAny<Scripts>())
			return;
	}
	Wake().StepBefore(step);
}

void ScriptWorld::StepAfter(uint64_t step)
{
	if (m_Game)
		m_Game->StepAfter(step);
}

bool ScriptWorld::Has(Entity entity, std::string_view function) const
{
	return m_Game && m_Game->HasFunction(entity, function);
}

uint64_t ScriptWorld::Run(Entity entity, std::string_view function)
{
	return m_Game || m_Parts.Content.HasAny<Scripts>() ? Wake().RunFunction(entity, function) : 0;
}

bool ScriptWorld::IsRunning(uint64_t run) const
{
	return m_Game && m_Game->IsRunning(run);
}

void ScriptWorld::Stop(uint64_t run)
{
	if (m_Game)
		m_Game->StopRun(run);
}

const std::vector<ScriptProblem>& ScriptWorld::Problems() const
{
	static const std::vector<ScriptProblem> s_None;
	return m_Game ? m_Game->Problems() : s_None;
}

ScriptCounts ScriptWorld::Counts() const
{
	return m_Game ? m_Game->Counts() : ScriptCounts();
}

const std::string& ScriptWorld::Scene() const
{
	return m_Game ? m_Game->Scene() : m_Options.Scene;
}

uint64_t ScriptWorld::ScenesBegun() const
{
	return m_Game ? m_Game->ScenesBegun() : 0;
}

bool ScriptWorld::WantsToQuit() const
{
	return m_Game && m_Game->WantsToQuit();
}

ScriptWorld::Answer ScriptWorld::Evaluate(const std::string& text, EntityId entity)
{
	return Wake().Evaluate(text, entity);
}

} // namespace Engine
