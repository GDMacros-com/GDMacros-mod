#include "UpdateAndroid.hpp"
#include "AndroidFiles.hpp"

#include <Geode/cocos/platform/android/jni/JniHelper.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <sys/file.h>
#include <sys/stat.h>
#include <vector>

namespace fs = std::filesystem;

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

std::vector<unsigned char> encodeSignature(Bytes signature) {
    // Java's ECDSA verifier expects two DER INTEGERs. The release signer uses fixed-width r || s.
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

struct FileLock {
    int fd;
    ~FileLock() { if (fd >= 0) close(fd); }
};

bool ordinaryFile(fs::path const& path) {
    std::error_code error;
    return fs::is_regular_file(fs::symlink_status(path, error)) && !error;
}
} // namespace

bool androidSha256(Bytes bytes, std::array<unsigned char, 32>& digest) {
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

bool androidVerifySignature(Bytes payload, Bytes signature, Bytes key) {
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

bool installPackage(fs::path const& mods, fs::path const& installed, Bytes bytes,
    PackageCheck validate, void const* context) {
    std::error_code error;
    if (bytes.empty() || bytes.size() > maxPackageBytes || !installed.is_absolute() ||
        installed.extension() != ".geode" || !fs::equivalent(mods, installed.parent_path(), error) ||
        error || !ordinaryFile(installed)) return false;

    // A persistent lock inode lets a second process recover immediately after a crash.
    auto lockPath = installed;
    lockPath += ".gdmacros-lock";
    FileLock lock{open(lockPath.c_str(), O_CREAT | O_NOFOLLOW | O_CLOEXEC | O_RDWR, 0600)};
    if (lock.fd < 0 || flock(lock.fd, LOCK_EX | LOCK_NB) != 0) return false;
    if (!ordinaryFile(installed) || !validate(installed, context)) return false;

    android::StagedFile stage(mods, bytes);
    if (!stage || !validate(stage.path(), context)) return false;
    auto installedStamp = fs::last_write_time(installed, error);
    if (error) return false;
    auto stamp = fs::file_time_type::clock::now();
    if (std::chrono::abs(stamp - installedStamp) < std::chrono::seconds(3)) {
        stamp = installedStamp + std::chrono::seconds(3);
    }
    fs::last_write_time(stage.path(), stamp, error);
    if (error) return false;

    auto previous = installed;
    previous += ".gdmacros-previous";
    auto stagedBackup = installed;
    stagedBackup += ".gdmacros-backup-stage";
    // A previous interruption may have left an incomplete backup. Remove only our regular staging file.
    struct stat status {};
    if (lstat(stagedBackup.c_str(), &status) == 0 &&
        (!S_ISREG(status.st_mode) || unlink(stagedBackup.c_str()) != 0)) return false;
    if (lstat(previous.c_str(), &status) == 0 && !S_ISREG(status.st_mode)) return false;
    if (!fs::copy_file(installed, stagedBackup, error) || error) return false;
    FileLock backup{open(stagedBackup.c_str(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC)};
    if (backup.fd < 0 || fsync(backup.fd) != 0 || rename(stagedBackup.c_str(), previous.c_str()) != 0) {
        unlink(stagedBackup.c_str());
        return false;
    }
    return rename(stage.path().c_str(), installed.c_str()) == 0;
}

} // namespace gdmacros::update
