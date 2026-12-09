#include "../src/viewer_settings_parser.h"
#include <cstdio>
#include <cstdlib>
#include <locale>
#include <string>

#if defined(_WINDOWS_) || defined(VK_VERSION_1_0)
#error The settings parser must not import Windows or Vulkan.
#endif

static void expect(bool valid, const char* message) {
    if (!valid) {
        std::fprintf(stderr, "FAIL: %s\n", message);
        std::exit(1);
    }
}

static void debugHudScale() {
    struct ScaleCase {
        const char* text;
        float expected;
    };
    for (const auto& test : {
        ScaleCase{ "0.5", .5f }, { "1.5", 1.5f }, { "3", 3.f },
        { "1e0", 1.f }, { "+1.25", 1.25f }, { "2.25", 2.25f }
    }) {
        float scale = 2;
        expect(parseDebugHudScale(test.text, scale) && scale == test.expected,
            "invariant scale values and inclusive endpoints retain their numeric value");
    }
    for (const char* text : {
        "", "0.499999999", "3.00000001", "nan", "inf", "1,5", "1x", "1 2", " 1", "1 ", "0x1.8p0", "1e"
    }) {
        float scale = 2;
        expect(!parseDebugHudScale(text, scale) && scale == 2,
            "invalid scale text preserves the prior value, including double-range failures before float rounding");
    }
    float scale = 2;
    expect(!parseDebugHudScale(std::string(33, '1'), scale) && scale == 2,
        "scale input longer than 32 characters is rejected without changing its destination");

    class CommaDecimal : public std::numpunct<char> {
        char do_decimal_point() const override { return ','; }
    };
    const auto previousLocale = std::locale();
    std::locale::global(std::locale(std::locale::classic(), new CommaDecimal));
    expect(parseDebugHudScale("1.5", scale) && scale == 1.5f,
        "scale parsing remains invariant when the application locale uses a comma decimal separator");
    std::locale::global(previousLocale);
}

static void volumeColor() {
    std::array<float, 3> color{};
    expect(parseVolumeColor(L"#123456", color) && color == std::array<float, 3>{ 18.f / 255, 52.f / 255, 86.f / 255 },
        "RGB channels use their own byte values and the original float normalization");
    expect(parseVolumeColor(L"#aBcD09", color) && color == std::array<float, 3>{ 171.f / 255, 205.f / 255, 9.f / 255 },
        "hex colors accept both letter cases");
    expect(parseVolumeColor(L"#000000", color) && color == std::array<float, 3>{ 0, 0, 0 },
        "black reaches each zero endpoint");
    expect(parseVolumeColor(L"#FFFFFF", color) && color == std::array<float, 3>{ 1, 1, 1 },
        "white reaches each one endpoint");
    const std::array<float, 3> previous{ .25f, .5f, .75f };
    for (const wchar_t* text : { L"", L"123456", L"#12345", L"#1234567", L"#12gg56", L" #123456", L"#123456 ", L"#12\u00e9567" }) {
        color = previous;
        expect(!parseVolumeColor(text, color) && color == previous,
            "invalid colors preserve all channels instead of applying a valid prefix");
    }
}

static void volumeOpacity() {
    struct OpacityCase {
        const wchar_t* text;
        float expected;
    };
    for (const auto& test : {
        OpacityCase{ L"0", 0.f }, { L"37", .37f }, { L"100", 1.f },
        { L"200", 1.f }, { L"-10", 0.f }, { L"+37", .37f }, { L" \t37", .37f },
        { L"999999999999999999999999999999", 1.f }, { L"-99999999999999999999999999999", 0.f }
    }) {
        float opacity = .5f;
        expect(parseVolumeOpacity(test.text, opacity) && opacity == test.expected,
            "opacity retains wcstol signs, leading whitespace, overflow saturation and percent clamping");
    }
    for (const wchar_t* text : { L"", L" ", L"37 ", L"37.0", L"37x", L"0x10", L"+", L"nan" }) {
        float opacity = .5f;
        expect(!parseVolumeOpacity(text, opacity) && opacity == .5f,
            "empty or incompletely consumed opacity text preserves the prior value");
    }
}

static void syncAnimationKey() {
    expect(parseSyncAnimationKey(L"Kill_AZaz09/front.back-1") == "Kill_AZaz09/front.back-1",
        "animation keys preserve case and the complete allowed ASCII alphabet");
    const std::wstring maximum(180, L'a');
    expect(parseSyncAnimationKey(maximum) == std::string(180, 'a'),
        "a complete 180-character animation key is accepted");
    expect(parseSyncAnimationKey(maximum + L'a').empty(),
        "an overlong animation key is rejected rather than truncated");
    expect(parseSyncAnimationKey(L"").empty(), "an empty animation key keeps automatic selection");
    for (const wchar_t* text : { L"kill front", L"kill:front", L"kill\\front", L"kill\nfront", L"kill_\u00e9", L"kill_\u0100" }) {
        expect(parseSyncAnimationKey(text).empty(),
            "one forbidden or non-ASCII character rejects the entire animation key");
    }
}

int main() {
    debugHudScale();
    volumeColor();
    volumeOpacity();
    syncAnimationKey();
    std::puts("PASS: standalone viewer setting values: invariant scale, RGB, wcstol opacity and bounded ASCII animation keys.");
}
