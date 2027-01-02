#pragma once

#include <Windows.h>
#include <TlHelp32.h>

#include <vector>

// Suspends all threads of the current process except the current one
// in the current scope. Keep that scope as small as possible: anything that waits for
// another thread in there (loading a dll, most file and window functions) can hang the game.
class thread_guard
{
public:
	thread_guard();
	thread_guard(const thread_guard&) = delete;
	thread_guard& operator=(const thread_guard&) = delete;
	~thread_guard();

private:
	std::vector<HANDLE> suspended_threads;
};
