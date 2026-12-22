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
#include "Hoppie.h"

#include "Text.h"

namespace vcl {

namespace {

// Content of the brace group that opens at s[open], and the index of its closing brace.
bool Group(const std::string& s, size_t open, std::string& inner, size_t& close)
{
    int depth = 0;
    for (size_t i = open; i < s.size(); ++i) {
        if (s[i] == '{')
            ++depth;
        else if (s[i] == '}' && --depth == 0) {
            inner = s.substr(open + 1, i - open - 1);
            close = i;
            return true;
        }
    }
    return false;
}

bool AllDigits(const std::string& s)
{
    return !s.empty() && s.find_first_not_of("0123456789") == std::string::npos;
}

} // namespace

HoppieReply ParseReply(const std::string& body)
{
    HoppieReply r;
    const std::string s = Trim(body);
    const std::string head = Upper(s.substr(0, 5));
    if (StartsWith(head, "OK")) {
        r.ok = true;
        size_t i = 2;
        for (;;) {
            const size_t open = s.find('{', i);
            if (open == std::string::npos)
                break;
            std::string inner;
            size_t close = 0;
            if (!Group(s, open, inner, close))
                break;
            HoppieMessage m;
            const size_t pb = inner.find('{');
            std::vector<std::string> t = SplitWs(pb == std::string::npos ? inner : inner.substr(0, pb));
            if (t.size() >= 3 && AllDigits(t[0]))  // "peek" replies carry a message id first
                t.erase(t.begin());
            if (t.size() >= 2) {
                m.from = Upper(t[0]);
                m.type = Lower(t[1]);
                if (pb != std::string::npos) {
                    std::string packet;
                    size_t pc = 0;
                    m.packet = Group(inner, pb, packet, pc) ? packet : inner.substr(pb + 1);
                } else {
                    m.packet = Join(t, " ", 2);
                }
                r.messages.push_back(m);
            }
            i = close + 1;
        }
    } else if (StartsWith(head, "ERROR")) {
        const size_t open = s.find('{');
        std::string inner;
        size_t close = 0;
        r.error = (open != std::string::npos && Group(s, open, inner, close)) ? Trim(inner) : Trim(s.substr(5));
    } else {
        r.error = s.empty() ? "empty reply" : s.substr(0, 200);
    }
    return r;
}

std::string UrlEncode(const std::string& s)
{
    static const char* hex = "0123456789ABCDEF";
    std::string out;
    for (unsigned char c : s) {
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_' ||
            c == '.' || c == '~') {
            out += static_cast<char>(c);
        } else {
            out += '%';
            out += hex[c >> 4];
            out += hex[c & 15];
        }
    }
    return out;
}

std::string FormBody(const std::string& logon, const std::string& from, const std::string& to,
                     const std::string& type, const std::string& packet)
{
    return "logon=" + UrlEncode(logon) + "&from=" + UrlEncode(from) + "&to=" + UrlEncode(to) +
           "&type=" + UrlEncode(type) + "&packet=" + UrlEncode(packet);
}

bool ParseCpdlc(const std::string& packet, CpdlcPacket& out)
{
    const std::string p = Trim(packet);
    if (Upper(p.substr(0, 7)) != "/DATA2/")
        return false;
    const std::string rest = p.substr(7);
    const size_t a = rest.find('/');
    if (a == std::string::npos)
        return false;
    const size_t b = rest.find('/', a + 1);
    if (b == std::string::npos)
        return false;
    const size_t c = rest.find('/', b + 1);
    if (c == std::string::npos)
        return false;
    out.min = ToIntOr(rest.substr(0, a), -1);
    out.mrn = ToIntOr(rest.substr(a + 1, b - a - 1), -1);
    out.ra = Upper(Trim(rest.substr(b + 1, c - b - 1)));
    out.text = Trim(rest.substr(c + 1));
    return true;
}

std::string BuildCpdlc(int min, int mrn, const std::string& ra, const std::string& text)
{
    return "/data2/" + std::to_string(min) + "/" + (mrn >= 0 ? std::to_string(mrn) : std::string()) + "/" + ra +
           "/" + text;
}

} // namespace vcl
