#pragma once

#include "statsgate.pb.h"

#include <filesystem>
#include <optional>

// Reading and writing recordings. Nothing in here needs the game.
namespace statsgate::session_file
{
	// Saves a finished recording. It is written under a temporary name first, so an
	// incomplete file never gets the real name. Returns false if anything went wrong.
	bool write(const std::filesystem::path& path, const ClientStatSession& session);

	// Partial files hold the match so far while it is being played. Each piece is a ClientStatSession
	// with what was recorded since the last one, and merging them in order gives the whole session.
	// If a piece can't be written in full the file is put back as it was, so it can be tried again.
	bool append_piece(const std::filesystem::path& path, const ClientStatSession& piece);

	// Reads back every complete piece, a game crash can leave half of one at the end
	std::optional<ClientStatSession> read_pieces(const std::filesystem::path& path);

	// Turns partial files left behind by a crash into normal recordings, and returns how many were saved
	int recover(const std::filesystem::path& partial_folder, const std::filesystem::path& output_folder);
}
