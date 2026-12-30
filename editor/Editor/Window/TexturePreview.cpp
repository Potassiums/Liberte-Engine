#include "Editor/Window/TexturePreview.h"

#include "Editor/Window/AssetPictures.h"
#include "Editor/Window/InterfaceRenderer.h"
#include "Editor/Window/Widgets.h"

#include <algorithm>
#include <format>

namespace Engine::Editor::Ui
{
namespace
{

using State = CompressedTextures::State;
constexpr TextureUse s_Uses[] = {TextureUse::Color, TextureUse::Data, TextureUse::Normal, TextureUse::Sprite};
constexpr int s_Original = std::size(s_Uses);

} // namespace

const Texture* TexturePreview::Select(Session& session, const AssetEntry* entry)
{
	if (!entry || entry->Kind != Texture::s_AssetKind || !entry->Problem.empty())
	{
		if (m_Selected)
			*this = {};
		return nullptr;
	}
	if (m_Selected == entry->Id && m_Version == entry->Version)
		return m_Source.get();

	if (m_Selected != entry->Id)
	{
		m_Choice = 0;
		m_WasChosen = false;
	}
	m_Selected = entry->Id;
	m_Effective = entry->ReplacedBy ? entry->ReplacedBy : entry->Id;
	m_Version = entry->Version;
	m_State.reset();
	m_Pending.reset();
	m_Picture = nullptr;
	// The database keeps a weak reference. This also holds read-only model parts between frames.
	const auto loaded = session.Assets().Load<Texture>(m_Selected);
	m_Source = loaded ? *loaded : nullptr;
	if (m_Source && !m_WasChosen)
	{
		// Prefer the use that is already on screen. A cut sheet has its own rules for resizing and compression.
		for (int i = 0; i < s_Original; i++)
		{
			const auto report = session.Textures().Of({m_Effective, s_Uses[i]});
			if (report.Is != State::None || report.Description.Size.x)
			{
				m_Choice = i;
				break;
			}
		}
		if (m_Source->Settings.Sheet.CountFrames(m_Source->Size()) > 1)
			m_Choice = static_cast<int>(TextureUse::Sprite);
	}
	return m_Source.get();
}

std::optional<ImTextureID> TexturePreview::DrawChoice(Workspace& workspace, float width)
{
	const ImVec2 at = ImGui::GetCursorScreenPos();
	const float left = Pixels(60), field = std::min(Pixels(104), std::max(width - left, Pixels(30)));
	ImDrawList* list = ImGui::GetWindowDrawList();
	TextIn(list, at, {at.x + left, at.y + FieldHeight()}, "Preview", s_Colors.Dim);
	ImGui::SetCursorScreenPos({at.x + left, at.y});
	static const std::string choices[] = {"Color", "Data", "Normal", "Sprite", "Original"};
	if (ChoiceField("##preview", m_Choice, choices, field))
	{
		m_WasChosen = true;
		m_State.reset();
		m_Pending.reset();
		m_Picture = nullptr;
	}
	Hint(
		"Inspect the copy for a particular use, or compare it with the original file. This does not change the asset.");
	if (m_Choice == s_Original || !workspace.Frame.HasCard)
		return {};

	auto& maker = workspace.Edited.Textures();
	const TextureCopy copy{m_Effective, s_Uses[m_Choice]};
	// Find reads the whole chain on a cache hit. Only ask once and again when the job finishes.
	if (!m_State || (*m_State == State::Making && maker.Of(copy).Is != State::Making))
	{
		auto answer = maker.Find(copy);
		m_State = answer.Is;
		m_Pending = std::move(answer.Picture);
	}
	const auto report = maker.Of(copy);
	const auto& desc = report.Description;
	std::string text = "Original";
	if (*m_State == State::Making)
	{
		text = "Preparing…";
		workspace.DrawAgainIn(0.05);
	}
	else if (*m_State == State::Failed)
		text = "Failed · using original";
	else if (desc.Size.x)
		text = std::format("{} × {} · {}", desc.Size.x, desc.Size.y, desc.FormatName());
	const ImVec2 from(at.x + left + field + Pixels(8), at.y), to(at.x + width, at.y + FieldHeight());
	TextIn(list, from, to, text, s_Colors.Dim, 1);
	if (from.x < to.x && ImGui::IsMouseHoveringRect(from, to) && ImGui::IsWindowHovered())
	{
		std::string info = text;
		if (desc.Size.x)
			info += std::format("\n{} bytes including mip levels", desc.Bytes());
		if (!report.Note.empty())
			info += "\n" + report.Note;
		ImGui::SetTooltip("%s", info.c_str());
	}
	if (m_Picture)
	{
		const auto mode = copy.Use == TextureUse::Sprite      ? PictureMode::Premultiplied
						  : desc.Format == TextureFormat::Bc5 ? PictureMode::NormalXY
															  : PictureMode::Plain;
		return IdOf(m_Picture, false, mode);
	}
	if (m_Pending || *m_State == State::Making)
	{
		// Avoid uploading a second full-resolution source while a smaller version is on its way.
		if (m_Pending)
			workspace.StayAwake();
		return workspace.Pictures().Find(m_Selected).Texture;
	}
	return {};
}

void TexturePreview::Upload(nvrhi::ICommandList* commands)
{
	if (!m_Pending)
		return;
	const auto copy = std::move(m_Pending);
	const auto& desc = copy->Description;
	// Show encoded channel values directly, except for sprites whose opacity has to be divided out in light.
	const bool sprite = desc.Use == TextureUse::Sprite;
	const auto format = desc.Format == TextureFormat::Bc5 ? nvrhi::Format::BC5_UNORM
						: desc.Format == TextureFormat::Bc7
							? (sprite ? nvrhi::Format::BC7_UNORM_SRGB : nvrhi::Format::BC7_UNORM)
							: (sprite ? nvrhi::Format::SRGBA8_UNORM : nvrhi::Format::RGBA8_UNORM);
	m_Picture = commands->getDevice()->createTexture(nvrhi::TextureDesc()
			.setDebugName("Texture preview")
			.setWidth(desc.Size.x)
			.setHeight(desc.Size.y)
			.setFormat(format)
			.enableAutomaticStateTracking(nvrhi::ResourceStates::ShaderResource));
	if (m_Picture)
		commands->writeTexture(m_Picture, 0, 0, copy->Data.data(), desc.RowBytes(0));
	else
		m_State = State::Failed; // The view falls back to the source. Say which one is actually shown.
}

} // namespace Engine::Editor::Ui
