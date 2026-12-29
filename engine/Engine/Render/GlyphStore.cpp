#include "Engine/Render/GlyphStore.h"

#include "Engine/Interface/Emojis.h"
#include "Engine/Interface/GlyphPicture.h"

#include <algorithm>
#include <bit>

namespace Engine
{

namespace
{

size_t ToMultipleOf4(size_t number)
{
	return (number + 3) / 4 * 4;
}

} // namespace

size_t GlyphStore::HashKey::operator()(const Key& key) const
{
	uint64_t hash = uint64_t(key.Font) << 34 ^ uint64_t(key.Glyph) << 2 ^ key.Quarter;
	hash = (hash ^ std::bit_cast<uint32_t>(key.Size)) * 0x9e3779b97f4a7c15u;
	hash = (hash ^ hash >> 29 ^ std::bit_cast<uint32_t>(key.Outline)) * 0x9e3779b97f4a7c15u;
	return static_cast<size_t>(hash ^ hash >> 32);
}

void GlyphStore::Begin()
{
	m_Picture++;
	if (m_Pixels.size() <= m_Limit)
		return;
	const auto isOld = [&](const Entry& entry) { return entry.LastUse + s_KeptPictures < m_Picture; };
	std::erase_if(m_Glyphs, [&](const auto& glyph) { return isOld(glyph.second); });
	// The others move up to close the gaps, in their order.
	std::vector<Entry*> kept;
	for (auto& [key, entry] : m_Glyphs)
		kept.push_back(&entry);
	std::ranges::sort(kept, {}, [](const Entry* entry) { return entry->Glyph.First; });
	size_t end = 0;
	for (Entry* entry : kept)
	{
		std::copy_n(
			m_Pixels.begin() + entry->Glyph.First, entry->Bytes, m_Pixels.begin() + static_cast<ptrdiff_t>(end));
		entry->Glyph.First = static_cast<uint32_t>(end);
		end = ToMultipleOf4(end + entry->Bytes);
	}
	m_Pixels.resize(end);
	m_Written = 0;
	m_Limit = std::max(s_Plenty, end * 2);
	std::erase_if(m_Fonts,
		[&](const auto& font)
		{
			return std::ranges::none_of(
				m_Glyphs, [&](const auto& glyph) { return glyph.first.Font == font.second.Number; });
		});
}

void GlyphStore::Keep(Entry& entry, ivec2 corner, uvec2 size, std::span<const uint8_t> pixels)
{
	const size_t first = ToMultipleOf4(m_Pixels.size());
	if (first + pixels.size() >= size_t(1) << 30) // More than any card would take.
		return;
	m_Pixels.resize(first);
	m_Pixels.insert(m_Pixels.end(), pixels.begin(), pixels.end());
	entry.Glyph = {corner, size, static_cast<uint32_t>(first)};
	entry.Bytes = pixels.size();
}

GlyphOnCard GlyphStore::Get(
	const std::shared_ptr<const Font>& font, uint32_t glyph, float size, uint32_t quarter, float outline)
{
	KnownFont& known = m_Fonts[font.get()];
	if (!known.Font)
		known = {font, m_NextFont++};
	Entry& entry = m_Glyphs[{known.Number, glyph, size, outline, quarter}];
	if (entry.LastUse == 0)
	{
		const GlyphPicture picture =
			DrawGlyph(font->OutlineOf(glyph), size, vec2(static_cast<float>(quarter) / 4, 0), outline);
		Keep(entry, picture.Corner, picture.Size, picture.Pixels);
	}
	entry.LastUse = m_Picture;
	return entry.Glyph;
}

GlyphOnCard GlyphStore::GetEmoji(uint32_t number, uint32_t side)
{
	Entry& entry = m_Glyphs[{.Font = Key::s_Emojis, .Glyph = number, .Size = static_cast<float>(side)}];
	if (entry.LastUse == 0)
		Keep(entry, ivec2(0), uvec2(side), Scaled(EmojiPicture(number), side, side).Pixels);
	entry.LastUse = m_Picture;
	return entry.Glyph;
}

void GlyphStore::Write(nvrhi::IDevice* device, nvrhi::ICommandList* commands)
{
	if (!m_Buffer || m_Pixels.size() > m_Capacity)
	{
		m_Capacity = std::bit_ceil(std::max(m_Pixels.size(), size_t(1) << 18));
		m_Buffer = device->createBuffer(nvrhi::BufferDesc()
				.setByteSize(m_Capacity)
				.setStructStride(sizeof(uint32_t))
				.setDebugName("Letters")
				.enableAutomaticStateTracking(nvrhi::ResourceStates::ShaderResource));
		m_Written = 0;
	}
	if (m_Written == m_Pixels.size())
		return;
	// In whole numbers of four bytes, of which the first and the last may be there in part.
	const size_t first = m_Written / 4 * 4;
	std::vector<uint8_t> bytes(m_Pixels.begin() + static_cast<ptrdiff_t>(first), m_Pixels.end());
	bytes.resize(ToMultipleOf4(bytes.size()));
	commands->writeBuffer(m_Buffer, bytes.data(), bytes.size(), first);
	m_Written = m_Pixels.size();
}

} // namespace Engine
