#include "Engine/Render/InterfacePainter.h"

#include "Engine/Math/Color.h"

#include <algorithm>
#include <cmath>

#include "Shaders/InterfaceDrawingItemPixel.h"
#include "Shaders/InterfaceDrawingItemVertex.h"

namespace Engine
{

static_assert(sizeof(Shaders::InterfaceItem) == 96 && sizeof(Shaders::InterfaceClip) == 48);

namespace
{

constexpr float LargestLetter = 512; // Pixels. Larger ones are that one, enlarged.

bool IsPlainPlace(const FlatPlace& place) // Not turned and not mirrored.
{
	return place.IsUpright() && place.X.x > 0 && place.Y.y > 0;
}

// The same place, but with its edges on whole pixels, so that they are sharp and what lies side by side leaves no gap.
// There is always at least one pixel of it.
FlatPlace OnWholePixels(const FlatPlace& place, vec2 size)
{
	if (!IsPlainPlace(place) || size.x <= 0 || size.y <= 0)
		return place;
	const vec2 low = glm::floor(place.At + 0.5f), high = glm::max(glm::floor(place(size) + 0.5f), low + 1.0f);
	const vec2 scale = (high - low) / size;
	return {vec2(scale.x, 0), vec2(0, scale.y), low};
}

vec2 LengthsOf(const FlatPlace& place)
{
	return {glm::length(place.X), glm::length(place.Y)};
}

float AroundOf(const Picture& picture) // How much of its border lies around it.
{
	const float share = static_cast<float>(picture.BorderPlace) * 0.5f;
	return std::max(picture.Border, 0.0f) * share;
}

// To the numbers of a screen, and also above 1, where a picture can still get brighter by it.
uvec2 PackForScreen(const vec4& light)
{
	const vec3 color = ToSrgb(vec3(glm::max(light, vec4(0))));
	return PackHalves(vec4(color, light.a));
}

} // namespace

bool InterfacePainter::Area::Touches(const Area& other) const
{
	return Low.x < other.High.x && other.Low.x < High.x && Low.y < other.High.y && other.Low.y < High.y;
}

Result<void> InterfacePainter::Create(nvrhi::IDevice* device)
{
	m_Device = device;
	m_Vertex = MakeShader(device, nvrhi::ShaderType::Vertex, {"ItemVertex", s_InterfaceDrawingItemVertex});
	m_Pixel = MakeShader(device, nvrhi::ShaderType::Pixel, {"ItemPixel", s_InterfaceDrawingItemPixel});
	using Item = nvrhi::BindingLayoutItem;
	m_Layout = device->createBindingLayout(nvrhi::BindingLayoutDesc()
			.setVisibility(nvrhi::ShaderType::AllGraphics)
			.addItem(Item::PushConstants(0, sizeof(Shaders::InterfacePush)))
			.addItem(Item::StructuredBuffer_SRV(1))
			.addItem(Item::StructuredBuffer_SRV(2))
			.addItem(Item::StructuredBuffer_SRV(3))
			.addItem(Item::StructuredBuffer_SRV(4))
			.addItem(Item::Sampler(0).setSize(Shaders::SamplerCount)));
	if (!m_Vertex || !m_Pixel || !m_Layout)
		return Error{"the graphics card did not accept the shaders for the interface"};
	return {};
}

void InterfacePainter::Gather(std::span<const InterfaceLayout> layouts, RenderAssets& assets)
{
	m_Items.clear();
	m_Clips.clear();
	m_Areas.clear();
	m_Runs.clear();
	m_Glyphs.Begin();
	for (const InterfaceLayout& layout : layouts)
	{
		m_ClipOf.assign(layout.Boxes.size(), -1);
		m_Runs.push_back({Items(), 0, {layout.CutLow, layout.CutHigh}});
		size_t canvas = 0;
		const auto addGrounds = [&](size_t end) // Of the Canvases whose boxes begin before that one.
		{
			for (; canvas < layout.Canvases.size() && layout.Canvases[canvas].First < end; canvas++)
				AddGround(layout.Canvases[canvas], assets);
		};
		for (size_t i = 0; i < layout.Boxes.size(); i++)
		{
			addGrounds(i + 1);
			const BoxPlace& box = layout.Boxes[i];
			if (!box.IsShown || box.Tint.a <= 0)
				continue;
			if (box.Component->Clips)
				AddClip(layout, i);
			if (box.Fill)
				AddPicture(box, OnWholePixels(box.Place, box.Size), assets);
			if (box.Field)
				AddField(box, assets);
			else if (box.Text)
				AddLabel(box);
		}
		addGrounds(layout.Boxes.size() + 1); // Those with nothing on them.
		Run& run = m_Runs.back();
		run.Count = Items() - run.First;
		if (run.Count == 0)
			m_Runs.pop_back();
	}
}

int InterfacePainter::ClipFor(const BoxPlace& box) const
{
	return m_FieldClip >= 0 ? m_FieldClip : box.Clip >= 0 ? m_ClipOf[static_cast<size_t>(box.Clip)] : -1;
}

const InterfacePainter::Area& InterfacePainter::SeenOf(const BoxPlace& box) const
{
	const int clip = ClipFor(box);
	return clip >= 0 ? m_Areas[static_cast<size_t>(clip)] : m_Runs.back().Cut;
}

void InterfacePainter::AddGround(const CanvasPlace& canvas, RenderAssets& assets)
{
	if (!canvas.Component || canvas.Component->Color.a <= 0)
		return;
	const Picture ground{.Color = canvas.Component->Color};
	AddPicture({.Size = canvas.Room, .Fill = &ground}, OnWholePixels(canvas.Place, canvas.Room), assets);
}

void InterfacePainter::AddClip(const InterfaceLayout& layout, size_t number)
{
	const BoxPlace& box = layout.Boxes[number];
	FlatPlace place = OnWholePixels(box.Place, box.Size);
	vec2 size = box.Size;
	float radius = 0;
	if (box.Fill) // Inside of its border.
	{
		const float border =
			std::min(std::max(box.Fill->Border - AroundOf(*box.Fill), 0.0f), std::min(size.x, size.y) / 2);
		radius = std::max(box.Fill->Radius - border, 0.0f);
		place.At = place(vec2(border));
		size -= border * 2;
	}
	m_ClipOf[number] = MakeClip(place, size, radius, box);
}

int InterfacePainter::MakeClip(FlatPlace place, vec2 size, float radius, const BoxPlace& box)
{
	Area area{vec2(std::numeric_limits<float>::max()), vec2(-std::numeric_limits<float>::max())};
	for (const vec2 corner : {vec2(0), vec2(size.x, 0), vec2(0, size.y), size})
	{
		area.Low = glm::min(area.Low, place(corner));
		area.High = glm::max(area.High, place(corner));
	}
	const Area& around = SeenOf(box);
	area = {glm::max(area.Low - 1.0f, around.Low), glm::min(area.High + 1.0f, around.High)};
	m_Clips.push_back({place.At, place.X, place.Y, size, radius, ClipFor(box), {}});
	m_Areas.push_back(area);
	return static_cast<int>(m_Clips.size()) - 1;
}

void InterfacePainter::AddPicture(const BoxPlace& box, const FlatPlace& place, RenderAssets& assets)
{
	const Picture& picture = *box.Fill;
	if (box.Size.x <= 0 || box.Size.y <= 0 || picture.FillAmount <= 0)
		return;
	const vec2 scale = LengthsOf(place);
	if (!(scale.x > 0 && scale.y > 0 && std::isfinite(scale.x + scale.y + place.At.x + place.At.y)))
		return;
	const vec2 middle = place(box.Size * 0.5f);
	const float widest = std::max(scale.x, scale.y), around = AroundOf(picture);
	const float reach = glm::length(box.Size * scale) / 2 + around * 1.5f * widest;
	const Area& seen = SeenOf(box);
	const auto isSeen = [&](vec2 at, float radius) { return seen.Touches({at - radius, at + radius}); };

	Shaders::InterfaceItem item{};
	item.At = place.At;
	item.X = place.X;
	item.Y = place.Y;
	item.Size = box.Size;
	item.Radius = std::max(picture.Radius, 0.0f);
	item.Part = picture.FillAmount;
	item.Flags = static_cast<uint32_t>(picture.FillOrigin) << Shaders::ItemPartShift;
	item.Clip = ClipFor(box);

	if (picture.Shadow > 0 && picture.ShadowColor.a > 0)
	{
		const vec2 offset = place.Turned(picture.ShadowOffset);
		// No smaller than nothing.
		const float spread = std::max(picture.ShadowSpread, -std::min(box.Size.x, box.Size.y) / 2 - around);
		if (isSeen(middle + offset, reach + (picture.Shadow + std::max(spread, 0.0f)) * 1.5f * widest))
		{
			Shaders::InterfaceItem shadow = item;
			const float more = around + spread;
			shadow.At += offset - place.Turned(vec2(more));
			shadow.Size += more * 2;
			shadow.Radius = item.Radius > 0 ? std::max(item.Radius + more, 0.0f) : 0.0f;
			shadow.Border = spread;
			shadow.Extent = picture.ShadowOffset;
			shadow.Softness = picture.Shadow;
			shadow.Flags = Shaders::ItemIsShadow;
			shadow.Color = PackForScreen(picture.ShadowColor * box.Tint);
			m_Items.push_back(shadow);
		}
	}
	const bool hasInner = picture.InnerShadow > 0 && picture.InnerShadowColor.a > 0;
	if (!isSeen(middle, reach + 1) || !(picture.IsFilled || picture.Border > 0 || hasInner))
		return;

	Shaders::InterfaceItem area = item;
	if (picture.IsFilled)
		FillArea(area, box, picture, assets);
	Shaders::InterfaceItem border = item;
	if (picture.Border > 0)
	{
		// Never thinner than a pixel, and on whole ones where that is all it needs to be sharp.
		const float unit = std::min(scale.x, scale.y), pixels = picture.Border * unit;
		const float whole = IsPlainPlace(place) ? std::floor(pixels + 0.5f) : pixels;
		border.Border = std::max(whole, 1.0f) / unit;
		border.BorderOut = border.Border * static_cast<float>(picture.BorderPlace) * 0.5f;
		if (border.BorderOut > 0 &&
			IsPlainPlace(place)) // Of one that is an odd number of pixels wide more lies inside.
			border.BorderOut = std::floor(border.BorderOut * unit) / unit;
		const vec4 color =
			box.Field ? glm::mix(picture.BorderColor, box.Field->Component->FocusedBorderColor, box.Field->Focus)
					  : picture.BorderColor;
		border.BorderColor = PackForScreen(color * box.Tint);
	}
	if (!hasInner) // The border and what is within it are drawn in one go, so that nothing shows between them.
	{
		area.Border = border.Border;
		area.BorderOut = border.BorderOut;
		area.BorderColor = border.BorderColor;
		m_Items.push_back(area);
		return;
	}
	if (picture.IsFilled)
		m_Items.push_back(area);
	Shaders::InterfaceItem inner = item;
	inner.Flags |= Shaders::ItemIsInnerShadow;
	inner.Extent = picture.InnerShadowOffset;
	inner.Softness = picture.InnerShadow;
	inner.Color = PackForScreen(picture.InnerShadowColor * box.Tint);
	m_Items.push_back(inner);
	if (picture.Border > 0)
		m_Items.push_back(border);
}

void InterfacePainter::FillArea(
	Shaders::InterfaceItem& item, const BoxPlace& box, const Picture& picture, RenderAssets& assets)
{
	std::optional<uint32_t> moving;
	if (!picture.Pixels.Pixels.empty())
		moving = assets.GetMovingFrame(static_cast<uint64_t>(box.Source), picture.Pixels, picture.PixelsNumber);
	if (moving)
	{
		item.Frame = *moving;
		item.Flags |= Shaders::ItemHasPicture;
	}
	else
	{
		const SheetOnCard& sheet = assets.GetSheet(picture.Texture);
		item.Frame = assets.GetFrame(picture.Texture, sheet, box.Frame).Index;
		if (item.Frame != 0)
		{
			item.Flags |= Shaders::ItemHasPicture;
			if (picture.Fill != SpriteFill::Stretched && !sheet.IsPlain)
			{
				item.Flags |= picture.Fill == SpriteFill::Tiled ? Shaders::ItemIsTiled : Shaders::ItemIsSliced;
				item.Extent = box.Size / std::max(picture.PixelSize, 0.01f);
			}
		}
	}
	item.Flags |= static_cast<uint32_t>(picture.Gradient) << Shaders::ItemGradientShift;
	item.Color = PackForScreen(picture.Color * box.Tint);
	item.SecondColor = PackForScreen(picture.SecondColor * box.Tint);
}

void InterfacePainter::AddField(const BoxPlace& box, RenderAssets& assets)
{
	const FieldPlace& field = *box.Field;
	const auto placeOf = [&](const FieldPlace::Part& part)
	{ return FlatPlace{box.Place.X, box.Place.Y, box.Place(part.Low)}; };
	if (field.Seen.Size.x <= 0 || field.Seen.Size.y <= 0)
		return;
	m_FieldClip = MakeClip(OnWholePixels(placeOf(field.Seen), field.Seen.Size), field.Seen.Size, 0, box);
	const auto fill = [&](const FieldPlace::Part& part, const FlatPlace& place, const vec4& color)
	{
		const Picture plain{.Color = color};
		AddPicture({.Size = part.Size, .Tint = box.Tint, .Clip = box.Clip, .Fill = &plain}, place, assets);
	};
	for (const FieldPlace::Part& part : field.Selected)
		fill(part, OnWholePixels(placeOf(part), part.Size), field.Component->SelectionColor);
	if (field.IsPlaceholder)
		AddLetters(box, LetterPass::Fill, vec2(0), 0, field.Component->PlaceholderColor);
	else
		AddLabel(box);
	if (field.Caret && field.ShowsCaret)
	{
		FlatPlace place = placeOf(*field.Caret);
		if (IsPlainPlace(place)) // As wide everywhere as anywhere else, so that it does not change while one types.
		{
			const vec2 size = field.Caret->Size;
			const vec2 pixels = glm::max(glm::floor(size * LengthsOf(place) + 0.5f), vec2(1));
			place = {vec2(pixels.x / size.x, 0), vec2(0, pixels.y / size.y), glm::floor(place.At + 0.5f)};
		}
		fill(*field.Caret, place, field.Component->CaretColor);
	}
	m_FieldClip = -1;
}

void InterfacePainter::AddLabel(const BoxPlace& box)
{
	const Label& label = *box.Writing;
	const float outline = std::max(label.Outline, 0.0f);
	if (label.ShadowOffset != vec2(0) && label.ShadowColor.a > 0)
		AddLetters(box, LetterPass::Shadow, label.ShadowOffset, outline, label.ShadowColor);
	if (outline > 0 && label.OutlineColor.a > 0)
		AddLetters(box, LetterPass::Outline, vec2(0), outline, label.OutlineColor);
	if (label.Color.a > 0)
		AddLetters(box, LetterPass::Fill, vec2(0), 0, label.Color);
}

void InterfacePainter::AddLetters(const BoxPlace& box, LetterPass pass, vec2 offset, float outline, const vec4& color)
{
	const Label& label = *box.Writing;
	const TextLines& text = *box.Text;
	const FlatPlace& place = box.Place;
	const vec2 lengths = LengthsOf(place);
	const float scale = std::max(lengths.x, lengths.y);
	const float pixels = std::min(std::max(std::round(label.Size * scale * 4) / 4, 1.0f), LargestLetter);
	if (!(lengths.x > 0 && lengths.y > 0 && std::isfinite(scale + place.At.x + place.At.y)))
		return;
	// Then every pixel of a letter is one of the picture, which is as sharp as it gets.
	const bool isExact =
		IsPlainPlace(place) && std::abs(lengths.x - lengths.y) < scale * 1e-3f && label.Size * scale <= LargestLetter;
	const float shrink = isExact ? 1.0f : label.Size / pixels; // From pixels of a letter to units.
	// To the next quarter: more nobody sees, and each needs its own pixels.
	const float edge =
		outline > 0 ? std::max(std::round(outline * (isExact ? scale : 1 / shrink) * 4) / 4, 0.25f) : 0.0f;

	Shaders::InterfaceItem item{};
	item.Flags = Shaders::ItemIsLetter | (isExact ? 0u : Shaders::ItemIsSmooth);
	item.X = isExact ? vec2(1, 0) : place.X * shrink;
	item.Y = isExact ? vec2(0, 1) : place.Y * shrink;
	item.Color = PackForScreen(color * box.Tint);
	item.Part = 1;
	item.Clip = ClipFor(box);

	// An emoji has its own colors, of which its shadow is only the shape. In a size of its own, because one of a letter
	// may end at a quarter of a pixel.
	const float wanted = std::max(std::floor(label.Size * scale + 0.5f), 1.0f);
	const float side = std::min(wanted, static_cast<float>(GlyphStore::s_LargestEmoji));
	const bool isSharp = isExact && side == wanted;
	Shaders::InterfaceItem emoji = item;
	emoji.Size = vec2(side);
	emoji.Flags = Shaders::ItemIsLetter | Shaders::ItemHasPicture | (isSharp ? 0u : Shaders::ItemIsSmooth);
	if (pass == LetterPass::Shadow)
		emoji.Flags |= Shaders::ItemIsShadow;
	else
		emoji.Color = PackForScreen(vec4(vec3(1), color.a) * box.Tint);
	if (!isSharp)
	{
		emoji.X = place.X * (label.Size / side);
		emoji.Y = place.Y * (label.Size / side);
	}

	const Area& seen = SeenOf(box);
	const float reach = (label.Size * 2 + outline) * scale; // No letter is farther from where it begins.
	vec2 moved(0);
	if (isExact)
		for (int i = 0; i < 2; i++)
			if (offset[i] != 0)
				moved[i] = std::copysign(std::max(std::floor(std::abs(offset[i]) * scale + 0.5f), 1.0f), offset[i]);
	for (const TextLine& line : text.Lines)
	{
		const vec2 begin = box.BeginOf(text, line);
		if (place.IsUpright() &&
			!seen.Touches({vec2(seen.Low.x, place(begin).y - reach), vec2(seen.High.x, place(begin).y + reach)}))
			continue;
		for (const TextGlyph& glyph : std::span(text.Glyphs).subspan(line.First, line.Count))
		{
			vec2 at = isExact ? place(begin + vec2(glyph.X, 0)) + moved : place(begin + vec2(glyph.X, 0) + offset);
			if (!seen.Touches({at - reach, at + reach}))
				continue;
			if (glyph.Font == TextGlyph::s_Emojis)
			{
				if (pass == LetterPass::Outline)
					continue;
				const vec2 corner = vec2(s_EmojiMargin, s_EmojiDrop - 1) * label.Size;
				emoji.At = at + place.X * corner.x + place.Y * corner.y;
				if (isSharp) // Its lower edge by the same line as the letters, so that they move together.
					emoji.At = {std::floor(emoji.At.x + 0.5f),
						std::floor(at.y + 0.5f) + std::floor(s_EmojiDrop * side + 0.5f) - side};
				const GlyphOnCard picture = m_Glyphs.GetEmoji(glyph.Glyph, static_cast<uint32_t>(side));
				emoji.Frame = picture.First;
				if (picture.Size.x > 0)
					m_Items.push_back(emoji);
				continue;
			}
			uint32_t quarter = 0;
			if (isExact)
			{
				const float quarters = std::floor(at.x * 4 + 0.5f), whole = std::floor(quarters / 4);
				quarter = static_cast<uint32_t>(quarters - whole * 4);
				at = {whole, std::floor(at.y + 0.5f)};
			}
			const GlyphOnCard letter = m_Glyphs.Get(text.Fonts[glyph.Font], glyph.Glyph, pixels, quarter, edge);
			if (letter.Size.x == 0)
				continue;
			const vec2 corner(letter.Corner);
			item.At = at + item.X * corner.x + item.Y * corner.y;
			item.Size = vec2(letter.Size);
			item.Frame = letter.First;
			m_Items.push_back(item);
		}
	}
}

void InterfacePainter::Draw(
	nvrhi::ICommandList* commands, nvrhi::IFramebuffer* target, const RenderAssets& assets, bool dither)
{
	if (m_Items.empty())
		return;
	m_ItemBuffer.Write(m_Device, commands, m_Items.data(), m_Items.size());
	m_ClipBuffer.Write(m_Device, commands, m_Clips.data(), m_Clips.size());
	m_Glyphs.Write(m_Device, commands);

	const nvrhi::FramebufferInfoEx& info = target->getFramebufferInfo();
	const auto make = [&]
	{
		nvrhi::GraphicsPipelineDesc desc;
		desc.setVertexShader(m_Vertex).setPixelShader(m_Pixel);
		desc.addBindingLayout(m_Layout).addBindingLayout(assets.TextureLayout());
		desc.renderState.depthStencilState.setDepthTestEnable(false).setDepthWriteEnable(false);
		desc.renderState.rasterState.setCullMode(nvrhi::RasterCullMode::None).setScissorEnable(true);
		desc.renderState.blendState.targets[0]
			.enableBlend()
			.setSrcBlend(nvrhi::BlendFactor::SrcAlpha)
			.setDestBlend(nvrhi::BlendFactor::InvSrcAlpha)
			.setSrcBlendAlpha(nvrhi::BlendFactor::Zero)
			.setDestBlendAlpha(nvrhi::BlendFactor::One);
		return m_Device->createGraphicsPipeline(desc, info);
	};
	nvrhi::IGraphicsPipeline* const pipeline = m_Pipelines.Get(info, make);
	nvrhi::BindingSetDesc resources;
	resources.addItem(nvrhi::BindingSetItem::PushConstants(0, sizeof(Shaders::InterfacePush)))
		.addItem(nvrhi::BindingSetItem::StructuredBuffer_SRV(1, m_ItemBuffer.Get()))
		.addItem(nvrhi::BindingSetItem::StructuredBuffer_SRV(2, assets.Frames()))
		.addItem(nvrhi::BindingSetItem::StructuredBuffer_SRV(3, m_ClipBuffer.Get()))
		.addItem(nvrhi::BindingSetItem::StructuredBuffer_SRV(4, m_Glyphs.Buffer()));
	for (uint32_t i = 0; i < Shaders::SamplerCount; i++)
		resources.addItem(nvrhi::BindingSetItem::Sampler(0, assets.Samplers()[i]).setArrayElement(i));

	const vec2 size(info.width, info.height);
	const Shaders::InterfacePush push{
		1.0f / size, nvrhi::getFormatInfo(info.colorFormats[0]).isSRGB ? 1u : 0u, dither ? 1u : 0u};
	for (const Run& run : m_Runs)
	{
		const ivec2 low = ivec2(glm::clamp(glm::floor(run.Cut.Low + 0.5f), vec2(0), size));
		const ivec2 high = ivec2(glm::clamp(glm::floor(run.Cut.High + 0.5f), vec2(0), size));
		if (low.x >= high.x || low.y >= high.y)
			continue;
		nvrhi::GraphicsState state;
		state.setPipeline(pipeline).setFramebuffer(target);
		state.addBindingSet(m_Set.Get(m_Device, m_Layout, resources)).addBindingSet(assets.Textures());
		state.viewport.addViewport(info.getViewport()).addScissorRect(nvrhi::Rect(low.x, high.x, low.y, high.y));
		commands->setGraphicsState(state);
		commands->setPushConstants(&push, sizeof(push));
		commands->draw(nvrhi::DrawArguments().setVertexCount(run.Count * 6).setStartVertexLocation(run.First * 6));
	}
}

} // namespace Engine
