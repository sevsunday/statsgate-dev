#include "thread_guard.h"

thread_guard::thread_guard()
{
	// Everything that needs memory has to happen before the first thread is suspended. A suspended
	// thread could be holding the heap lock, and then any allocation in here would wait forever.
	std::vector<HANDLE> threads;
	auto snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
	THREADENTRY32 entry{};
	entry.dwSize = sizeof(THREADENTRY32);
	if (Thread32First(snap, &entry))
	{
		do
		{
			if (entry.th32ThreadID == GetCurrentThreadId() or entry.th32OwnerProcessID != GetCurrentProcessId())
				continue;
			
			if (auto thread = OpenThread(THREAD_SUSPEND_RESUME, 0, entry.th32ThreadID))
				threads.push_back(thread);
		} while (Thread32Next(snap, &entry));
	}
	CloseHandle(snap);
	suspended_threads = std::move(threads);

	// While this thread owns the heap lock no suspended thread can, so code in the guarded scope may still allocate
	HeapLock(GetProcessHeap());
	for (const auto& thread : suspended_threads)
		SuspendThread(thread);
}

thread_guard::~thread_guard()
{
	for (const auto& thread : suspended_threads)
		ResumeThread(thread);
	HeapUnlock(GetProcessHeap());

	for (const auto& thread : suspended_threads)
		CloseHandle(thread);
}
