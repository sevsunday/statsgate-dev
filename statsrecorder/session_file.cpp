#include "session_file.h"

#include <google/protobuf/io/gzip_stream.h>
#include <google/protobuf/io/zero_copy_stream_impl.h>
#include <google/protobuf/util/delimited_message_util.h>

#include <fstream>
#include <system_error>
#include <vector>

namespace statsgate::session_file
{
	namespace fs = std::filesystem;
	namespace io = google::protobuf::io;

	bool write(const fs::path& path, const ClientStatSession& session)
	{
		fs::path temporary = path;
		temporary += ".tmp";

		std::error_code error;
		bool ok = false;
		{
			std::ofstream file(temporary, std::ios::binary);
			if (!file)
				return false;

			{
				// These hold on to data until they are destroyed, so the file can only be checked after that
				io::OstreamOutputStream output_stream(&file);

				io::GzipOutputStream::Options options;
				options.format = io::GzipOutputStream::GZIP;
				options.compression_level = 6; // 9 takes about twice as long and isn't any smaller

				io::GzipOutputStream gzip_stream(&output_stream, options);
				ok = session.SerializeToZeroCopyStream(&gzip_stream);
				ok = gzip_stream.Close() && ok;
			}

			file.close();
			ok = ok && !file.fail();
		}

		if (ok)
			fs::rename(temporary, path, error);
		if (!ok || error)
		{
			fs::remove(temporary, error);
			return false;
		}
		return true;
	}

	bool append_piece(const fs::path& path, const ClientStatSession& piece)
	{
		std::error_code error;
		const auto old_size = fs::exists(path, error) ? fs::file_size(path, error) : 0;
		if (error)
			return false;

		bool ok = false;
		{
			std::ofstream file(path, std::ios::binary | std::ios::app);
			if (!file)
				return false;
			ok = google::protobuf::util::SerializeDelimitedToOstream(piece, &file);
			file.close();
			ok = ok && !file.fail();
		}

		if (!ok)
			fs::resize_file(path, old_size, error);
		return ok;
	}

	std::optional<ClientStatSession> read_pieces(const fs::path& path)
	{
		std::ifstream file(path, std::ios::binary);
		if (!file)
			return std::nullopt;

		io::IstreamInputStream input_stream(&file);
		ClientStatSession session;
		while (true)
		{
			ClientStatSession piece;
			bool clean_eof = false;
			if (!google::protobuf::util::ParseDelimitedFromZeroCopyStream(&piece, &input_stream, &clean_eof))
				break;
			session.MergeFrom(piece);
		}

		if (session.event_stream_size() == 0)
			return std::nullopt;
		return session;
	}

	int recover(const fs::path& partial_folder, const fs::path& output_folder)
	{
		std::error_code error;
		std::vector<fs::path> partials;
		for (const auto& entry : fs::directory_iterator(partial_folder, error))
		{
			if (entry.path().extension() == ".partial")
				partials.push_back(entry.path());
		}

		int saved = 0;
		for (const auto& partial : partials)
		{
			const auto name = partial.stem() += ".binpb.gz";

			// The game can also close right after the real recording was saved
			if (fs::exists(output_folder / name, error))
			{
				fs::remove(partial, error);
				continue;
			}

			const auto session = read_pieces(partial);
			if (!session)
			{
				fs::path unreadable = partial;
				fs::rename(partial, unreadable += ".unreadable", error);
				continue;
			}

			fs::create_directories(output_folder / "recovered", error);
			if (write(output_folder / "recovered" / name, *session))
			{
				fs::remove(partial, error);
				saved++;
			}
		}
		return saved;
	}
}
