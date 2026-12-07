#include "UpdateCrypto.hpp"

#include <Geode/cocos/platform/android/jni/JniHelper.h>

#include <algorithm>
#include <array>

namespace gdmacros::update {
namespace {
class JavaFrame {
public:
    JavaFrame() {
        m_vm = cocos2d::JniHelper::getJavaVM();
        if (!m_vm) return;
        auto status = m_vm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6);
        if (status == JNI_EDETACHED) {
            if (m_vm->AttachCurrentThread(&env, nullptr) != JNI_OK) return;
            m_attached = true;
        } else if (status != JNI_OK) {
            return;
        }
        m_frame = env->PushLocalFrame(24) == JNI_OK;
    }

    ~JavaFrame() {
        if (!env) return;
        if (env->ExceptionCheck()) env->ExceptionClear();
        if (m_frame) env->PopLocalFrame(nullptr);
        if (m_attached) m_vm->DetachCurrentThread();
    }

    explicit operator bool() const { return m_frame; }

    bool good() const { return !env->ExceptionCheck(); }

    jbyteArray byteArray(Bytes bytes) const {
        auto size = static_cast<jsize>(bytes.size());
        auto array = env->NewByteArray(size);
        if (!array) return nullptr;
        env->SetByteArrayRegion(array, 0, size, reinterpret_cast<jbyte const*>(bytes.data()));
        return good() ? array : nullptr;
    }

    jobject algorithm(char const* type, char const* name, char const* signature) const {
        auto cls = env->FindClass(type);
        if (!cls) return nullptr;
        auto create = env->GetStaticMethodID(cls, "getInstance", signature);
        if (!create) return nullptr;
        auto javaName = env->NewStringUTF(name);
        if (!javaName) return nullptr;
        auto result = env->CallStaticObjectMethod(cls, create, javaName);
        return good() ? result : nullptr;
    }

    jmethodID method(jobject object, char const* name, char const* signature) const {
        auto cls = env->GetObjectClass(object);
        return cls ? env->GetMethodID(cls, name, signature) : nullptr;
    }

    JNIEnv* env = nullptr;

private:
    JavaVM* m_vm = nullptr;
    bool m_attached = false;
    bool m_frame = false;
};

} // namespace

bool platformSha256(Bytes bytes, std::array<unsigned char, 32>& digest) {
    JavaFrame java;
    if (!java) return false;
    auto hash = java.algorithm("java/security/MessageDigest", "SHA-256",
        "(Ljava/lang/String;)Ljava/security/MessageDigest;");
    if (!hash) return false;
    auto digestMethod = java.method(hash, "digest", "([B)[B");
    if (!digestMethod) return false;
    auto input = java.byteArray(bytes);
    if (!input) return false;
    auto output = static_cast<jbyteArray>(java.env->CallObjectMethod(hash, digestMethod, input));
    if (!java.good() || !output || java.env->GetArrayLength(output) != static_cast<jsize>(digest.size())) return false;
    java.env->GetByteArrayRegion(output, 0, static_cast<jsize>(digest.size()),
        reinterpret_cast<jbyte*>(digest.data()));
    return java.good();
}

bool platformVerifySignature(Bytes payload, Bytes signature, Bytes key) {
    JavaFrame java;
    if (!java || signature.size() != 64 || key.size() != 64) return false;

    // SubjectPublicKeyInfo for an uncompressed secp256r1 point.
    constexpr std::array<unsigned char, 27> prefix{
        0x30, 0x59, 0x30, 0x13, 0x06, 0x07, 0x2a, 0x86, 0x48, 0xce, 0x3d, 0x02, 0x01,
        0x06, 0x08, 0x2a, 0x86, 0x48, 0xce, 0x3d, 0x03, 0x01, 0x07, 0x03, 0x42, 0x00, 0x04,
    };
    std::array<unsigned char, prefix.size() + 64> publicKey;
    std::copy(prefix.begin(), prefix.end(), publicKey.begin());
    std::copy(key.begin(), key.end(), publicKey.begin() + prefix.size());
    auto encodedKey = java.byteArray(publicKey);
    if (!encodedKey) return false;

    auto keySpecClass = java.env->FindClass("java/security/spec/X509EncodedKeySpec");
    if (!keySpecClass) return false;
    auto keySpecConstructor = java.env->GetMethodID(keySpecClass, "<init>", "([B)V");
    if (!keySpecConstructor) return false;
    auto keySpec = java.env->NewObject(keySpecClass, keySpecConstructor, encodedKey);
    if (!java.good() || !keySpec) return false;

    auto factory = java.algorithm("java/security/KeyFactory", "EC", "(Ljava/lang/String;)Ljava/security/KeyFactory;");
    if (!factory) return false;
    auto generate = java.method(factory, "generatePublic", "(Ljava/security/spec/KeySpec;)Ljava/security/PublicKey;");
    if (!generate) return false;
    auto verifierKey = java.env->CallObjectMethod(factory, generate, keySpec);
    if (!java.good() || !verifierKey) return false;

    auto verifier = java.algorithm("java/security/Signature", "SHA256withECDSA",
        "(Ljava/lang/String;)Ljava/security/Signature;");
    if (!verifier) return false;
    auto init = java.method(verifier, "initVerify", "(Ljava/security/PublicKey;)V");
    if (!init) return false;
    auto update = java.method(verifier, "update", "([B)V");
    if (!update) return false;
    auto verify = java.method(verifier, "verify", "([B)Z");
    if (!verify) return false;
    auto input = java.byteArray(payload);
    if (!input) return false;
    auto der = java.byteArray(encodeSignature(signature));
    if (!der) return false;

    java.env->CallVoidMethod(verifier, init, verifierKey);
    if (!java.good()) return false;
    java.env->CallVoidMethod(verifier, update, input);
    if (!java.good()) return false;
    auto verified = java.env->CallBooleanMethod(verifier, verify, der);
    return java.good() && verified == JNI_TRUE;
}

} // namespace gdmacros::update
