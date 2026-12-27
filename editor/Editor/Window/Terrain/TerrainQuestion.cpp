#include "Editor/Window/Terrain/TerrainQuestion.h"

#include "Editor/Window/Terrain/TerrainTools.h"
#include "Engine/Assets/Material.h"
#include "Engine/Core/File.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <fstream>

namespace Engine::Editor::Ui
{

namespace
{

constexpr TerrainActionText s_Texts[s_TerrainActionCount] = {
	{"Import Heights...", Icon::Picture, "From a grey picture: PNG, or RAW of 16 bits", "Import heights", "Import",
		"Terrain.Import", "Import heights", true},
	{"Generate...", Icon::Noise, "Hills everywhere", "Generate hills", "Generate", "Terrain.Generate",
		"Generate terrain", true},
	{"Resize...", Icon::Scale, "Land is added or cut off at its sides", "Resize the terrain", "Resize",
		"Terrain.Resize", "Resize terrain", false},
	{"Fill with Layer...", Icon::Bucket, "Wherever it is as steep and as high as you say", "Fill with a layer", "Fill",
		"Terrain.FillLayer", "Fill with a layer", false},
	{"Smooth All...", Icon::Smooth, "", "Smooth the whole terrain", "Smooth", "Terrain.Smooth", "Smooth terrain",
		false},
	{"Flatten All...", Icon::Flatten, "", "Flatten the whole terrain", "Flatten", "Terrain.Level", "Flatten terrain",
		false},
};

constexpr float s_Width = 420, s_Margins = 40; // Points.
constexpr float RowPoints = 28;                // Of SettingRows.
constexpr const char* s_Sides[] = {"West", "East", "North", "South"};

std::string SizeText(ivec2 cells, double spacing)
{
	return std::format("{:g} \xC3\x97 {:g} m", cells.x * spacing, cells.y * spacing);
}

int BlocksOf(uint32_t pixels)
{
	const double blocks = std::round(double(pixels) / Ground::BlockCells);
	return static_cast<int>(std::clamp(blocks, 1.0, double(Ground::MostBlocks)));
}

} // namespace

const TerrainActionText& TextOf(TerrainAction action)
{
	return s_Texts[static_cast<size_t>(action)];
}

void TerrainQuestion::Ask(Workspace& workspace, TerrainAction action)
{
	m_Action = action;
	m_Problem.clear();
	m_Measured = {};
	std::ranges::fill(m_Form.Blocks, 0); // Not once more what was done the last time.
	const TerrainTools& tools = workspace.TerrainPainter();
	m_Form.Layer = tools.Layer();
	m_Cells = ivec2(0);
	m_Spacing = 1;
	Session& session = workspace.Edited;
	const World& world = session.Scene();
	if (const EntityId id = tools.Painted())
	{
		const Entity entity = world.Find(id);
		const Terrain& terrain = *world.TryGet<Terrain>(entity);
		m_Spacing = std::round(double(terrain.Spacing) * 1e4) / 1e4;
		if (const std::shared_ptr<const Ground> ground = GroundOf(terrain, session.Assets()))
			m_Cells = ground->Cells();
		// To where it was flat when it was new.
		m_Form.Level = std::round(double(WorldMatrix(world, entity, session.Animations())[3].y) * 100) / 100;
	}
	m_Asks = true;
}

bool TerrainQuestion::IsRaw() const
{
	std::string ending = PathToUtf8(PathFromUtf8(m_Form.File).extension());
	std::ranges::transform(ending, ending.begin(), [](char c) { return c >= 'A' && c <= 'Z' ? char(c + 32) : c; });
	return ending == ".raw" || ending == ".r16";
}

// Only what its beginning says, or its length: the whole of it is read when it is imported.
void TerrainQuestion::MeasureFile(const Workspace& workspace)
{
	const std::pair now(m_Form.File, m_Form.RawWidth);
	if (m_Measured == now)
		return;
	m_Measured = now;
	m_FileCells.reset();
	std::filesystem::path path = PathFromUtf8(m_Form.File);
	if (path.empty())
		return;
	if (path.is_relative())
		path = workspace.Edited.ProjectFolder() / path;
	if (IsRaw())
	{
		std::error_code code;
		const uintmax_t bytes = std::filesystem::file_size(path, code);
		if (code || bytes < 2)
			return;
		const double samples = double(bytes / 2),
					 width = m_Form.RawWidth > 0 ? double(m_Form.RawWidth) : std::round(std::sqrt(samples)),
					 height = samples / width;
		if (height == std::round(height) && std::max(width, height) < 1e6)
			m_FileCells = ivec2(BlocksOf(uint32_t(width)), BlocksOf(uint32_t(height))) * Ground::BlockCells;
		return;
	}
	std::array<unsigned char, 24> head{};
	std::ifstream file(path, std::ios::binary);
	constexpr std::array<unsigned char, 8> png{0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
	if (!file.read(reinterpret_cast<char*>(head.data()), head.size()) ||
		!std::equal(png.begin(), png.end(), head.begin()))
		return;
	const auto number = [&](size_t at)
	{
		return uint32_t(head[at]) << 24 | uint32_t(head[at + 1]) << 16 | uint32_t(head[at + 2]) << 8 |
			   uint32_t(head[at + 3]);
	};
	m_FileCells = ivec2(BlocksOf(number(16)), BlocksOf(number(20))) * Ground::BlockCells;
}

void TerrainQuestion::DrawImport(Workspace& workspace)
{
	const bool canChoose = static_cast<bool>(workspace.Dialogs.AskForFiles);
	const float side = canChoose ? Pixels(34) : 0;
	QuestionField("File", m_Form.File, "", side);
	if (canChoose)
	{
		ImGui::SameLine(0, Pixels(6));
		if (Button("##choose file", Icon::Folder, {.IsFlat = false, .Width = side - Pixels(6)}, "Choose a file"))
			if (const auto files = workspace.Dialogs.AskForFiles("The picture of the heights"); !files.empty())
				m_Form.File = PathToUtf8(files.front());
	}
	MeasureFile(workspace);
	ImGui::Dummy({1, Pixels(4)});
}

void TerrainQuestion::DrawRows(Workspace& workspace)
{
	SettingRows rows;
	const auto begin = [&](int count)
	{
		ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
		ImGui::BeginChild("rows", {Pixels(s_Width - s_Margins), Pixels(RowPoints) * float(count)}, 0,
			ImGuiWindowFlags_NoNavInputs | ImGuiWindowFlags_NoScrollbar);
		rows.Begin(workspace);
	};
	const RowLook metres{.Low = -Ground::Farthest, .High = Ground::Farthest, .Unit = "m"};
	const auto height = [&](const char* name, double& value, double standard, const char* note, bool isEnabled = true)
	{
		RowLook look = metres;
		look.Note = note;
		look.Standard = standard;
		look.IsEnabled = isEnabled;
		rows.Number(name, value, look);
	};
	const auto share = [&](const char* name, double& value, double standard, const char* note)
	{
		rows.Number(
			name, value, {.Low = 0, .High = 100, .HasBar = true, .Unit = "%", .Note = note, .Standard = standard});
	};
	const Form standard;
	switch (m_Action)
	{
	case TerrainAction::Import:
	{
		const bool isRaw = IsRaw();
		begin(isRaw ? 7 : 5);
		height("Lowest", m_Form.Lowest, standard.Lowest, "The height of what is black");
		height("Highest", m_Form.Highest, standard.Highest, "The height of what is white");
		rows.Switch("Resize", m_Form.Resizes,
			{.Note = "The terrain gets as many cells as the picture has pixels. Else the picture is stretched over it",
				.Standard = 1});
		rows.Switch(
			"Flip", m_Form.FlipsZ, {.Note = "What is at the top of the picture lies in the south", .Standard = 0});
		if (isRaw)
		{
			rows.Whole("Width", m_Form.RawWidth,
				{.Low = 0, .High = 100'000, .Unit = "px", .Note = "0: it is square", .Standard = 0});
			rows.Switch(
				"Big-Endian", m_Form.IsBigEndian, {.Note = "The high byte of each number comes first", .Standard = 0});
		}
		const std::optional<ivec2> cells = m_Form.Resizes  ? m_FileCells
										   : m_Cells.x > 0 ? std::optional(m_Cells)
														   : std::nullopt;
		rows.Reading("Terrain", cells ? SizeText(*cells, m_Spacing) : "\xE2\x80\x93");
		break;
	}
	case TerrainAction::Generate:
		begin(6);
		rows.Whole("Seed", m_Form.Seed,
			{.Low = 0, .High = 1'000'000, .Note = "Another number, other hills", .Standard = standard.Seed});
		rows.Number("Height", m_Form.Height,
			{.Low = 0,
				.High = Ground::Farthest,
				.Step = 1,
				.Unit = "m",
				.Note = "From the deepest valley to the highest peak",
				.Standard = standard.Height});
		rows.Number("Scale", m_Form.Hills,
			{.Low = 1,
				.High = 100'000,
				.Step = 1,
				.Unit = "m",
				.Note = "How wide the largest hills are",
				.Standard = standard.Hills});
		share("Roughness", m_Form.Roughness, standard.Roughness, "How much there is of small bumps");
		share("Ridges", m_Form.Ridges, standard.Ridges, "From round hills to sharp crests");
		rows.Switch("Add", m_Form.Adds, {.Note = "To the heights that are there, not in their place", .Standard = 0});
		break;
	case TerrainAction::Resize:
	{
		begin(5);
		const std::string unit = std::format("\xC3\x97 {:g} m", Ground::BlockCells * m_Spacing);
		for (int i = 0; i < 4; i++)
			rows.Whole(s_Sides[i], m_Form.Blocks[i],
				{.Low = -Ground::MostBlocks,
					.High = Ground::MostBlocks,
					.Unit = unit.c_str(),
					.Note = "Less than 0 cuts land off",
					.Standard = 0});
		const ivec2 more(m_Form.Blocks[0] + m_Form.Blocks[1], m_Form.Blocks[2] + m_Form.Blocks[3]);
		rows.Reading("Terrain", SizeText(glm::max(m_Cells + more * Ground::BlockCells, ivec2(0)), m_Spacing));
		break;
	}
	case TerrainAction::Fill:
	{
		begin(7);
		const World& world = workspace.Edited.Scene();
		const EntityId id = workspace.TerrainPainter().Painted();
		const Entity entity = id ? world.Find(id) : Entity::None;
		const Terrain* terrain = entity != Entity::None ? world.TryGet<Terrain>(entity) : nullptr;
		std::string names[Ground::Layers];
		RowChoice layers[Ground::Layers];
		for (int i = 0; i < Ground::Layers; i++)
		{
			const AssetEntry* material = terrain ? workspace.Edited.Assets().Find(terrain->Layer(i).Material) : nullptr;
			names[i] = material ? std::format("{}: {}", i + 1, material->Name) : std::format("Layer {}", i + 1);
			layers[i].Name = names[i].c_str();
		}
		rows.Choice("Layer", m_Form.Layer, layers);
		const RowLook slope{.Low = 0, .High = 90, .HasBar = true, .Unit = "\xC2\xB0"};
		RowLook from = slope, to = slope;
		from.Standard = standard.SlopeFrom;
		to.Standard = standard.SlopeTo;
		rows.Number("Slope From", m_Form.SlopeFrom, from);
		rows.Number("Slope To", m_Form.SlopeTo, to);
		rows.Switch("By Height", m_Form.HasHeights, {.Standard = 0});
		height("Height From", m_Form.HeightFrom, standard.HeightFrom, "In the world", m_Form.HasHeights);
		height("Height To", m_Form.HeightTo, standard.HeightTo, "In the world", m_Form.HasHeights);
		share("Strength", m_Form.Amount, standard.Amount, "How much of what is there it covers");
		break;
	}
	case TerrainAction::Smooth:
		begin(1);
		rows.Number("Scale", m_Form.Smoothing,
			{.Low = 0.1,
				.High = 1'000,
				.Unit = "m",
				.Note = "Bumps narrower than this go",
				.Standard = standard.Smoothing});
		break;
	default:
		begin(1);
		rows.Number("Height", m_Form.Level,
			{.Low = -Ground::Farthest, .High = Ground::Farthest, .Unit = "m", .Note = "In the world"});
		break;
	}
	rows.End();
	ImGui::EndChild();
	ImGui::PopStyleVar();
}

bool TerrainQuestion::IsPossible() const
{
	if (m_Action == TerrainAction::Import)
		return !m_Form.File.empty();
	if (m_Action != TerrainAction::Resize)
		return true;
	const ivec2 more(m_Form.Blocks[0] + m_Form.Blocks[1], m_Form.Blocks[2] + m_Form.Blocks[3]),
		blocks = m_Cells / Ground::BlockCells + more;
	return std::ranges::any_of(m_Form.Blocks, [](int number) { return number != 0; }) &&
		   glm::min(blocks.x, blocks.y) >= 1 && glm::max(blocks.x, blocks.y) <= Ground::MostBlocks;
}

Json TerrainQuestion::Arguments() const
{
	const Form& form = m_Form;
	switch (m_Action)
	{
	case TerrainAction::Import:
	{
		Json arguments = Json::MakeObject({{"File", form.File}, {"Lowest", form.Lowest}, {"Highest", form.Highest},
			{"Resizes", form.Resizes}, {"FlipsZ", form.FlipsZ}});
		if (IsRaw())
		{
			arguments.Set("Width", form.RawWidth);
			arguments.Set("IsBigEndian", form.IsBigEndian);
		}
		return arguments;
	}
	case TerrainAction::Generate:
		return Json::MakeObject({{"Seed", form.Seed}, {"Height", form.Height}, {"Scale", form.Hills},
			{"Roughness", form.Roughness / 100}, {"Ridges", form.Ridges / 100}, {"Adds", form.Adds}});
	case TerrainAction::Resize:
	{
		Json arguments = Json::MakeObject();
		for (int i = 0; i < 4; i++)
			arguments.Set(s_Sides[i], form.Blocks[i] * Ground::BlockCells);
		return arguments;
	}
	case TerrainAction::Fill:
	{
		Json arguments =
			Json::MakeObject({{"Layer", form.Layer + 1}, {"SlopeFrom", std::min(form.SlopeFrom, form.SlopeTo)},
				{"SlopeTo", std::max(form.SlopeFrom, form.SlopeTo)}, {"Amount", form.Amount / 100}});
		if (form.HasHeights)
		{
			arguments.Set("HeightFrom", std::min(form.HeightFrom, form.HeightTo));
			arguments.Set("HeightTo", std::max(form.HeightFrom, form.HeightTo));
		}
		return arguments;
	}
	case TerrainAction::Smooth:
		return Json::MakeObject({{"Scale", form.Smoothing}});
	default:
		return Json::MakeObject({{"Height", form.Level}});
	}
}

bool TerrainQuestion::Do(Workspace& workspace)
{
	const TerrainActionText& text = TextOf(m_Action);
	TerrainTools& tools = workspace.TerrainPainter();
	const bool isNew = !tools.Painted();
	workspace.EndDrag();
	const EntityId terrain = tools.PaintedOrNew(text.Step);
	if (!terrain) // Why has been said.
		return true;
	Json arguments = Arguments();
	arguments.Set("Entity", terrain.ToText());
	const Result<Json> done =
		workspace.Edited.Run(text.Command, arguments, {.MergeKey = workspace.DragKey(), .Label = text.Step});
	workspace.EndDrag();
	if (done)
		return true;
	m_Problem = Sentence(done.GetError().Describe()); // Said where it was asked.
	if (isNew)
		workspace.Run("Edit.Undo");
	return false;
}

void TerrainQuestion::Draw(Workspace& workspace)
{
	if (std::exchange(m_Asks, false))
		ImGui::OpenPopup("terrain question");
	const TerrainActionText& text = TextOf(m_Action);
	if (!BeginQuestion("terrain question", text.Title, s_Width))
		return;
	if (m_Action == TerrainAction::Import)
		DrawImport(workspace);
	DrawRows(workspace);
	ProblemLine(m_Problem);
	const char* const answers[] = {text.Answer, "Cancel"};
	const int answer = Answers(answers, IsPossible());
	// An agent may have started the game or taken the terrain away meanwhile.
	const bool isOver = !workspace.IsEditing() || (!text.MakesOne && !workspace.TerrainPainter().Painted());
	if (isOver || answer == 1 || (answer == 0 && Do(workspace)))
		ImGui::CloseCurrentPopup();
	EndQuestion();
}

} // namespace Engine::Editor::Ui
