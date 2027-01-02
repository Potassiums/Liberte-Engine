#pragma once
#include "Engine/Assets/AssetDatabase.h"
#include "Engine/Render/CompressedTexture.h"

#include <atomic>
#include <chrono>
#include <list>
#include <map>
#include <thread>

namespace Engine::Editor
{

// The renderer, Details and export request copies. Looking at a report never starts work.
class TextureMaker final : public CompressedTextures
{
public:
	explicit TextureMaker(AssetDatabase& assets)
		: m_Assets(assets)
	{
	}
	~TextureMaker() override;
	Answer Find(TextureCopy copy) override;
	uint64_t Revision() const override { return m_Revision; }
	void Poll();
	void Finish();
	bool IsBusy() const { return !m_Jobs.empty(); }

	struct Report
	{
		State Is = State::None;
		TextureDescription Description;
		std::string Note;
		bool WasEncoded = false;
	};
	Report Of(TextureCopy copy) const;

private:
	struct Entry
	{
		uint32_t Version = 0;
		Report Status;
	};
	struct Job
	{
		TextureCopy Copy;
		uint32_t Version = 0;
		std::filesystem::path Path, Temporary;
		std::shared_ptr<const Texture> Source;
		std::unique_ptr<AssetFile> File;
		std::optional<AssetPart> Part;
		Report Status;
		std::atomic<bool> Done = false;
		std::jthread Thread;
		~Job();
	};
	static Result<void> Prepare(Job& job);
	void Collect(bool finish);
	void Begin(bool finish);
	void Clean();

	AssetDatabase& m_Assets;
	std::map<TextureCopy, Entry> m_Entries;
	std::list<Job> m_Jobs;
	uint64_t m_SeenAssets = 0;
	uint64_t m_Revision = 1;
	bool m_HasNews = false;
	std::chrono::steady_clock::time_point m_LastChange;
};

} // namespace Engine::Editor
