#include "darling/shader/Reflection.h"

#include <nlohmann/json.hpp>

namespace darling::shader {
using json = nlohmann::json;

std::string blocksToJson(const std::vector<BlockInfo>& blocks) {
    json arr = json::array();
    for (const auto& b : blocks) {
        json members = json::array();
        for (const auto& m : b.members)
            members.push_back({{"name", m.name}, {"offset", m.offset}, {"size", m.size}});
        arr.push_back({{"name", b.name},
                       {"set", b.set},
                       {"binding", b.binding},
                       {"size", b.size},
                       {"uniform", b.isUniform},
                       {"members", members}});
    }
    return arr.dump(2);
}

bool blocksFromJson(const std::string& text, std::vector<BlockInfo>& blocks, std::string& error) {
    try {
        for (const auto& j : json::parse(text)) {
            BlockInfo b;
            b.name = j.at("name").get<std::string>();
            b.set = j.at("set").get<uint32_t>();
            b.binding = j.at("binding").get<uint32_t>();
            b.size = j.at("size").get<uint32_t>();
            b.isUniform = j.at("uniform").get<bool>();
            for (const auto& m : j.at("members"))
                b.members.push_back({m.at("name").get<std::string>(), m.at("offset").get<uint32_t>(),
                                     m.at("size").get<uint32_t>()});
            blocks.push_back(std::move(b));
        }
        return true;
    } catch (const std::exception& e) {
        error = e.what();
        return false;
    }
}

} // namespace darling::shader
