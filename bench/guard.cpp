// TEST BENCH ONLY. Other threads allocate memory while thread_guard suspends them again and again.
// guard.exe <plain|alloc> <name of shared memory>. Writes how far it got in the shared memory.
#include "thread_guard.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>
int main(int argc, char** argv)
{
    const bool alloc = argc > 1 && !strcmp(argv[1], "alloc");
    static volatile long dummy[2];
    volatile long* state = dummy;
    if (argc > 2) state = (volatile long*)MapViewOfFile(OpenFileMappingA(FILE_MAP_ALL_ACCESS, FALSE, argv[2]), FILE_MAP_ALL_ACCESS, 0, 0, 8);
    for (int t = 0; t < 4; t++) std::thread([] { for (unsigned i = 0;; i++) { void* p = malloc(32 + i % 3000); free(p); if (i % 5000 == 0) Sleep(1); } }).detach();
    for (int i = 1; i <= 3000; i++)
    {
        state[0] = i; state[1] = 1; // 1: pausing the threads, 2: inside, 3: resuming, 4: outside
        {
            thread_guard g;
            state[1] = 2;
            if (alloc) { std::string inside(100 + i % 400, 'x'); }
            state[1] = 3;
        }
        state[1] = 4;
    }
    TerminateProcess(GetCurrentProcess(), 0);
}
