#pragma once
// Which parts of a world are many sprites one after the other and nothing else. Those are read by several threads at
// once, and the rest by one.
#include <cstdint>
#include <functional>
#include <vector>

namespace Engine
{

class World;
struct SpriteRenderer;
struct Transform;

class SpriteStretches
{
public:
	struct Entry
	{
		const Transform* Place = nullptr;
		const SpriteRenderer* Sprite = nullptr;
	};
	struct Batch // For one thread.
	{
		uint32_t First = 0, End = 0; // In the outline of the world.
		uint32_t Lowest = 0;         // The smallest depth from the beginning of the stretch to that of the batch.
		uint32_t SpritesBefore = 0;  // In the stretch.
	};
	struct Stretch
	{
		uint32_t First = 0, End = 0;
		uint32_t Lowest = 0; // The smallest depth in it.
		uint32_t Sprites = 0;
		uint32_t FirstBatch = 0, EndBatch = 0;
	};
	static constexpr uint32_t BatchSize = 1024; // Anything shorter is no stretch.

	// Looks for them anew if an entity or a component has come or gone since the last time. `isPlain` is asked by
	// several threads: whether nothing of this entity matters besides its place and its sprite.
	void Follow(const World& world, const std::function<bool(uint32_t entry)>& isPlain);
	const std::vector<Stretch>& All() const { return m_Stretches; } // In the order of the outline.
	const std::vector<Batch>& Batches() const { return m_Batches; }
	const Entry& At(uint32_t entry) const { return m_Entries[entry]; } // Only of what is in a stretch.

private:
	uint64_t m_World = 0, m_Revision = 0;
	std::vector<Entry> m_Entries;
	std::vector<uint8_t> m_IsPlain;
	std::vector<Stretch> m_Stretches;
	std::vector<Batch> m_Batches;
};

} // namespace Engine
