#pragma once
#include <string>
#include <sstream>

inline std::string escape_json(const std::string& s) {
    std::ostringstream o;
    for (char c : s) {
        if (c == '"') o << "\\\"";
        else if (c == '\\') o << "\\\\";
        else if (c == '\n') o << "\\n";
        else if (c == '\r') o << "\\r";
        else if (c == '\t') o << "\\t";
        else o << c;
    }
    return o.str();
}

inline std::string unescape_json(const std::string& s) {
    std::string res;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '\\' && i + 1 < s.size()) {
            char next = s[i + 1];
            if (next == 'n') res += '\n';
            else if (next == 'r') res += '\r';
            else if (next == 't') res += '\t';
            else if (next == '"') res += '"';
            else if (next == '\\') res += '\\';
            i++;
        } else res += s[i];
    }
    return res;
}
