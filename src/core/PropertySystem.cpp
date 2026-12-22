#include "plr/core/PropertySystem.h"

#include "plr/shader/ShaderCompiler.h"

#include <nlohmann/json.hpp>

#include <cstring>
#include <fstream>
#include <sstream>

namespace plr::core {
using json = nlohmann::json;

namespace {

template <class... Ts> struct Overloaded : Ts... {
    using Ts::operator()...;
};
template <class... Ts> Overloaded(Ts...) -> Overloaded<Ts...>;

const char* typeName(const PropertyValue& v) {
    return std::visit(Overloaded{[](bool) { return "bool"; }, [](int) { return "int"; },
                                 [](float) { return "float"; }, [](const glm::vec2&) { return "vec2"; },
                                 [](const glm::vec3&) { return "vec3"; },
                                 [](const glm::ivec2&) { return "ivec2"; },
                                 [](const glm::ivec3&) { return "ivec3"; }},
                      v);
}

json toJson(const PropertyValue& v) {
    return std::visit(
        Overloaded{[](bool x) -> json { return x; }, [](int x) -> json { return x; },
                   [](float x) -> json { return x; },
                   [](const glm::vec2& x) -> json { return {x.x, x.y}; },
                   [](const glm::vec3& x) -> json { return {x.x, x.y, x.z}; },
                   [](const glm::ivec2& x) -> json { return {x.x, x.y}; },
                   [](const glm::ivec3& x) -> json { return {x.x, x.y, x.z}; }},
        v);
}

PropertyValue fromJson(const std::string& type, const json& j) {
    auto fail = [&] { throw std::runtime_error("bad value for type " + type + ": " + j.dump()); };
    if (type == "bool") return j.is_boolean() ? j.get<bool>() : (fail(), false);
    if (type == "int") return j.is_number() ? j.get<int>() : (fail(), 0);
    if (type == "float") return j.is_number() ? j.get<float>() : (fail(), 0.f);
    const size_t n = (type == "vec2" || type == "ivec2") ? 2 : 3;
    if (!(type == "vec2" || type == "vec3" || type == "ivec2" || type == "ivec3"))
        throw std::runtime_error("unknown property type: " + type);
    if (!j.is_array() || j.size() != n) fail();
    if (type == "vec2") return glm::vec2(j[0].get<float>(), j[1].get<float>());
    if (type == "vec3") return glm::vec3(j[0].get<float>(), j[1].get<float>(), j[2].get<float>());
    if (type == "ivec2") return glm::ivec2(j[0].get<int>(), j[1].get<int>());
    return glm::ivec3(j[0].get<int>(), j[1].get<int>(), j[2].get<int>());
}

const char* roleName(PropertyRole r) {
    switch (r) {
    case PropertyRole::Button: return "button";
    case PropertyRole::Checkbox: return "checkbox";
    case PropertyRole::Color: return "color";
    default: return "default";
    }
}

PropertyRole parseRole(const std::string& s) {
    if (s == "button") return PropertyRole::Button;
    if (s == "checkbox") return PropertyRole::Checkbox;
    if (s == "color") return PropertyRole::Color;
    return PropertyRole::Default;
}

/// Size of the property as the shader declares it (std140 member size, bool as uint).
uint32_t shaderSize(const PropertyValue& v) {
    return std::visit(Overloaded{[](bool) { return 4u; }, [](int) { return 4u; },
                                 [](float) { return 4u; }, [](const glm::vec2&) { return 8u; },
                                 [](const glm::vec3&) { return 12u; },
                                 [](const glm::ivec2&) { return 8u; },
                                 [](const glm::ivec3&) { return 12u; }},
                      v);
}

} // namespace

PropertyValue clampValue(const PropertyValue& v, std::optional<double> lo,
                         std::optional<double> hi) {
    if (!lo && !hi) return v;
    auto cf = [&](float x) {
        if (lo) x = std::max(x, static_cast<float>(*lo));
        if (hi) x = std::min(x, static_cast<float>(*hi));
        return x;
    };
    auto ci = [&](int x) {
        if (lo) x = std::max(x, static_cast<int>(*lo));
        if (hi) x = std::min(x, static_cast<int>(*hi));
        return x;
    };
    return std::visit(
        Overloaded{[](bool x) -> PropertyValue { return x; },
                   [&](int x) -> PropertyValue { return ci(x); },
                   [&](float x) -> PropertyValue { return cf(x); },
                   [&](glm::vec2 x) -> PropertyValue { return glm::vec2(cf(x.x), cf(x.y)); },
                   [&](glm::vec3 x) -> PropertyValue { return glm::vec3(cf(x.x), cf(x.y), cf(x.z)); },
                   [&](glm::ivec2 x) -> PropertyValue { return glm::ivec2(ci(x.x), ci(x.y)); },
                   [&](glm::ivec3 x) -> PropertyValue {
                       return glm::ivec3(ci(x.x), ci(x.y), ci(x.z));
                   }},
        v);
}

PropertySystem::PropertySystem(std::vector<Property> properties)
    : properties_(std::move(properties)) {}

const Property* PropertySystem::find(const std::string& name) const {
    for (const auto& p : properties_)
        if (p.name == name) return &p;
    return nullptr;
}
Property* PropertySystem::find(const std::string& name) {
    return const_cast<Property*>(std::as_const(*this).find(name));
}

void PropertySystem::add(Property p) {
    if (find(p.name)) throw std::runtime_error("Duplicate property: " + p.name);
    properties_.push_back(std::move(p));
}

void PropertySystem::setDefault(const std::string& name, const PropertyValue& value) {
    Property* p = find(name);
    if (!p) throw std::runtime_error("Property not found: " + name);
    if (p->value.index() != value.index()) throw std::runtime_error("Property type mismatch: " + name);
    p->value = p->defaultValue = clampValue(value, p->min, p->max);
}

void PropertySystem::reset() {
    for (auto& p : properties_) p.value = p.defaultValue;
}

PropertySystem PropertySystem::fromJsonString(const std::string& text) {
    json arr;
    try {
        arr = json::parse(text);
    } catch (const json::exception& e) {
        throw std::runtime_error(std::string("invalid property JSON: ") + e.what());
    }
    if (!arr.is_array()) throw std::runtime_error("property JSON must be an array");
    PropertySystem sys;
    for (const auto& j : arr) {
        try {
            Property p;
            p.name = j.at("name").get<std::string>();
            const std::string type = j.at("type").get<std::string>();
            p.defaultValue = fromJson(type, j.at("default"));
            p.value = j.contains("value") ? fromJson(type, j.at("value")) : p.defaultValue;
            if (j.contains("min") && j["min"].is_number()) p.min = j["min"].get<double>();
            if (j.contains("max") && j["max"].is_number()) p.max = j["max"].get<double>();
            if (j.contains("role")) p.role = parseRole(j["role"].get<std::string>());
            p.label = j.value("label", "");
            p.advanced = j.value("advanced", false);
            sys.add(std::move(p));
        } catch (const json::exception& e) {
            throw std::runtime_error(std::string("invalid property entry: ") + e.what());
        }
    }
    return sys;
}

PropertySystem PropertySystem::fromJsonFile(const std::string& path) {
    std::ifstream f(path);
    if (!f) throw std::runtime_error("cannot open " + path);
    std::stringstream ss;
    ss << f.rdbuf();
    return fromJsonString(ss.str());
}

std::string PropertySystem::toJsonString() const {
    json arr = json::array();
    for (const auto& p : properties_) {
        json j;
        j["name"] = p.name;
        j["type"] = typeName(p.defaultValue);
        j["value"] = toJson(p.value);
        j["default"] = toJson(p.defaultValue);
        j["min"] = p.min ? json(*p.min) : json("n/a");
        j["max"] = p.max ? json(*p.max) : json("n/a");
        j["role"] = roleName(p.role);
        if (!p.label.empty()) j["label"] = p.label;
        if (p.advanced) j["advanced"] = true;
        arr.push_back(std::move(j));
    }
    return arr.dump(4);
}

void PropertySystem::saveJsonFile(const std::string& path) const {
    std::ofstream f(path);
    if (!f) throw std::runtime_error("cannot write " + path);
    f << toJsonString();
}

std::vector<std::string> PropertySystem::applyPreset(const PropertySystem& preset) {
    std::vector<std::string> missing;
    for (const auto& src : preset.properties_) {
        Property* dst = find(src.name);
        if (!dst || dst->value.index() != src.value.index()) {
            missing.push_back(src.name);
            continue;
        }
        dst->value = clampValue(src.value, dst->min, dst->max);
    }
    return missing;
}

std::vector<std::string>
PropertySystem::writeToBlock(const shader::BlockInfo& block, std::span<std::byte> out) const {
    std::vector<std::string> problems;
    for (const auto& m : block.members) {
        const Property* p = find(m.name);
        if (!p) {
            problems.push_back("shader member '" + m.name + "' has no property");
            continue;
        }
        if (shaderSize(p->value) != m.size) {
            problems.push_back("property '" + m.name + "' is " + typeName(p->value) + " (" +
                               std::to_string(shaderSize(p->value)) + " bytes) but the shader " +
                               "member is " + std::to_string(m.size) + " bytes");
            continue;
        }
        if (m.offset + m.size > out.size()) {
            problems.push_back("member '" + m.name + "' lies outside the output block");
            continue;
        }
        std::byte* dst = out.data() + m.offset;
        std::visit(Overloaded{[&](bool v) { const uint32_t u = v; std::memcpy(dst, &u, 4); },
                              [&](int v) { std::memcpy(dst, &v, 4); },
                              [&](float v) { std::memcpy(dst, &v, 4); },
                              [&](const glm::vec2& v) { std::memcpy(dst, &v, 8); },
                              [&](const glm::vec3& v) { std::memcpy(dst, &v, 12); },
                              [&](const glm::ivec2& v) { std::memcpy(dst, &v, 8); },
                              [&](const glm::ivec3& v) { std::memcpy(dst, &v, 12); }},
                   p->value);
    }
    return problems;
}

} // namespace plr::core
