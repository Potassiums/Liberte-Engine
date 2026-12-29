#include "Editor/Light/LightBaking.h"

#include "Editor/Session.h"
#include "Engine/Core/File.h"
#include "Engine/Core/Log.h"
#include "Engine/Render/GlobalIllumination.h"

#include <algorithm>
#include <chrono>
#include <format>
#include <thread>

namespace Engine::Editor
{

LightBaking::LightBaking(Session& session)
	: m_Session(session)
{
}

LightBaking::~LightBaking() = default;

Result<LightBaking::Job> LightBaking::Plan(EntityId box, const std::string& path, const std::deque<Job>& before) const
{
	const World& world = m_Session.Scene();
	const Entity entity = world.Find(box);
	if (entity == Entity::None)
		return Error{std::format("there is no entity with the id {}", box.ToText())};
	const GlobalIllumination* light = world.TryGet<GlobalIllumination>(entity);
	if (!light)
		return Error{std::format("\"{}\" has no GlobalIllumination", world.NameOf(entity))};
	const auto isTaken = [&](const std::filesystem::path& file)
	{ return std::ranges::any_of(before, [&](const Job& job) { return job.File == file && job.Box != box; }); };

	// A copy of a box shows the same file. It gets one of its own, or the other one would show the light of this place.
	bool isShared = false;
	world.Each<GlobalIllumination>(
		[&](Entity other, const GlobalIllumination& its)
		{
			const auto job = std::ranges::find(before, world.IdOf(other), &Job::Box);
			isShared |= other != entity && its.Baked == light->Baked &&
						(job == before.end() || job->Shown == light->Baked); // Else it is about to get another one.
		});
	std::string wanted = path;
	// What a plugin provides lies in no file that could be written.
	if (const AssetEntry* entry = light->Baked && !isShared ? m_Session.Assets().Find(light->Baked) : nullptr;
		wanted.empty() && entry && entry->Provider.empty())
		wanted = entry->Path;
	std::filesystem::path file;
	if (wanted.empty())
	{
		const std::filesystem::path scene =
			m_Session.ScenePath().empty() ? m_Session.ProjectFolder() / "Scene" : m_Session.ScenePath();
		const std::string stem =
			std::format("{} {}", PathToUtf8(scene.stem()), FileNameFrom(world.NameOf(entity), "Light"));
		std::error_code code;
		int number = 1;
		do
			file = scene.parent_path() / PathFromUtf8(stem + (number > 1 ? std::format(" {}", number) : std::string()) +
													  s_BakedLightExtension);
		while (number++ < 10000 && (std::filesystem::exists(file, code) || isTaken(file)));
	}
	else
	{
		Result<std::filesystem::path> place = m_Session.PlaceOfFile(wanted);
		if (!place)
			return place.GetError();
		file = place.Take();
		if (file.extension() != s_BakedLightExtension)
			return Error{std::format("the name of a baked light file has to end in {}", s_BakedLightExtension), wanted};
		if (isTaken(file))
			return Error{"another box is being baked into this file", wanted};
	}
	const AssetEntry* const now = m_Session.Assets().FindFile(m_Session.NameFile(file));
	return Job{box, file, now ? now->Id : AssetId()};
}

Result<std::vector<std::string>> LightBaking::Begin(std::span<const EntityId> boxes, const std::string& path)
{
	if (!m_Session.Project())
		return Error{std::string(NoProjectIsOpen)};
	std::deque<Job> jobs = m_Jobs;
	std::vector<std::string> files;
	bool isFirstAnother = false;
	for (const EntityId box : boxes)
	{
		Result<Job> job = Plan(box, path, jobs);
		if (!job)
			return job.GetError();
		files.push_back(m_Session.NameFile(job->File));
		const auto same = std::ranges::find(jobs, box, &Job::Box);
		// What is baked already or is on its way is of the scene as it was before.
		isFirstAnother |= same == jobs.begin();
		if (same != jobs.end())
			*same = job.Take();
		else
			jobs.push_back(job.Take());
	}
	const Result<SceneRenderer*> renderer = m_Session.Renderer();
	if (!renderer)
		return renderer.GetError();
	if (!(*renderer)->CanTraceRays() && !boxes.empty())
		return LightBaker::Begin(**m_Session.Card(), **renderer, m_Session.Scene(), boxes.front()).GetError();
	if (isFirstAnother)
		BeginAnew();
	m_Jobs = std::move(jobs);
	return files;
}

void LightBaking::Cancel()
{
	m_Jobs.clear();
	BeginAnew();
}

void LightBaking::Cancel(EntityId box)
{
	const auto job = std::ranges::find(m_Jobs, box, &Job::Box);
	if (job == m_Jobs.end())
		return;
	if (job == m_Jobs.begin())
		BeginAnew();
	m_Jobs.erase(job);
}

void LightBaking::BeginAnew()
{
	m_Baker.reset();
	if (m_Packing.valid())
		m_Abandoned.push_back(std::move(m_Packing));
	m_Packed.reset();
}

bool LightBaking::IsWaiting() const
{
	return m_Packed && (m_Session.Game() || m_Session.OpenGroups() > 0 || m_IsHeld);
}

std::optional<float> LightBaking::ShareOf(EntityId box) const
{
	const auto job = std::ranges::find(m_Jobs, box, &Job::Box);
	if (job == m_Jobs.end())
		return {};
	if (job != m_Jobs.begin())
		return 0.0f;
	return m_Packed || m_Packing.valid() ? 1.0f : m_Baker ? m_Baker->Share() : 0.0f;
}

Result<bool> LightBaking::Step()
{
	const Job& job = m_Jobs.front();
	if (m_Packed)
	{
		const std::vector<std::byte> bytes = std::move(*m_Packed);
		m_Packed.reset();
		if (const Result<void> kept = Keep(bytes); !kept)
			return kept.GetError();
		return true;
	}
	if (m_Packing.valid())
	{
		if (m_Packing.wait_for(std::chrono::seconds(0)) == std::future_status::ready)
			m_Packed = m_Packing.get();
		return false;
	}
	if (!m_Baker)
	{
		const World& world = m_Session.Scene();
		const Entity entity = world.Find(job.Box);
		if (entity == Entity::None || !world.Has<GlobalIllumination>(entity))
			return Error{"the box no longer exists"};
		// Materials are to be what they will be.
		m_Session.Shaders().Poll();
		if (m_Session.Shaders().IsBusy())
			return false;
		Result<std::unique_ptr<LightBaker>> baker =
			LightBaker::Begin(**m_Session.Card(), **m_Session.Renderer(), world, job.Box);
		if (!baker)
			return baker.GetError();
		m_Baker = baker.Take();
	}
	const Result<bool> isDone = m_Baker->Step();
	if (!isDone)
		return isDone.GetError();
	if (*isDone)
	{
		m_Packing = std::async(std::launch::async, [light = m_Baker->Take()] { return WriteBakedLight(light); });
		m_Baker.reset();
	}
	return false;
}

Result<void> LightBaking::Keep(const std::vector<std::byte>& bytes)
{
	const Job& job = m_Jobs.front();
	const World& world = m_Session.Scene();
	const Entity entity = world.Find(job.Box);
	if (entity == Entity::None || !world.Has<GlobalIllumination>(entity))
		return Error{"the box no longer exists"};
	std::filesystem::path file = job.File;
	if (const AssetEntry* shown = job.Shown ? m_Session.Assets().Find(job.Shown) : nullptr)
		if (const Result<std::filesystem::path> place = m_Session.PlaceOfFile(shown->Path); place)
			file = *place;
	const std::string path = m_Session.NameFile(file);
	if (const Result<void> written = WriteFile(file, bytes); !written)
		return written.GetError();
	m_Session.Assets().Refresh();
	const AssetEntry* const entry = m_Session.Assets().FindFile(path);
	if (!entry)
		return Error{"was written, but is not a valid asset", path};
	Log::Info("Light", "Baked the light of \"{}\" into {}", world.NameOf(entity), path);
	if (world.TryGet<GlobalIllumination>(entity)->Baked == entry->Id)
		return {}; // The same file with something else in it.
	const Result<Json> shown = m_Session.Run("Component.Set",
		Json::MakeObject({{"Entities", Json::MakeArray({job.Box.ToText()})}, {"Component", "GlobalIllumination"},
			{"Values", Json::MakeObject({{"Baked", entry->Id.ToText()}})}}),
		{.Label = "Bake light"});
	return shown ? Result<void>() : shown.GetError();
}

void LightBaking::Poll()
{
	std::erase_if(m_Abandoned, [](const std::future<std::vector<std::byte>>& packing)
		{ return packing.wait_for(std::chrono::seconds(0)) == std::future_status::ready; });
	// The scene stays as it is while it is played and while somebody has a group open.
	if (m_Jobs.empty() || IsWaiting())
		return;
	const Result<bool> isDone = Step();
	if (isDone && !*isDone)
		return;
	if (!isDone)
	{
		m_Failure = isDone.GetError();
		Log::Error("Light", "The light could not be baked. {}", m_Failure->Describe());
	}
	m_Jobs.pop_front();
	BeginAnew();
}

Result<void> LightBaking::Finish()
{
	m_Failure.reset();
	m_IsHeld = false;
	while (!m_Jobs.empty() && !m_Failure)
	{
		Poll();
		std::this_thread::sleep_for(std::chrono::microseconds(200));
	}
	return m_Failure ? Result<void>(*m_Failure) : Result<void>();
}

} // namespace Engine::Editor
