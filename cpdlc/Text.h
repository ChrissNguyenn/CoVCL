// CoVCL - EuroScope plugin for VCLvACC
// Copyright (C) 2026 VCLvACC (based on CoFrance by Pierre Ferran)
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU General Public License for more details.
//
// You should have received a copy of the GNU General Public License
// along with this program.  If not, see <https://www.gnu.org/licenses/>.
//
// Small string helpers shared by the CPDLC core and plugin.
#pragma once

#include <algorithm>
#include <cctype>
#include <string>
#include <vector>

namespace vcl {

inline std::string Trim(const std::string& s)
{
    const size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos)
        return "";
    const size_t b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}

inline std::string Upper(std::string s)
{
    for (auto& c : s)
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return s;
}

inline std::string Lower(std::string s)
{
    for (auto& c : s)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

inline bool StartsWith(const std::string& s, const std::string& prefix)
{
    return s.size() >= prefix.size() && s.compare(0, prefix.size(), prefix) == 0;
}

inline std::vector<std::string> SplitWs(const std::string& s)
{
    std::vector<std::string> out;
    std::string cur;
    for (char c : s) {
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
            if (!cur.empty())
                out.push_back(cur), cur.clear();
        } else {
            cur += c;
        }
    }
    if (!cur.empty())
        out.push_back(cur);
    return out;
}

inline std::vector<std::string> Split(const std::string& s, char sep)
{
    std::vector<std::string> out;
    size_t start = 0;
    for (;;) {
        const size_t p = s.find(sep, start);
        out.push_back(s.substr(start, p == std::string::npos ? std::string::npos : p - start));
        if (p == std::string::npos)
            return out;
        start = p + 1;
    }
}

inline std::string Join(const std::vector<std::string>& parts, const std::string& sep, size_t from = 0)
{
    std::string out;
    for (size_t i = from; i < parts.size(); ++i) {
        if (i > from)
            out += sep;
        out += parts[i];
    }
    return out;
}

inline std::string ReplaceAll(std::string s, const std::string& from, const std::string& to)
{
    if (from.empty())
        return s;
    size_t p = 0;
    while ((p = s.find(from, p)) != std::string::npos) {
        s.replace(p, from.size(), to);
        p += to.size();
    }
    return s;
}

// Single spaces between words.
inline std::string SquashSpaces(const std::string& s)
{
    return Join(SplitWs(s), " ");
}

// Single spaces only, no space before '.' or ',' (for filled-in templates).
inline std::string CollapseSpaces(const std::string& s)
{
    std::string out;
    for (char c : s) {
        if (c == ' ' && (out.empty() || out.back() == ' '))
            continue;
        if ((c == '.' || c == ',') && !out.empty() && out.back() == ' ')
            out.pop_back();
        out += c;
    }
    return Trim(out);
}

inline bool ToInt(const std::string& s, int& out)
{
    const std::string t = Trim(s);
    if (t.empty() || t.size() > 9)
        return false;
    int v = 0;
    for (char c : t) {
        if (c < '0' || c > '9')
            return false;
        v = v * 10 + (c - '0');
    }
    out = v;
    return true;
}

// Like ToInt, with an optional leading - or +.
inline bool ToSignedInt(const std::string& s, int& out)
{
    const std::string t = Trim(s);
    if (t.empty() || (t[0] != '-' && t[0] != '+'))
        return ToInt(t, out);
    int v = 0;
    if (!ToInt(t.substr(1), v))
        return false;
    out = t[0] == '-' ? -v : v;
    return true;
}

inline int ToIntOr(const std::string& s, int fallback)
{
    int v = 0;
    return ToInt(s, v) ? v : fallback;
}

// Case-insensitive glob matching supporting '*' and '?' wildcards.
inline bool GlobMatch(const std::string& pattern, const std::string& text)
{
    const std::string p = Upper(pattern);
    const std::string t = Upper(text);
    size_t pi = 0, ti = 0;
    size_t star = std::string::npos, match = 0;
    while (ti < t.size()) {
        if (pi < p.size() && (p[pi] == '?' || p[pi] == t[ti])) {
            ++pi;
            ++ti;
        } else if (pi < p.size() && p[pi] == '*') {
            star = pi++;
            match = ti;
        } else if (star != std::string::npos) {
            pi = star + 1;
            ti = ++match;
        } else {
            return false;
        }
    }
    while (pi < p.size() && p[pi] == '*')
        ++pi;
    return pi == p.size();
}

} // namespace vcl
