#include "crash_log.h"

#include "statsgate.h"

#include <Windows.h>

#include <fstream>
#include <stacktrace>

namespace statsgate
{
	static void write_crash_log()
	{
		{
			std::ofstream file(mod_folder / "crash.txt", std::ios::app);
			if (auto exception = std::current_exception())
			{
				try
				{
					std::rethrow_exception(exception);
				}
				catch (const std::exception& e)
				{
					file << "statsgate " << version << ": " << e.what() << "\n";
				}
				catch (...)
				{
					file << "statsgate " << version << ": unknown exception\n";
				}
			}
			file << std::stacktrace::current() << std::endl;
		}
		MessageBoxW(NULL, L"statsgate.dll has exited abnormally. See why in mydocs\\statsgate\\crash.txt", L"statsgate", MB_ICONERROR | MB_APPLMODAL);
		std::abort();
	}

	crash_log::crash_log() : previous_handler(std::set_terminate(write_crash_log)) {}

	crash_log::~crash_log()
	{
		std::set_terminate(previous_handler);
	}
}
