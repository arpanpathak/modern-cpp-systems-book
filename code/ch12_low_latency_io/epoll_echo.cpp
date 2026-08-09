// ─────────────────────────────────────────────────────────────────────────────
// epoll_echo.cpp - Chapter 12: epoll - register, wait, dispatch (Linux only).
//
// Build (Linux): g++ -std=c++20 epoll_echo.cpp -o epoll_echo
// Run (Linux):   echo "hi" | ./epoll_echo      (reads from stdin via epoll)
//
// A minimal, commented skeleton of the epoll pattern.
// ─────────────────────────────────────────────────────────────────────────────
#include <sys/epoll.h>
#include <unistd.h>
#include <cstdio>
#include <cstring>

int main()
{
    // 1. Create the epoll instance. The size hint is ignored by modern
    //    kernels (they grow dynamically) but must be > 0.
    const int ep = epoll_create1(0);
    if (ep < 0) { perror("epoll_create1"); return 1; }

    // 2. Register a file descriptor (here: standard input) for READ events.
    struct epoll_event ev {};
    ev.events   = EPOLLIN;            // we care about readable data
    ev.data.fd  = 0;                  // fd 0 = stdin
    if (epoll_ctl(ep, EPOLL_CTL_ADD, 0, &ev) < 0)
    {
        perror("epoll_ctl"); return 1;
    }

    // 3. Wait: the kernel returns ONLY the events that are ready.
    struct epoll_event ready[8];
    const int n = epoll_wait(ep, ready, 8, -1);   // -1 = block forever
    if (n < 0) { perror("epoll_wait"); return 1; }

    for (int i = 0; i < n; ++i)
    {
        char buf[128];
        const ssize_t got = read(ready[i].data.fd, buf, sizeof buf);
        if (got > 0)
        {
            std::printf("epoll fired: read %zd bytes\n", got);
        }
    }
    close(ep);
    return 0;
}
