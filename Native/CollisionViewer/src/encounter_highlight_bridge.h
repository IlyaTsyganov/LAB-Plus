#pragma once
#include "encounter_highlight_reader.h"
#include <atomic>
#include <array>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <thread>
#include <unordered_map>

// Metadata stays on the existing meathook callback. The process-lifetime I/O
// worker exchanges copied values only; no borrowed game pointers cross to UI.
class EncounterHighlightBridge {
    std::mutex gate;
    std::optional<EncounterHighlightRequest> requested;
    std::shared_ptr<const EncounterHighlightFrame> published;
    std::unordered_map<std::string, GraphType> schemas;
    const MeathookHudApi* api = nullptr;
    const GameProfile* profile = nullptr;
    bool started = false, registered = false;
    uint64_t nextCapture = 0;
    static void callback(void* owner) {
        auto* channel = static_cast<EncounterHighlightBridge*>(owner);
        try { channel->capture(); }
        catch (const std::exception&) { std::lock_guard<std::mutex> lock(channel->gate); channel->published.reset(); }
    }
    void capture() {
        std::optional<EncounterHighlightRequest> selected;
        { std::lock_guard<std::mutex> lock(gate); selected = requested; }
        const auto now = encounterEpochMillis();
        if (!labAppAvailable() || !selected || !encounterHighlightFresh(selected->created, now, 3000)) return;
        const auto ticks = GetTickCount64();
        if (ticks < nextCapture) return;
        nextCapture = ticks + 100;
        const auto base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
        unsigned budget = 12;
        GraphLookup lookup = [&](const std::string& name) -> const GraphType& {
            auto found = schemas.find(name);
            if (budget && (found == schemas.end() || !found->second.complete) && schemas.size() < 128) {
                --budget;
                schemas[name] = readGraphType(WallMemory{}, reinterpret_cast<uintptr_t>(api->findClass(name.c_str())), name);
            }
            static const GraphType missing;
            found = schemas.find(name);
            return found == schemas.end() ? missing : found->second;
        };
        auto value = std::make_shared<EncounterHighlightFrame>(EncounterHighlightReader(WallMemory{}, base, *profile, lookup).capture(
            *selected, now, readLevelIdentity(WallMemory{}, base, *profile), encounterInspectorCodeMatches(WallMemory{}, base, *profile)));
        std::lock_guard<std::mutex> lock(gate);
        if (requested && sameEncounterHighlightSelection(*requested, *selected)) published = std::move(value);
    }
    void run() {
        EncounterHighlightLease lease;
        const auto directory = researchDirectory();
        const auto process = GetCurrentProcessId();
        const auto path = directory / (L"encounter-highlight-" + std::to_wstring(process) + L".request");
        const auto output = directory / (L"encounter-highlight-" + std::to_wstring(process) + L".tsv");
        for (;;) {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
            std::optional<EncounterHighlightRequest> next;
            bool removed = false;
            try {
                std::error_code error;
                const auto lengthOnDisk = std::filesystem::file_size(path, error);
                removed = error == std::errc::no_such_file_or_directory;
                if (labAppAvailable() && lengthOnDisk <= 4096 && !error) {
                    std::ifstream input(path, std::ios::binary);
                    std::array<char, 4097> bytes{};
                    input.read(bytes.data(), bytes.size());
                    const auto length = input.gcount();
                    if (length > 0 && length <= 4096) {
                        std::string line(bytes.data(), size_t(length));
                        if (!line.empty() && line.back() == '\n') line.pop_back();
                        if (!line.empty() && line.back() == '\r') line.pop_back();
                        next = parseEncounterHighlightRequest(line, process, encounterEpochMillis());
                    }
                }
                std::shared_ptr<const EncounterHighlightFrame> frame;
                {
                    std::lock_guard<std::mutex> lock(gate);
                    next = lease.update(next, encounterEpochMillis(), removed);
                    requested = next;
                    if (!next || !published || !sameEncounterHighlightSelection(published->request, *next)) published.reset();
                    frame = published;
                }
                if (frame && encounterHighlightFresh(frame->captured, encounterEpochMillis(), 1000)) {
                    const auto text = serializeEncounterHighlight(*frame);
                    auto temporary = output; temporary += L".tmp";
                    std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
                    out.write(text.data(), std::streamsize(text.size())); out.close();
                    if (out) MoveFileExW(temporary.c_str(), output.c_str(), MOVEFILE_REPLACE_EXISTING);
                }
            } catch (const std::filesystem::filesystem_error&) {
                std::lock_guard<std::mutex> lock(gate); requested.reset(); published.reset();
            }
        }
    }
    std::shared_ptr<const EncounterHighlightFrame> current() {
        std::lock_guard<std::mutex> lock(gate);
        const auto now = encounterEpochMillis();
        return labAppAvailable() && requested && published && published->status == "ready" &&
            sameEncounterHighlightSelection(*requested, published->request) &&
            encounterHighlightFresh(requested->created, now, 3000) && encounterHighlightFresh(published->captured, now, 350) ? published : nullptr;
    }
public:
    void connect() {
        if (!labAppAvailable()) return;
        if (!profile) profile = currentGameProfile();
        if (!profile) return;
        if (!started) {
            HMODULE pinned = nullptr;
            if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_PIN | GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, reinterpret_cast<LPCWSTR>(&callback), &pinned)) return;
            started = true;
            std::thread([this] { run(); }).detach();
        }
        if (registered) return;
        auto module = GetModuleHandleW(L"XINPUT1_3.dll");
        if (!module) return;
        auto getter = reinterpret_cast<const MeathookHudApi* (*)()>(GetProcAddress(module, "mh_api_get"));
        if (!getter) return;
        const auto* candidate = getter();
        MeathookHudApi copy{};
        if (!candidate || !WallMemory{}.get(reinterpret_cast<uintptr_t>(candidate), copy) || !copy.findClass || !copy.registerPreFrame) return;
        HMODULE pinned = nullptr;
        if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_PIN | GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, reinterpret_cast<LPCWSTR>(getter), &pinned)) return;
        api = candidate;
        registered = true;
        api->registerPreFrame(callback, this);
    }
    bool active() { return bool(current()); }
    void append(const GameCamera& camera, std::vector<Vertex>& vertices) {
        const auto frame = current();
        if (!frame || !profile) return;
        const auto base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
        if (readLevelIdentity(WallMemory{}, base, *profile) != frame->level ||
            !encounterHighlightIdentity(WallMemory{}, base, *profile, frame->manager) ||
            !encounterHighlightIdentity(WallMemory{}, base, *profile, frame->target)) return;
        ViewFilter filter(camera);
        if (filter.inView(frame->bounds)) appendEncounterHighlightBounds(vertices, *frame);
    }
};
static EncounterHighlightBridge& encounterHighlight() { static auto* channel = new EncounterHighlightBridge; return *channel; }
