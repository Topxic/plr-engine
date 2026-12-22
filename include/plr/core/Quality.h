#pragma once

#include "plr/core/PropertySystem.h"

#include <array>
#include <span>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace plr::core {

/// How much work an app gives the GPU. platform::suggestQuality picks one for the hardware.
enum class Quality { Low, Medium, High };
constexpr std::array<Quality, 3> kQualities{Quality::Low, Quality::Medium, Quality::High};

const char* toString(Quality quality); // "Low", "Medium", "High"
/// Upper or lower case; nothing for any other text.
std::optional<Quality> parseQuality(std::string_view text);

/// What an app changes per quality: values for some of its properties, and the size of its render
/// target. JSON: {"low": {"<property>": <number, bool or array>, "renderScale": 0.5}, "medium":
/// {...}, "high": {...}}. All three must name the same properties, so that switching leaves nothing
/// behind; renderScale is optional.
class QualityPresets {
public:
    /// Throw std::runtime_error on malformed input.
    static QualityPresets fromJsonString(const std::string& json);
    static QualityPresets fromJsonFile(const std::string& path);

    /// Sets value and default of the named properties, so "reset" keeps the quality. Each belongs to
    /// one of `systems`; throws std::runtime_error if it is in none or has another type.
    void apply(Quality quality, std::span<PropertySystem* const> systems) const;
    /// False once one of those properties has been changed to something else.
    bool matches(Quality quality, std::span<const PropertySystem* const> systems) const;

    /// Size of the render target relative to the size on screen, above 0 and at most 1.
    float renderScale(Quality quality) const { return levels_[size_t(quality)].renderScale; }

private:
    struct Setting {
        std::string name;
        std::vector<double> numbers; // components; one for scalars and bools
    };
    struct Level {
        std::vector<Setting> settings; // sorted by name
        float renderScale = 1.f;
    };
    std::array<Level, 3> levels_;
};

} // namespace plr::core
