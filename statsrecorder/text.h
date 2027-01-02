#pragma once

#include <Windows.h>

#include <algorithm>
#include <string>
#include <string_view>

namespace statsgate
{
	// Reads text from the game as UTF-8, or with the system's code page if it isn't valid UTF-8
	inline std::wstring to_wide(std::string_view text)
	{
		if (text.empty())
			return {};

		const int length = static_cast<int>(text.size());
		UINT code_page = CP_UTF8;
		DWORD flags = MB_ERR_INVALID_CHARS;
		int size = MultiByteToWideChar(code_page, flags, text.data(), length, nullptr, 0);
		if (size == 0)
		{
			code_page = CP_ACP;
			flags = 0;
			size = MultiByteToWideChar(code_page, flags, text.data(), length, nullptr, 0);
		}

		std::wstring wide(size, L'\0');
		MultiByteToWideChar(code_page, flags, text.data(), length, wide.data(), size);
		return wide;
	}

	inline std::string to_utf8(std::wstring_view text)
	{
		if (text.empty())
			return {};

		const int length = static_cast<int>(text.size());
		const int size = WideCharToMultiByte(CP_UTF8, 0, text.data(), length, nullptr, 0, nullptr, nullptr);
		std::string utf8(size, '\0');
		WideCharToMultiByte(CP_UTF8, 0, text.data(), length, utf8.data(), size, nullptr, nullptr);
		return utf8;
	}

	// Use this on every string that goes in a recording. Protobuf will save a string that isn't
	// valid UTF-8, but then it refuses to read the whole file back.
	inline std::string clean_text(const char* text)
	{
		const std::string_view view = text ? text : "";
		if (std::ranges::all_of(view, [](char c) { return static_cast<unsigned char>(c) < 0x80; }))
			return std::string(view);

		return to_utf8(to_wide(view));
	}
}
