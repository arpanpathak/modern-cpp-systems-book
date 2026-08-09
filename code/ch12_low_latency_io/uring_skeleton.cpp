// ─────────────────────────────────────────────────────────────────────────────
// uring_skeleton.cpp - Chapter 12: io_uring - the shape of async I/O.
//
// Linux-only, requires liburing (https://github.com/axboe/liburing).
// This file is a SKELETON/annotation: the full API lives in <liburing.h>.
// The pattern is what matters:
//
//   1. io_uring_init: create the two rings (SQ + CQ) in shared memory.
//   2. io_uring_get_sqe: grab a submission entry, fill it (op, fd, buf).
//   3. io_uring_submit: one syscall submits the whole batch of SQEs.
//   4. io_uring_wait_cqe / io_uring_peek_cqe: drain completions.
//   5. io_uring_cq_advance: release consumed completions.
//
// The rings are just two atomic-indexed arrays in memory the kernel
// maps into your process - the same "shared ring" idea as Chapter 9's
// SPSC, with the kernel as the other thread.
// ─────────────────────────────────────────────────────────────────────────────
#include <cstdio>

int main()
{
    std::printf("io_uring: submission ring (SQ) + completion ring (CQ)\n");
    std::printf("post N ops, call enter() once, drain CQ - syscalls amortized\n");
    return 0;
}
