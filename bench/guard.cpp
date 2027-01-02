// TEST BENCH ONLY. Other threads allocate memory while thread_guard suspends them again and again.
#include "thread_guard.h"
#include <cstdio>
#include <cstdlib>
#include <string>
#include <thread>
int main()
{
    for (int t = 0; t < 6; t++) std::thread([] { for (unsigned i = 0;; i++) { void* p = malloc(32 + i % 3000); free(p); if (i % 50000 == 0) Sleep(0); } }).detach();
    for (int i = 1; i <= 5000; i++)
    {
        { thread_guard g; std::string inside(100 + i % 400, 'x'); }
        if (i % 500 == 0) { printf("guard %d\n", i); fflush(stdout); }
    }
    printf("guard finished\n"); fflush(stdout);
    TerminateProcess(GetCurrentProcess(), 0);
}
