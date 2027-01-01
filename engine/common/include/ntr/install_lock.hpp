#pragma once

#include <filesystem>

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#include <share.h>
#include <sys/stat.h>
#else
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

namespace ntr::rom_files {

// Held while one install runs. The OS drops it when the process ends, however it ends, so a crash never
// leaves it locked. The lock file itself stays (removing it would let two processes lock different files).
class InstallLock {
public:
    explicit InstallLock(const std::filesystem::path& path) {
#ifdef _WIN32
        if (_wsopen_s(&fd_, path.c_str(), _O_RDWR | _O_CREAT | _O_BINARY, _SH_DENYRW, _S_IREAD | _S_IWRITE) != 0)
            fd_ = -1;
#else
        fd_ = ::open(path.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0644);
        if (fd_ >= 0 && ::flock(fd_, LOCK_EX | LOCK_NB) != 0) ::close(fd_), fd_ = -1;
#endif
    }
    ~InstallLock() {
        if (fd_ < 0) return;
#ifdef _WIN32
        _close(fd_);
#else
        ::close(fd_);
#endif
    }
    InstallLock(const InstallLock&) = delete;
    InstallLock& operator=(const InstallLock&) = delete;
    explicit operator bool() const { return fd_ >= 0; }

private:
    int fd_ = -1;
};

}  // namespace ntr::rom_files
