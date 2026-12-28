#pragma once

#include <cctype>
#include <string>

namespace pgn {

struct Tag {
    std::string name;
    std::string value;
};

inline Tag parseTag(const std::string& line) {
    const auto nameStart = line.find_first_not_of(" \t\r\n", 1);
    if (line.empty() || line[0] != '[' || nameStart == std::string::npos) {
        return {};
    }

    const auto nameEnd = line.find_first_of(" \t\r\n\"", nameStart);
    if (nameEnd == std::string::npos) {
        return {};
    }

    const auto openingQuote = line.find('"', nameEnd);
    if (openingQuote == std::string::npos) {
        return {};
    }

    Tag tag{line.substr(nameStart, nameEnd - nameStart), {}};
    for (auto i = openingQuote + 1; i < line.size(); ++i) {
        if (line[i] == '"') {
            return tag;
        }
        if (line[i] == '\\' && i + 1 < line.size()) {
            ++i;
        }
        tag.value += line[i];
    }
    return {};
}

enum class Variant { Standard, Chess960, Unsupported };

inline Variant parseVariant(const std::string& name) {
    std::string key;
    for (unsigned char ch : name) {
        if (!std::isspace(ch) && ch != '-' && ch != '_') {
            key += static_cast<char>(std::tolower(ch));
        }
    }

    if (key == "chess960" || key == "fischerrandom" || key == "fischerandom" ||
        key == "fischerrandomchess" || key == "fischerandomchess" || key == "freestylechess") {
        return Variant::Chess960;
    }
    if (key.empty() || key == "standard" || key == "standardchess" || key == "chess" ||
        key == "classical" || key == "normal" || key == "fromposition") {
        return Variant::Standard;
    }
    return Variant::Unsupported;
}

}
