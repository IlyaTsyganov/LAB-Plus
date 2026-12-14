#pragma once

#include "state_package.h"
#include "state_plugin_api.h"

namespace devStates {
class Image {
    HMODULE library = nullptr;
public:
    const Module* module = nullptr;
    Ticket ticket{};
    Image() = default;
    Image(const Image&) = delete;
    Image& operator=(const Image&) = delete;
    ~Image() { if (library) FreeLibrary(library); }
    void detach() { library = nullptr; }
    bool open(const std::filesystem::path& path) {
        PackageFile file(path);
        if (!file.matches(ticket.digest)) return false;
        library = LoadLibraryExW(path.c_str(), nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!library) return false;
        wchar_t loaded[MAX_PATH]{};
        const auto count = GetModuleFileNameW(library, loaded, MAX_PATH);
        if (!count || count >= MAX_PATH || _wcsicmp(loaded, path.c_str()) != 0) return false;
        auto get = reinterpret_cast<GetModule>(GetProcAddress(library, "LabPlusPlayerStateModule"));
        module = get ? get() : nullptr;
        return module && module->version == apiVersion && module->size == sizeof(Module) && module->revision == ticket.revision &&
            module->step && module->copyOut && module->copyIn;
    }
};

// All entry points, activation and retirement are serialized by the host.
class Loader {
    std::filesystem::path root;
    const unsigned char* publicKey;
    ULONG keyBytes;
    std::unique_ptr<Image> current;
    uint64_t nextCheck = 0;
    FILETIME lastWrite{};
    bool inFlight = false;
    bool stopped = false;

    bool load(const std::filesystem::path& manifest, const Services& services) {
        auto candidate = std::make_unique<Image>();
        auto& ticket = candidate->ticket;
        PackageFile file(manifest);
        if (!file.read(&ticket, sizeof(ticket)) || !trusted(ticket, publicKey, keyBytes)) return false;
        if (current && ticket.digest == current->ticket.digest) return true;
        if (!candidate->open(root / moduleName(ticket.digest))) return false;
        if (current) {
            auto storage = std::make_unique<unsigned char[]>(maxTransferBytes);
            uint32_t size = 0;
            if (!current->module->copyOut(storage.get(), maxTransferBytes, &size) || !size ||
                size > maxTransferBytes || !candidate->module->copyIn(storage.get(), size)) return false;
        }
        // No callback from the previous module survives the swap.
        current.swap(candidate);
        candidate.reset();
        char line[128];
        sprintf_s(line, "Player states DEV: revision %llu active.", current->ticket.revision);
        services.log(line);
        return true;
    }

public:
    Loader(std::filesystem::path folder, const unsigned char* key, ULONG bytes) :
        root(std::move(folder)), publicKey(key), keyBytes(bytes) {}
    // A process exit can enter a static destructor under the Windows loader
    // lock. Leave the last image to the OS in that case. Normal shutdown and
    // replacement explicitly retire it from the game callback.
    ~Loader() { if (current) current->detach(); }
    uint64_t revision() const { return current ? current->ticket.revision : 0; }
    bool busy() const { return inFlight; }

    void refresh(const Services& services, uint64_t now) noexcept {
        if (inFlight || stopped || now < nextCheck) return;
        nextCheck = now + 750;
        try {
            const auto path = root / L"active.bin";
            WIN32_FILE_ATTRIBUTE_DATA attr{};
            if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &attr) ||
                CompareFileTime(&lastWrite, &attr.ftLastWriteTime) == 0) return;
            if (!load(path, services)) {
                services.log("Player states DEV: rejected package or incompatible state. Previous revision retained.");
            }
            lastWrite = attr.ftLastWriteTime;
        } catch (...) {
            services.log("Player states DEV: reload failed. Previous revision retained.");
        }
    }

    Result step(const Services& services, const MeathookHudApi& api, Command command, unsigned slot) {
        if (!current || stopped || (inFlight && command != Command::None)) return Result::Error;
        const auto result = current->module->step(&services, &api, command, slot, true);
        inFlight = result == Result::Pending;
        if (result != Result::Idle && !inFlight) {
            stopped = true;
            services.log("Player states DEV: module failed, state operations disabled.");
            return Result::Error;
        }
        return result;
    }

    void close(const Services& services, const MeathookHudApi& api) {
        if (current && !stopped) current->module->step(&services, &api, Command::None, 0, false);
        if (stopped) services.clear();
        current.reset();
        nextCheck = 0;
        lastWrite = {};
        stopped = false;
        inFlight = false;
    }
};
}
