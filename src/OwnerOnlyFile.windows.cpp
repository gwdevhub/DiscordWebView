#include "OwnerOnlyFile.h"

// Windows doesn't have POSIX permissions. An owner-only ACL on the file is still to be written, so until it is, no file is created: the
// features that keep private data (the message store) stay off on Windows rather than store it where others can read it.
bool createOwnerOnly(const std::filesystem::path& /*file*/) {
    return false;
}
