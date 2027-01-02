#pragma once

#include <exception>

namespace statsgate
{
	// Writes crash.txt if an exception isn't caught in the current scope. The handler is separate for
	// every thread, so use this wherever our code runs, and only around our code.
	class crash_log
	{
	public:
		crash_log();
		~crash_log();
		crash_log(const crash_log&) = delete;
		crash_log& operator=(const crash_log&) = delete;

	private:
		std::terminate_handler previous_handler;
	};
}
