#include "result_box.h"

#include "text.h"

#include <Windows.h>

#define CONST const // FK OFF MICROSOFT
#include <commctrl.h>
#undef CONST

#include <format>

namespace statsgate
{
	// Keys pressed for the game right as the match ends shouldn't answer the box
	constexpr ULONGLONG IGNORE_INPUT_MS = 1000;

	static HRESULT CALLBACK box_callback(HWND, UINT notification, WPARAM, LPARAM, LONG_PTR data)
	{
		auto& opened_at = *reinterpret_cast<ULONGLONG*>(data);
		if (notification == TDN_CREATED)
			opened_at = GetTickCount64();
		if (notification == TDN_BUTTON_CLICKED && GetTickCount64() - opened_at < IGNORE_INPUT_MS)
			return S_FALSE; // keeps the box open
		return S_OK;
	}

	static std::wstring team_button(int team, const std::string& commander)
	{
		if (commander.empty())
			return std::format(L"Team {} won", team);
		return std::format(L"Team {} won\nCommander: {}", team, to_wide(commander));
	}

	Outcome ask_outcome(const match_summary& match)
	{
		const std::wstring team1 = team_button(1, match.team1_commander);
		const std::wstring team2 = team_button(2, match.team2_commander);
		const TASKDIALOG_BUTTON buttons[] = {
			{ .nButtonID = OUTCOME_TEAM1_WIN, .pszButtonText = team1.c_str() },
			{ .nButtonID = OUTCOME_TEAM2_WIN, .pszButtonText = team2.c_str() },
			{ .nButtonID = OUTCOME_DRAW, .pszButtonText = L"Draw" },
			{ .nButtonID = OUTCOME_GAME_CANCELLED, .pszButtonText = L"Game cancelled\nNobody won, or the match ended early" }
		};

		const std::wstring content = std::format(L"Map: {}\nLength: {}:{:02}",
			to_wide(match.map), match.seconds / 60, match.seconds % 60);

		ULONGLONG opened_at = 0;
		TASKDIALOGCONFIG cfg{};
		cfg.cbSize = sizeof(TASKDIALOGCONFIG);
		cfg.hwndParent = FindWindowW(L"BZCC Main Window", nullptr);
		cfg.dwFlags = TDF_USE_COMMAND_LINKS;
		cfg.pszWindowTitle = L"statsgate";
		cfg.pszMainInstruction = L"Who won the match?";
		cfg.pszContent = content.c_str();
		cfg.cButtons = ARRAYSIZE(buttons);
		cfg.pButtons = buttons;
		cfg.nDefaultButton = OUTCOME_GAME_CANCELLED; // pressing enter or space must never pick a winner
		cfg.pfCallback = box_callback;
		cfg.lpCallbackData = reinterpret_cast<LONG_PTR>(&opened_at);

		int answer = OUTCOME_UNSPECIFIED;
		TaskDialogIndirect(&cfg, &answer, nullptr, nullptr);
		// Todo: directx fullscreen stuff these functions dont work to fix black screen after prompt
		// InvalidateRect(hwnd, nullptr, true);
		// UpdateWindow(hwnd);
		return Outcome_IsValid(answer) ? static_cast<Outcome>(answer) : OUTCOME_UNSPECIFIED;
	}
}
