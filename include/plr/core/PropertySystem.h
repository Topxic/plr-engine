#pragma once

#include <glm/glm.hpp>

#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <stdexcept>
#include <variant>
#include <vector>

namespace plr::shader {
struct BlockInfo;
}

namespace plr::core {

using PropertyValue = std::variant<bool, int, float, glm::vec2, glm::vec3, glm::ivec2, glm::ivec3>;

enum class PropertyRole { Default, Checkbox, Button, Color };

struct Property {
    std::string name;
    PropertyValue value;
    PropertyValue defaultValue;
    /// Scalar bounds applied to every component (the preset JSON format).
    std::optional<double> min, max;
    PropertyRole role = PropertyRole::Default;
    /// Text shown in the user interface; empty = the name.
    std::string label = {};
    /// Expert setting: panels show it folded away under "Advanced".
    bool advanced = false;
};

/// Single source of parameters (plan §5.5): feeds the ImGui panel, the HTML controls and the
/// shader uniform block, and loads/saves the JSON presets of the old projects unchanged.
class PropertySystem {
public:
    PropertySystem() = default;
    explicit PropertySystem(std::vector<Property> properties);

    /// Preset format: array of {name, type, default, [value], min|"n/a", max|"n/a", role, [label],
    /// [advanced]}.
    /// Throws std::runtime_error on malformed input.
    static PropertySystem fromJsonString(const std::string& json);
    static PropertySystem fromJsonFile(const std::string& path);
    std::string toJsonString() const;
    void saveJsonFile(const std::string& path) const;

    /// Applies "value" fields of a preset onto existing properties (unknown names are ignored,
    /// values are clamped to the declared bounds). Returns the names that were not found.
    std::vector<std::string> applyPreset(const PropertySystem& preset);

    void add(Property p);
    /// Makes `value` (clamped to the bounds) both the default and the current value. Throws
    /// std::runtime_error for unknown names or type mismatches.
    void setDefault(const std::string& name, const PropertyValue& value);
    void reset();
    bool has(const std::string& name) const { return find(name) != nullptr; }
    const std::vector<Property>& all() const { return properties_; }

    /// Throws std::runtime_error for unknown names or type mismatches.
    template <typename T> T get(const std::string& name) const;
    /// Clamps to [min, max] when bounds exist.
    template <typename T> void set(const std::string& name, T value);

    /// Writes every property that matches a member of `block` into `out` at the reflected offset
    /// (bool -> uint32). Returns problems: block members without a property, and size mismatches
    /// between the property type and the shader member. Empty means the layout is consistent.
    std::vector<std::string> writeToBlock(const shader::BlockInfo& block,
                                          std::span<std::byte> out) const;

private:
    const Property* find(const std::string& name) const;
    Property* find(const std::string& name);
    std::vector<Property> properties_;
};

template <typename T> T PropertySystem::get(const std::string& name) const {
    const Property* p = find(name);
    if (!p) throw std::runtime_error("Property not found: " + name);
    const T* v = std::get_if<T>(&p->value);
    if (!v) throw std::runtime_error("Property type mismatch: " + name);
    return *v;
}

PropertyValue clampValue(const PropertyValue& v, std::optional<double> lo,
                         std::optional<double> hi);

template <typename T> void PropertySystem::set(const std::string& name, T value) {
    Property* p = find(name);
    if (!p) throw std::runtime_error("Property not found: " + name);
    if (!std::holds_alternative<T>(p->value))
        throw std::runtime_error("Property type mismatch: " + name);
    p->value = clampValue(PropertyValue(value), p->min, p->max);
}

} // namespace plr::core
