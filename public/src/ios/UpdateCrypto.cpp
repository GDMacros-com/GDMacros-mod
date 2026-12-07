#include "UpdateCrypto.hpp"

#include <CommonCrypto/CommonDigest.h>
#include <CoreFoundation/CoreFoundation.h>
#include <Security/Security.h>

#include <algorithm>
#include <limits>

namespace gdmacros::update {
namespace {
template <class Ref>
class CFObject {
public:
    explicit CFObject(Ref value) : m_value(value) {}
    ~CFObject() { if (m_value) CFRelease(m_value); }

    CFObject(CFObject const&) = delete;
    CFObject& operator=(CFObject const&) = delete;

    Ref get() const { return m_value; }
    explicit operator bool() const { return m_value != nullptr; }

private:
    Ref m_value;
};

CFDataRef copyBytes(Bytes bytes) {
    return CFDataCreate(kCFAllocatorDefault, bytes.data(), static_cast<CFIndex>(bytes.size()));
}
} // namespace

bool platformSha256(Bytes bytes, std::array<unsigned char, 32>& digest) {
    if (bytes.size() > std::numeric_limits<CC_LONG>::max()) return false;
    return CC_SHA256(bytes.data(), static_cast<CC_LONG>(bytes.size()), digest.data()) != nullptr;
}

bool platformVerifySignature(Bytes payload, Bytes signature, Bytes key) {
    if (signature.size() != 64 || key.size() != 64) return false;

    // Security takes an ANSI X9.63 point with an uncompressed-point prefix.
    std::array<unsigned char, 65> point{0x04};
    std::copy(key.begin(), key.end(), point.begin() + 1);
    CFObject publicBytes(copyBytes(point));
    if (!publicBytes) return false;

    void const* keys[]{kSecAttrKeyType, kSecAttrKeyClass};
    void const* values[]{kSecAttrKeyTypeECSECPrimeRandom, kSecAttrKeyClassPublic};
    CFObject attributes(CFDictionaryCreate(kCFAllocatorDefault, keys, values, 2,
        &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks));
    if (!attributes) return false;
    CFObject verifier(SecKeyCreateWithData(publicBytes.get(), attributes.get(), nullptr));
    if (!verifier) return false;

    CFObject input(copyBytes(payload));
    CFObject signedBytes(copyBytes(encodeSignature(signature)));
    return input && signedBytes && SecKeyVerifySignature(verifier.get(),
        kSecKeyAlgorithmECDSASignatureMessageX962SHA256, input.get(), signedBytes.get(), nullptr);
}
} // namespace gdmacros::update
