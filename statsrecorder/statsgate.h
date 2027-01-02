#pragma once

#include <ExtraUtils.h>

#include <filesystem>
#include <stdexcept>

namespace statsgate
{
	inline const char* version = "1.0.0-beta.6";
	inline const std::filesystem::path mod_folder = exu2::GetMyDocs() / "statsgate";

	// From 2.0.210 the game reports build events itself through MisnExport2
	inline bool game_has_build_callbacks()
	{
		return exu2::GetGameMinorVersion() >= 210;
	}

	// From 2.0.207 the game reports magnet pushes through MisnExport2
	inline bool game_has_magnet_callbacks()
	{
		return exu2::GetGameMinorVersion() >= 207;
	}

	bool check_singleton();

	class stat_exception : public std::runtime_error 
	{
	public:
		stat_exception(const std::string& msg) : std::runtime_error(msg) {}
	};
}
