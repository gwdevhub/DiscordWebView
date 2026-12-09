#include "OwnerOnlyFile.h"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

bool createOwnerOnly(const std::filesystem::path& file) {
    const int fd = ::open(file.c_str(), O_RDWR | O_CREAT, 0600);
    if (fd < 0) return false;
    // The mode given to open is reduced by the user's umask, so it is set again explicitly.
    const bool ok = ::fchmod(fd, 0600) == 0;
    ::close(fd);
    return ok;
}
