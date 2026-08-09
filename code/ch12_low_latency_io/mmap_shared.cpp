// ─────────────────────────────────────────────────────────────────────────────
// mmap_shared.cpp - Chapter 12: shared memory with mmap (POSIX; macOS/Linux).
//
// Build: clang++ -std=c++20 mmap_shared.cpp -o mmap_shared
// Run:   ./mmap_shared
// ─────────────────────────────────────────────────────────────────────────────
#include <sys/mman.h>
#include <fcntl.h>
#include <unistd.h>
#include <cstdint>
#include <cstdio>
#include <cstddef>

int main()
{
    const std::size_t kBytes = 4096;    // one page

    // Create (or open) a shared, named memory region of kBytes.
    const int fd = shm_open("/demo_ring", O_CREAT | O_RDWR, 0600);
    if (fd < 0) { perror("shm_open"); return 1; }
    ftruncate(fd, static_cast<off_t>(kBytes));   // set its size

    // Map it into OUR address space, shared, read-write.
    void* p = mmap(nullptr, kBytes, PROT_READ | PROT_WRITE,
                   MAP_SHARED, fd, 0);
    if (p == MAP_FAILED) { perror("mmap"); return 1; }

    // The bytes are shared: another process mapping the same name sees
    // what we write here (in production: an SPSC ring lives on top).
    *static_cast<std::int64_t*>(p) = 42;
    std::printf("wrote 42 into shared memory at %p\n", p);

    munmap(p, kBytes);                 // unmap (RAII wrapper in Ch. 3 style)
    close(fd);
    shm_unlink("/demo_ring");          // remove the named region
    return 0;
}
