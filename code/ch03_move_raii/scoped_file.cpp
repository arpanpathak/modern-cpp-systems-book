// ─────────────────────────────────────────────────────────────────────────────
// scoped_file.cpp - Chapter 3: a move-only RAII wrapper around a file
// descriptor (POSIX). The pattern used for every custom resource in this
// book: copy deleted, move noexcept, source left empty, self-move safe.
//
// Build (macOS/Linux): clang++ -std=c++20 scoped_file.cpp -o scoped_file
// ─────────────────────────────────────────────────────────────────────────────
#include <fcntl.h>        // POSIX: open(), O_RDONLY, etc.
#include <unistd.h>       // POSIX: close(), read()
#include <cstdio>         // std::printf
#include <utility>        // std::exchange

class ScopedFile
{
public:
    // --- Construction: acquire the resource --------------------------------
    explicit ScopedFile(int fd) noexcept : fd_(fd) {}

    // --- Move: transfer ownership, never duplicate it ----------------------
    // The moved-from object is left holding kInvalidFd (-1), so its
    // destructor closes nothing. Exactly one destructor ever closes the fd.
    ScopedFile(ScopedFile&& other) noexcept
        : fd_(std::exchange(other.fd_, kInvalidFd)) {}

    ScopedFile& operator=(ScopedFile&& other) noexcept
    {
        if (this != &other)            // self-move must be safe
        {
            reset();                   // release what WE held
            fd_ = std::exchange(other.fd_, kInvalidFd);
        }
        return *this;
    }

    // --- No copying: an fd is a unique resource ----------------------------
    ScopedFile(const ScopedFile&)            = delete;
    ScopedFile& operator=(const ScopedFile&) = delete;

    // --- Destruction: release the resource ---------------------------------
    ~ScopedFile() { reset(); }

    // --- Use ---------------------------------------------------------------
    int get() const noexcept { return fd_; }
    explicit operator bool() const noexcept { return fd_ != kInvalidFd; }

private:
    static constexpr int kInvalidFd = -1;    // POSIX "no descriptor" value

    void reset() noexcept
    {
        if (fd_ != kInvalidFd)
        {
            close(fd_);                      // POSIX close(); safe to call
            fd_ = kInvalidFd;                // exactly once, by construction
        }
    }

    int fd_ = kInvalidFd;
};

int main()
{
    // Open /dev/null (always exists on POSIX systems) and wrap it.
    ScopedFile devnull(open("/dev/null", O_RDONLY));

    // Move the ownership into a new variable. The old one is now empty.
    ScopedFile moved = std::move(devnull);

    std::printf("moved fd = %d, old fd = %d (empty)\n",
                moved.get(), devnull.get());
    // When `moved` dies at scope exit, close() runs exactly once.
    return 0;
}
