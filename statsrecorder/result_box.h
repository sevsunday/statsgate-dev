#pragma once

#include "statsgate.pb.h"

#include <string>

namespace statsgate
{
	struct match_summary
	{
		std::string map;
		uint32_t seconds = 0;
		std::string team1_commander;
		std::string team2_commander;
	};

	// Asks the player who won and waits for the answer
	Outcome ask_outcome(const match_summary& match);
}
