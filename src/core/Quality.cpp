#include "plr/core/Quality.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <type_traits>
#include <utility>

namespace plr::core {
using json = nlohmann::json;

namespace {

/// `numbers` as the type that `like` holds.
PropertyValue convert(const std::string& name, const std::vector<double>& numbers, const PropertyValue& like) {
    return std::visit(
        [&](const auto& v) -> PropertyValue {
            using T = std::decay_t<decltype(v)>;
            size_t count = 1;
            if constexpr (!std::is_arithmetic_v<T>) count = size_t(T::length());
            if (numbers.size() != count)
                throw std::runtime_error("quality setting " + name + " needs " + std::to_string(count) + " number(s)");
            if constexpr (std::is_same_v<T, bool>) {
                return numbers[0] != 0;
            } else if constexpr (std::is_arithmetic_v<T>) {
                return T(numbers[0]);
            } else {
                T out;
                for (size_t i = 0; i < count; ++i)
                    out[typename T::length_type(i)] = typename T::value_type(numbers[i]);
                return out;
            }
        },
        like);
}

/// The property called `name` and the system it is in.
template <typename System>
std::pair<System*, const Property*> find(const std::string& name, std::span<System* const> systems) {
    for (System* s : systems)
        for (const Property& p : s->all())
            if (p.name == name) return {s, &p};
    throw std::runtime_error("quality setting " + name + " has no property");
}

double number(const std::string& name, const json& j) {
    if (j.is_boolean()) return j.get<bool>() ? 1 : 0;
    if (j.is_number()) return j.get<double>();
    throw std::runtime_error("bad quality setting " + name + ": " + j.dump());
}

} // namespace

const char* toString(Quality quality) {
    switch (quality) {
    case Quality::Low: return "Low";
    case Quality::Medium: return "Medium";
    default: return "High";
    }
}

std::optional<Quality> parseQuality(std::string_view text) {
    for (Quality q : kQualities) {
        const std::string_view name = toString(q);
        if (std::equal(text.begin(), text.end(), name.begin(), name.end(), [](unsigned char a, unsigned char b) {
                return std::tolower(a) == std::tolower(b);
            }))
            return q;
    }
    return {};
}

QualityPresets QualityPresets::fromJsonString(const std::string& text) {
    json root;
    try {
        root = json::parse(text);
    } catch (const json::exception& e) {
        throw std::runtime_error(std::string("invalid quality JSON: ") + e.what());
    }
    QualityPresets presets;
    for (Quality q : kQualities) {
        std::string key = toString(q);
        key[0] = char(std::tolower(key[0]));
        if (!root.is_object() || !root.contains(key) || !root[key].is_object())
            throw std::runtime_error("quality JSON has no object \"" + key + "\"");
        Level& level = presets.levels_[size_t(q)];
        for (const auto& [name, value] : root[key].items()) { // sorted by name
            if (name == "renderScale") {
                level.renderScale = float(number(name, value));
                if (!(level.renderScale > 0.f && level.renderScale <= 1.f))
                    throw std::runtime_error("renderScale must be above 0 and at most 1");
                continue;
            }
            Setting setting{name, {}};
            if (value.is_array())
                for (const json& component : value) setting.numbers.push_back(number(name, component));
            else
                setting.numbers.push_back(number(name, value));
            level.settings.push_back(std::move(setting));
        }
        if (!std::equal(level.settings.begin(), level.settings.end(), presets.levels_[0].settings.begin(),
                        presets.levels_[0].settings.end(),
                        [](const Setting& a, const Setting& b) { return a.name == b.name; }))
            throw std::runtime_error("quality \"" + key + "\" does not set the same properties as \"low\"");
    }
    return presets;
}

QualityPresets QualityPresets::fromJsonFile(const std::string& path) {
    std::ifstream f(path);
    if (!f) throw std::runtime_error("cannot open " + path);
    std::stringstream ss;
    ss << f.rdbuf();
    return fromJsonString(ss.str());
}

void QualityPresets::apply(Quality quality, std::span<PropertySystem* const> systems) const {
    for (const Setting& s : levels_[size_t(quality)].settings) {
        const auto [system, property] = find(s.name, systems);
        system->setDefault(s.name, convert(s.name, s.numbers, property->value));
    }
}

bool QualityPresets::matches(Quality quality, std::span<const PropertySystem* const> systems) const {
    const auto& settings = levels_[size_t(quality)].settings;
    return std::all_of(settings.begin(), settings.end(), [&](const Setting& s) {
        const Property& p = *find(s.name, systems).second;
        return p.value == clampValue(convert(s.name, s.numbers, p.value), p.min, p.max);
    });
}

} // namespace plr::core
