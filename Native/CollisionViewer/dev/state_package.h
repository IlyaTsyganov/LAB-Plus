#pragma once

#include <windows.h>
#include <bcrypt.h>
#include <array>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <memory>
#include <string>
#pragma comment(lib, "bcrypt.lib")

namespace devStates {
using Digest = std::array<unsigned char, 32>;
struct Ticket {
    uint64_t revision;
    Digest digest;
    std::array<unsigned char, 256> signature;
};
static_assert(sizeof(Ticket) == 296 && offsetof(Ticket, signature) == 40);

struct Algorithm {
    BCRYPT_ALG_HANDLE handle = nullptr;
    explicit Algorithm(const wchar_t* name) {
        if (BCryptOpenAlgorithmProvider(&handle, name, nullptr, 0) < 0) handle = nullptr;
    }
    ~Algorithm() { if (handle) BCryptCloseAlgorithmProvider(handle, 0); }
    Algorithm(const Algorithm&) = delete;
    Algorithm& operator=(const Algorithm&) = delete;
};

inline bool sha256(void* bytes, DWORD size, Digest& result) {
    Algorithm alg(BCRYPT_SHA256_ALGORITHM);
    return alg.handle && BCryptHash(alg.handle, nullptr, 0, static_cast<PUCHAR>(bytes), size,
        result.data(), static_cast<ULONG>(result.size())) >= 0;
}

inline bool trusted(Ticket& ticket, const unsigned char* publicKey, ULONG length) {
    Digest signedData{};
    if (!ticket.revision || !sha256(&ticket, offsetof(Ticket, signature), signedData)) return false;
    Algorithm alg(BCRYPT_RSA_ALGORITHM);
    BCRYPT_KEY_HANDLE key = nullptr;
    if (!alg.handle || BCryptImportKeyPair(alg.handle, nullptr, BCRYPT_RSAPUBLIC_BLOB, &key,
        const_cast<PUCHAR>(publicKey), length, 0) < 0) return false;
    BCRYPT_PKCS1_PADDING_INFO padding{BCRYPT_SHA256_ALGORITHM};
    const auto status = BCryptVerifySignature(key, &padding, signedData.data(), static_cast<ULONG>(signedData.size()),
        ticket.signature.data(), static_cast<ULONG>(ticket.signature.size()), BCRYPT_PAD_PKCS1);
    BCryptDestroyKey(key);
    return status >= 0;
}

inline std::wstring moduleName(const Digest& digest) {
    constexpr wchar_t hex[] = L"0123456789abcdef";
    std::wstring name = L"state-";
    for (auto byte : digest) {
        name.push_back(hex[byte >> 4]);
        name.push_back(hex[byte & 15]);
    }
    return name + L".dll";
}

// Deny changes and replacement for the entire hash and image-load operation.
class PackageFile {
    HANDLE handle = INVALID_HANDLE_VALUE;
    DWORD length = 0;
public:
    explicit PackageFile(const std::filesystem::path& path) {
        handle = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
            FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
        BY_HANDLE_FILE_INFORMATION info{};
        if (handle != INVALID_HANDLE_VALUE && GetFileType(handle) == FILE_TYPE_DISK &&
            GetFileInformationByHandle(handle, &info) && !info.nFileSizeHigh &&
            !(info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT))) {
            length = info.nFileSizeLow;
        }
    }
    ~PackageFile() { if (handle != INVALID_HANDLE_VALUE) CloseHandle(handle); }
    PackageFile(const PackageFile&) = delete;
    PackageFile& operator=(const PackageFile&) = delete;
    bool read(void* output, DWORD size) {
        DWORD readBytes = 0;
        return size && length == size && ReadFile(handle, output, size, &readBytes, nullptr) && readBytes == size;
    }
    bool matches(const Digest& expected) {
        if (!length || length > 16 * 1024 * 1024) return false;
        auto buffer = std::make_unique<unsigned char[]>(length);
        Digest result{};
        return read(buffer.get(), length) && sha256(buffer.get(), length, result) && result == expected;
    }
};
}
