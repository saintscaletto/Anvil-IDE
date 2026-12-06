#include <gtest/gtest.h>

#include <fcntl.h>
#include <unistd.h>

#include <cerrno>
#include <set>
#include <string>

#include "anvil/util/process.hpp"

namespace {

std::string read_all(int fd) {
    std::string output;
    char buffer[4096];
    for (;;) {
        const ssize_t count = ::read(fd, buffer, sizeof(buffer));
        if (count > 0) {
            output.append(buffer, static_cast<std::size_t>(count));
            continue;
        }
        if (count == 0) break;
        if (errno == EINTR) continue;
        break;
    }
    return output;
}

// /proc/self/fd listings are one descriptor number per line.
std::set<int> parse_descriptors(const std::string& listing) {
    std::set<int> descriptors;
    std::string current;
    for (const char character : listing) {
        if (character == '\n') {
            if (!current.empty()) descriptors.insert(std::stoi(current));
            current.clear();
            continue;
        }
        current.push_back(character);
    }
    if (!current.empty()) descriptors.insert(std::stoi(current));
    return descriptors;
}

}  // namespace

// The spawn helper must close every descriptor it did not explicitly hand to
// the child. A leak here crosses the sandbox boundary: clangd or bwrap would
// inherit handles to the settings file, the log, or the core's own pipes.
TEST(Process, ChildInheritsNoExtraDescriptors) {
    // Park an inheritable descriptor on a high number that the child's own
    // runtime cannot plausibly allocate, so the assertion is unambiguous.
    const int probe = ::open("/dev/null", O_RDONLY);
    ASSERT_GE(probe, 0) << "cannot open /dev/null";
    constexpr int kLeakedNumber = 40;
    if (probe != kLeakedNumber) {
        ASSERT_EQ(::dup2(probe, kLeakedNumber), kLeakedNumber);
        ::close(probe);
    }
    // dup2 clears O_CLOEXEC, so this descriptor survives execve unless the
    // spawn helper actively closes it.
    const int flags = ::fcntl(kLeakedNumber, F_GETFD);
    ASSERT_GE(flags, 0);
    ASSERT_EQ(::fcntl(kLeakedNumber, F_SETFD, flags & ~FD_CLOEXEC), 0);

    anvil::SpawnRequest request;
    request.argv = {"/bin/ls", "/proc/self/fd"};
    request.env = {"PATH=/usr/bin:/bin"};
    request.cwd = "/";
    request.capture_stdout = true;
    request.capture_stderr = true;

    std::string error;
    auto child = anvil::ChildProcess::spawn(request, &error);
    ::close(kLeakedNumber);
    ASSERT_TRUE(child.has_value()) << error;

    const std::string listing = read_all(child->stdout_fd());
    child->close_output();
    child->wait();
    ASSERT_FALSE(listing.empty()) << "ls produced no output";

    const std::set<int> descriptors = parse_descriptors(listing);
    EXPECT_EQ(descriptors.count(kLeakedNumber), 0U)
        << "descriptor " << kLeakedNumber << " leaked into the child: " << listing;
    // stdin, stdout, stderr and the directory handle ls keeps open while it
    // reads /proc/self/fd. Nothing above that is legitimate.
    for (const int descriptor : descriptors) {
        EXPECT_LT(descriptor, 8) << "unexpected inherited descriptor " << descriptor
                                 << " in: " << listing;
    }
}
