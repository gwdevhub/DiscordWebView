// Creates a file that only the signed-in user can read or write. Used for the account, the message store and anything else that holds
// Discord content or the token.
#pragma once

#include <filesystem>

// Creates the file if it doesn't exist, with owner-only permissions, and returns true. Returns false when the file can't be created that
// way, so callers never write private data to a file others can read.
bool createOwnerOnly(const std::filesystem::path& file);
