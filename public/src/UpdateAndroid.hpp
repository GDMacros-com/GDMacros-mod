#pragma once

#include "UpdateCore.hpp"

#include <array>

namespace gdmacros::update {

bool androidSha256(Bytes bytes, std::array<unsigned char, 32>& digest);
bool androidVerifySignature(Bytes payload, Bytes signature, Bytes key);

} // namespace gdmacros::update
