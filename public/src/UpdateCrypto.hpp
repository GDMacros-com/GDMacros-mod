#pragma once

#include "UpdateCore.hpp"

#include <array>
#include <vector>

namespace gdmacros::update {

bool platformSha256(Bytes bytes, std::array<unsigned char, 32>& digest);
bool platformVerifySignature(Bytes payload, Bytes signature, Bytes key);

inline std::vector<unsigned char> encodeSignature(Bytes signature) {
    // The mobile verifiers expect two DER INTEGERs. The release signer uses fixed-width r || s.
    std::vector<unsigned char> der{0x30, 0};
    for (auto number : {signature.first(32), signature.last(32)}) {
        while (number.size() > 1 && number.front() == 0) number = number.subspan(1);
        auto leadingZero = (number.front() & 0x80) != 0;
        der.push_back(0x02);
        der.push_back(static_cast<unsigned char>(number.size() + leadingZero));
        if (leadingZero) der.push_back(0);
        der.insert(der.end(), number.begin(), number.end());
    }
    der[1] = static_cast<unsigned char>(der.size() - 2);
    return der;
}

} // namespace gdmacros::update
