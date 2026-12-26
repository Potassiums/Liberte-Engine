#include "Editor/Export/ProgramResources.h"

#include "Engine/Core/File.h"

#ifdef _WIN32
#include <windows.h>

#include <array>
#include <chrono>
#include <cstring>
#include <thread>
#endif

namespace Engine::Editor
{

#ifdef _WIN32

namespace
{

constexpr WORD s_Language = MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US); // The one that rc.exe writes them in.
constexpr const wchar_t* s_IconName = L"GLFW_ICON";                       // As in Runtime.rc.
// RT_ICON and the others are only wide in programs that say so everywhere.
const wchar_t* const s_IconType = MAKEINTRESOURCEW(3);
const wchar_t* const s_IconListType = MAKEINTRESOURCEW(14);
const wchar_t* const s_VersionType = MAKEINTRESOURCEW(16);
constexpr std::array<uint32_t, 6> s_IconSizes = {16, 24, 32, 48, 64, 256};

class Bytes
{
public:
	template <class T>
	void Add(T value)
	{
		const auto* const at = reinterpret_cast<const std::byte*>(&value);
		All.insert(All.end(), at, at + sizeof(value));
	}
	void AddText(std::wstring_view text)
	{
		for (const wchar_t letter : text)
			Add(letter);
		Add(L'\0');
	}
	void Fill(size_t whole) // Up to a multiple of that.
	{
		while (All.size() % whole != 0)
			All.push_back(std::byte(0));
	}

	std::vector<std::byte> All;
};

// A picture as icons have it: from the bottom up, and behind it a mask that nobody looks at any more. The large one is
// a PNG, as Windows wants it.
std::vector<std::byte> IconOf(const Image& picture, uint32_t size)
{
	const Image scaled = Scaled(picture, size, size);
	if (size == 256)
		return EncodePng(scaled);
	Bytes bytes;
	bytes.Add(BITMAPINFOHEADER{.biSize = sizeof(BITMAPINFOHEADER),
		.biWidth = static_cast<LONG>(size),
		.biHeight = static_cast<LONG>(size * 2),
		.biPlanes = 1,
		.biBitCount = 32,
		.biCompression = BI_RGB});
	for (uint32_t y = size; y-- > 0;)
		for (uint32_t x = 0; x < size; x++)
		{
			const uint8_t* const from = scaled.At(x, y);
			for (const uint8_t channel : {from[2], from[1], from[0], from[3]})
				bytes.Add(channel);
		}
	bytes.All.resize(bytes.All.size() + size_t((size + 31) / 32) * 4 * size);
	return std::move(bytes.All);
}

// One entry of the tree that VS_VERSIONINFO is: its length, that of its value, whether that is text, its name, its
// value and what lies below it, each beginning at a multiple of four bytes.
std::vector<std::byte> VersionEntry(std::wstring_view key, std::span<const std::byte> value, bool isText,
	const std::vector<std::vector<std::byte>>& below = {})
{
	Bytes bytes;
	bytes.Add(WORD(0));
	bytes.Add(static_cast<WORD>(isText ? value.size() / sizeof(wchar_t) : value.size()));
	bytes.Add(static_cast<WORD>(isText));
	bytes.AddText(key);
	bytes.Fill(4);
	bytes.All.insert(bytes.All.end(), value.begin(), value.end());
	for (const std::vector<std::byte>& one : below)
	{
		bytes.Fill(4);
		bytes.All.insert(bytes.All.end(), one.begin(), one.end());
	}
	const WORD length = static_cast<WORD>(bytes.All.size());
	std::memcpy(bytes.All.data(), &length, sizeof(length));
	return std::move(bytes.All);
}

std::vector<std::byte> VersionOf(const std::string& name)
{
	const std::wstring wide = PathFromUtf8(name).wstring().substr(0, 200);
	const auto text = [](std::wstring_view key, const std::wstring& value)
	{ return VersionEntry(key, std::as_bytes(std::span(value.c_str(), value.size() + 1)), true); };
	const VS_FIXEDFILEINFO numbers{.dwSignature = 0xFEEF04BD,
		.dwStrucVersion = 0x00010000,
		.dwFileVersionMS = 0x00010000,
		.dwProductVersionMS = 0x00010000,
		.dwFileOS = VOS_NT_WINDOWS32,
		.dwFileType = VFT_APP};
	const WORD languages[] = {s_Language, 1200}; // 1200: UTF-16.
	return VersionEntry(L"VS_VERSION_INFO", std::as_bytes(std::span(&numbers, 1)), false,
		{VersionEntry(L"StringFileInfo", {}, true,
			 {VersionEntry(L"040904B0", {}, true,
				 {text(L"FileDescription", wide), text(L"FileVersion", L"1.0"), text(L"ProductName", wide),
					 text(L"ProductVersion", L"1.0")})}),
			VersionEntry(
				L"VarFileInfo", {}, true, {VersionEntry(L"Translation", std::as_bytes(std::span(languages)), false)})});
}

struct Resource
{
	const wchar_t* Type;
	const wchar_t* Name;
	std::vector<std::byte> Data; // Empty: it goes away.
};

std::vector<Resource> IconsOf(const Image& picture, size_t before)
{
	std::vector<Resource> all;
	Bytes list;
	list.Add(WORD(0));
	list.Add(WORD(1)); // Icons, not pointers of the mouse.
	list.Add(static_cast<WORD>(s_IconSizes.size()));
	for (WORD id = 1; const uint32_t size : s_IconSizes)
	{
		std::vector<std::byte> icon = IconOf(picture, size);
		list.Add(static_cast<BYTE>(size)); // 256 does not fit and is written as 0.
		list.Add(static_cast<BYTE>(size));
		list.Add(WORD(0));
		list.Add(WORD(1));
		list.Add(WORD(32));
		list.Add(static_cast<DWORD>(icon.size()));
		list.Add(id);
		all.push_back({s_IconType, MAKEINTRESOURCEW(id), std::move(icon)});
		id++;
	}
	for (size_t id = s_IconSizes.size() + 1; id <= before; id++)
		all.push_back({s_IconType, MAKEINTRESOURCEW(id), {}});
	all.push_back({s_IconListType, s_IconName, std::move(list.All)});
	return all;
}

// How many icons the program has.
size_t CountIcons(const std::filesystem::path& program)
{
	const HMODULE module = LoadLibraryExW(program.c_str(), nullptr, LOAD_LIBRARY_AS_DATAFILE);
	if (!module)
		return 0;
	size_t count = 0;
	EnumResourceNamesW(
		module, s_IconType,
		[](HMODULE, LPCWSTR, LPWSTR, LONG_PTR counter) -> BOOL
		{
			++*reinterpret_cast<size_t*>(counter);
			return TRUE;
		},
		reinterpret_cast<LONG_PTR>(&count));
	FreeLibrary(module);
	return count;
}

DWORD Update(const std::filesystem::path& program, const std::vector<Resource>& resources)
{
	const HANDLE update = BeginUpdateResourceW(program.c_str(), FALSE);
	if (!update)
		return GetLastError();
	for (const Resource& resource : resources)
	{
		void* const data = resource.Data.empty() ? nullptr : const_cast<std::byte*>(resource.Data.data());
		if (UpdateResourceW(
				update, resource.Type, resource.Name, s_Language, data, static_cast<DWORD>(resource.Data.size())))
			continue;
		const DWORD problem = GetLastError();
		EndUpdateResourceW(update, TRUE);
		return problem;
	}
	return EndUpdateResourceW(update, FALSE) ? 0 : GetLastError();
}

} // namespace

Result<void> DressProgram(const std::filesystem::path& program, const std::string& name, const Image* picture)
{
	std::vector<Resource> resources;
	if (picture)
		resources = IconsOf(*picture, CountIcons(program));
	resources.push_back({s_VersionType, MAKEINTRESOURCEW(VS_VERSION_INFO), VersionOf(name)});
	DWORD problem = 0;
	// Whatever looks through new files for viruses holds this one for a moment.
	for (int i = 0; i < 40; i++)
	{
		problem = Update(program, resources);
		if (problem == 0)
			return {};
		std::this_thread::sleep_for(std::chrono::milliseconds(50));
	}
	return Error{"cannot be given its name and picture: " + std::system_category().message(static_cast<int>(problem)),
		PathToUtf8(program)};
}

#else

Result<void> DressProgram(const std::filesystem::path&, const std::string&, const Image*)
{
	return {};
}

#endif

} // namespace Engine::Editor
