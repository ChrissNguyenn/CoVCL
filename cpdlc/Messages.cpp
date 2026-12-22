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
#include "Messages.h"

#include <cstdio>
#include <regex>

#include "Text.h"

namespace vcl {

std::string FormatLevel(int altitudeFt, int transitionAltitudeFt)
{
    if (altitudeFt > transitionAltitudeFt) {
        char buf[16];
        std::snprintf(buf, sizeof buf, "FL%03d", (altitudeFt + 50) / 100);
        return buf;
    }
    return std::to_string(altitudeFt) + " FT";
}

static Uplink Make(const std::string& text, const std::string& ra, Kind kind, int value = 0,
                   const std::string& point = "")
{
    Uplink u;
    u.text = text;
    u.ra = ra;
    u.kind = kind;
    u.value = value;
    u.point = point;
    return u;
}

Uplink Climb(int a, int ta) { return Make("CLIMB TO @" + FormatLevel(a, ta) + "@", "WU", Kind::Level, a); }
Uplink Descend(int a, int ta) { return Make("DESCEND TO @" + FormatLevel(a, ta) + "@", "WU", Kind::Level, a); }
Uplink Maintain(int a, int ta) { return Make("MAINTAIN @" + FormatLevel(a, ta) + "@", "WU", Kind::Level, a); }

Uplink DirectTo(const std::string& point)
{
    return Make("PROCEED DIRECT TO @" + Upper(point) + "@", "WU", Kind::Direct, 0, Upper(point));
}

Uplink FlyPresentHeading()
{
    return Make("FLY PRESENT HEADING", "WU", Kind::Heading, 0);
}

Uplink FlyHeading(int degrees)
{
    char buf[8];
    std::snprintf(buf, sizeof buf, "%03d", degrees % 360 == 0 ? 360 : degrees % 360);
    return Make(std::string("FLY HEADING @") + buf + "@", "WU", Kind::Heading, degrees);
}

Uplink MaintainSpeed(int knots)
{
    return Make("MAINTAIN @" + std::to_string(knots) + " KT@", "WU", Kind::Speed, knots);
}

Uplink MaintainMach(int machTimes100)
{
    char buf[8];
    std::snprintf(buf, sizeof buf, "M.%02d", machTimes100);
    return Make(std::string("MAINTAIN @") + buf + "@", "WU", Kind::Mach, machTimes100);
}

Uplink MaintainSpeedOrLess(int knots)
{
    return Make("MAINTAIN @" + std::to_string(knots) + " KT@ OR LESS", "WU", Kind::Speed, knots);
}

Uplink MaintainMachOrLess(int machTimes100)
{
    char buf[8];
    std::snprintf(buf, sizeof buf, "M.%02d", machTimes100);
    return Make(std::string("MAINTAIN @") + buf + "@ OR LESS", "WU", Kind::Mach, machTimes100);
}

Uplink MaintainSpeedOrGreater(int knots)
{
    return Make("MAINTAIN @" + std::to_string(knots) + " KT@ OR GREATER", "WU", Kind::Speed, knots);
}

Uplink MaintainMachOrGreater(int machTimes100)
{
    char buf[8];
    std::snprintf(buf, sizeof buf, "M.%02d", machTimes100);
    return Make(std::string("MAINTAIN @") + buf + "@ OR GREATER", "WU", Kind::Mach, machTimes100);
}

Uplink ResumeNormalSpeed()
{
    return Make("RESUME NORMAL SPEED", "WU", Kind::Speed, 0);
}

Uplink SquawkCode(const std::string& code) { return Make("SQUAWK @" + code + "@", "WU", Kind::Squawk, 0, code); }

Uplink SquawkIdent() { return Make("SQUAWK IDENT", "WU", Kind::Squawk); }

Uplink CheckStuckMicrophone(const std::string& frequency)
{
    return Make("CHECK STUCK MICROPHONE @" + Trim(frequency) + "@", "NE", Kind::FreeText, 0, Trim(frequency));
}

Uplink ContactUnit(const std::string& unitName, const std::string& frequency)
{
    return Make("CONTACT @" + Upper(unitName) + "@ @" + frequency + "@", "WU", Kind::Contact, 0, frequency);
}

Uplink MonitorUnit(const std::string& unitName, const std::string& frequency)
{
    return Make("MONITOR @" + Upper(unitName) + "@ @" + frequency + "@", "WU", Kind::Contact, 0, frequency);
}

Uplink NextDataAuthority(const std::string& station)
{
    return Make("NEXT DATA AUTHORITY @" + Upper(station) + "@", "NE", Kind::NextAuthority, 0, Upper(station));
}

Uplink Logoff() { return Make("LOGOFF", "N", Kind::Logoff); }
Uplink LogonAccepted() { return Make("LOGON ACCEPTED", "NE", Kind::LogonAccepted); }

Uplink CurrentAtcUnit(const std::string& station, const std::string& unitName)
{
    return Make("CURRENT ATC UNIT@_@" + Upper(station) + "@_@" + Upper(unitName), "NE", Kind::CurrentUnit);
}

Uplink Answer(const std::string& word) { return Make(Upper(word), "NE", Kind::Answer); }

Uplink Text(const std::string& text, const std::string& ra)
{
    return Make(Upper(Trim(text)), ra.empty() ? "R" : Upper(ra), Kind::FreeText);
}

int ParseLevel(const std::string& text)
{
    static const std::regex fl(R"(\bF(?:L)?\s?(\d{2,3})\b)");
    static const std::regex ft(R"(\b(\d{3,5})\s?(?:FT|FEET)?\b)");
    const std::string u = Upper(text);
    std::smatch m;
    if (std::regex_search(u, m, fl))
        return std::stoi(m[1].str()) * 100;
    if (std::regex_search(u, m, ft)) {
        const int v = std::stoi(m[1].str());
        return v >= 1000 ? v : v * 100;  // "350" alone is a flight level
    }
    return 0;
}

int ParseSpeed(const std::string& text)
{
    static const std::regex mach(R"((?:\bM(?:ACH)?\s?\.?|\s\.|^\.)(\d{2})\b)");
    static const std::regex kt(R"(\b(\d{2,3})\s?(?:KT|KTS|KNOTS)?\b)");
    const std::string u = Upper(Trim(text));
    std::smatch m;
    if (std::regex_search(u, m, mach))
        return -std::stoi(m[1].str());
    if (std::regex_search(u, m, kt))
        return std::stoi(m[1].str());
    return 0;
}

Request ParseRequest(const std::string& text)
{
    static const std::regex climb(R"(^REQUEST\s+(?:CLIMB|CLB)\s+(?:TO\s+)?(.+)$)");
    static const std::regex descend(R"(^REQUEST\s+(?:DESCENT|DESCEND|DES)\s+(?:TO\s+)?(.+)$)");
    static const std::regex level(R"(^REQUEST\s+(?:LEVEL\s+|ALTITUDE\s+)?(FL\s?\d{2,3}|\d{4,5}\s?FT)\b.*$)");
    static const std::regex direct(R"(^REQUEST\s+(?:DIRECT|DCT)\s+(?:TO\s+)?([A-Z0-9]{2,7})\b.*$)");
    static const std::regex heading(R"(^REQUEST\s+HEADING\s+(\d{1,3})\b.*$)");
    static const std::regex speed(R"(^REQUEST\s+(?:SPEED|MACH)\s+(.+)$)");
    Request r;
    const std::string u = SquashSpaces(Upper(text));
    std::smatch m;
    if (std::regex_match(u, m, climb)) {
        r.kind = Kind::Level, r.value = ParseLevel(m[1].str()), r.climb = 1;
    } else if (std::regex_match(u, m, descend)) {
        r.kind = Kind::Level, r.value = ParseLevel(m[1].str()), r.climb = -1;
    } else if (std::regex_match(u, m, level)) {
        r.kind = Kind::Level, r.value = ParseLevel(m[1].str());
    } else if (std::regex_match(u, m, direct)) {
        r.kind = Kind::Direct, r.point = m[1].str();
    } else if (std::regex_match(u, m, heading)) {
        r.kind = Kind::Heading, r.value = std::stoi(m[1].str());
    } else if (std::regex_match(u, m, speed)) {
        const int s = ParseSpeed(StartsWith(u, "REQUEST MACH") ? "M" + m[1].str() : m[1].str());
        if (s < 0)
            r.kind = Kind::Mach, r.value = -s;
        else if (s > 0)
            r.kind = Kind::Speed, r.value = s;
    }
    if ((r.kind == Kind::Level && r.value <= 0) || (r.kind == Kind::Heading && (r.value < 1 || r.value > 360)))
        r.kind = Kind::None;
    return r;
}

Uplink Grant(const Request& r, int currentAltitudeFt, int transitionAltitudeFt)
{
    switch (r.kind) {
    case Kind::Level: {
        const int dir = r.climb != 0 ? r.climb : (r.value > currentAltitudeFt ? 1 : -1);
        return dir > 0 ? Climb(r.value, transitionAltitudeFt) : Descend(r.value, transitionAltitudeFt);
    }
    case Kind::Direct:
        return DirectTo(r.point);
    case Kind::Heading:
        return FlyHeading(r.value);
    case Kind::Speed:
        return MaintainSpeed(r.value);
    case Kind::Mach:
        return MaintainMach(r.value);
    default:
        return Uplink();
    }
}

std::string ResponseWord(const std::string& text)
{
    const std::vector<std::string> w = SplitWs(Upper(text));
    if (w.empty())
        return "";
    for (const char* k : {"WILCO", "UNABLE", "STANDBY", "ROGER", "AFFIRM", "NEGATIVE"})
        if (w[0] == k)
            return k;
    return "";
}

DclRequest ParseDclRequest(const std::string& telex)
{
    static const std::regex re(
        R"(REQUEST\s+PRE-?DEP(?:ARTURE)?\s+CLEARANCE\s+(\S+)\s+(\S+)\s+TO\s+([A-Z]{4})\s+AT\s+([A-Z]{4})(?:\s+STAND\s+(\S+))?(?:\s+ATIS\s+([A-Z]))?)");
    DclRequest r;
    const std::string u = SquashSpaces(Upper(telex));
    std::smatch m;
    if (std::regex_search(u, m, re)) {
        r.ok = true;
        r.callsign = m[1].str();
        r.aircraftType = m[2].str();
        r.destination = m[3].str();
        r.departure = m[4].str();
        r.stand = m[5].matched ? m[5].str() : "";
        r.atis = m[6].matched ? m[6].str() : "";
    }
    return r;
}

std::string FillTemplate(const std::string& tmpl, const std::map<std::string, std::string>& values)
{
    std::string out;
    size_t i = 0;
    while (i < tmpl.size()) {
        const size_t open = tmpl.find('<', i);
        if (open == std::string::npos) {
            out += tmpl.substr(i);
            break;
        }
        const size_t close = tmpl.find('>', open);
        if (close == std::string::npos) {
            out += tmpl.substr(i);
            break;
        }
        out += tmpl.substr(i, open - i);
        const auto it = values.find(Lower(tmpl.substr(open + 1, close - open - 1)));
        if (it != values.end())
            out += it->second;
        i = close + 1;
    }
    return CollapseSpaces(out);
}

std::string ShortText(const std::string& text, size_t width)
{
    std::string s = Upper(text);
    s = ReplaceAll(s, "@_@", " ");
    s = ReplaceAll(s, "@", "");
    static const std::pair<const char*, const char*> abbrev[] = {
        {"REQUEST ", "RQ "}, {"PROCEED DIRECT TO ", "DCT "}, {"DIRECT TO ", "DCT "}, {"CLIMB TO ", "CLB "},
        {"DESCEND TO ", "DES "}, {"DESCENT TO ", "DES "}, {"MAINTAIN ", "MNT "}, {"CONTACT ", "CTC "},
        {"MONITOR ", "MON "}, {"FLY PRESENT HEADING", "PRSNT HDG"}, {"FLY HEADING ", "HDG "},
        {"HEADING ", "HDG "}, {"RESUME NORMAL SPEED", "NORM SPD"}, {"NEXT DATA AUTHORITY ", "NDA "},
        {"SQUAWK IDENT", "SQ IDENT"}, {"SQUAWK ", "SQ "}, {"CHECK STUCK MICROPHONE ", "STUCK MIC "},
        {"CURRENT ATC UNIT ", "CDA "}, {"PREDEP CLEARANCE", "DCL"}, {"STANDBY", "STBY"}};
    for (const auto& a : abbrev)
        s = ReplaceAll(s, a.first, a.second);
    s = CollapseSpaces(s);
    return s.size() > width ? s.substr(0, width) : s;
}

} // namespace vcl
