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
#include "Config.h"

#include "Text.h"

namespace vcl {

const Station* CpdlcConfig::ByPosition(const std::string& positionId) const
{
    const std::string id = Upper(Trim(positionId));
    if (id.empty())
        return nullptr;
    for (const auto& s : stations)
        if (s.positionId == id)
            return &s;
    return nullptr;
}

const Station* CpdlcConfig::ByAddress(const std::string& address) const
{
    const std::string a = Upper(Trim(address));
    if (a.empty())
        return nullptr;
    for (const auto& s : stations)
        if (s.address == a)
            return &s;
    return nullptr;
}

const Station* CpdlcConfig::MatchStation(const std::string& positionId, const std::string& callsign) const
{
    const std::string pos = Upper(Trim(positionId));
    const std::string cs = Upper(Trim(callsign));
    // 1. Exact positionId match
    if (!pos.empty()) {
        for (const auto& s : stations)
            if (s.positionId == pos)
                return &s;
    }
    // 2. Exact callsign match (non-wildcard)
    if (!cs.empty()) {
        for (const auto& s : stations)
            if (s.positionId.find('*') == std::string::npos && s.positionId.find('?') == std::string::npos &&
                s.positionId == cs)
                return &s;
    }
    // 3. Glob match on callsign or positionId
    for (const auto& s : stations) {
        if (s.positionId.find('*') == std::string::npos && s.positionId.find('?') == std::string::npos)
            continue;
        if ((!cs.empty() && GlobMatch(s.positionId, cs)) || (!pos.empty() && GlobMatch(s.positionId, pos)))
            return &s;
    }
    return nullptr;
}

const DclTemplate* CpdlcConfig::Dcl(const std::string& airport, const std::string& type) const
{
    const std::string ap = Upper(airport), t = Upper(type);
    for (const auto& d : dcl)
        if (d.airport == ap && d.type == t)
            return &d;
    for (const auto& d : dcl)
        if (d.airport == "*" && d.type == t)
            return &d;
    return nullptr;
}

void ParseTopSkyCpdlc(const std::string& text, CpdlcConfig& out)
{
    for (const std::string& raw : Split(text, '\n')) {
        const std::string line = Trim(raw);
        if (line.empty() || StartsWith(line, "//") || line[0] == ';' || line[0] == '[')
            continue;
        const std::vector<std::string> f = Split(line, ':');
        const std::string key = Upper(Trim(f[0]));
        if (key == "LOGIN" && f.size() >= 4) {
            out.stations.push_back({Upper(Trim(f[1])), Trim(f[2]), Upper(Trim(f[3]))});
        } else if (key == "FREETEXT" && f.size() >= 3) {
            out.freeTexts.push_back({Upper(Trim(f[1])), Trim(Join(f, ":", 2))});
        } else if (key == "DCL" && f.size() >= 4) {
            out.dcl.push_back({Upper(Trim(f[1])), Upper(Trim(f[2])), Trim(Join(f, ":", 3))});
        }
    }
}

void ParseSettings(const std::string& text, Settings& s)
{
    for (const std::string& raw : Split(text, '\n')) {
        const std::string line = Trim(raw);
        if (line.empty() || StartsWith(line, "//") || line[0] == ';' || line[0] == '#')
            continue;
        const size_t eq = line.find('=');
        if (eq == std::string::npos)
            continue;
        const std::string key = Lower(Trim(line.substr(0, eq)));
        const std::string val = Trim(line.substr(eq + 1));
        const bool on = val == "1" || Lower(val) == "true" || Lower(val) == "yes";
        int n = 0;
        if (key == "autoconnect") s.autoConnect = on;
        else if (key == "autoacceptlogon") s.autoAcceptLogon = on;
        else if (key == "autotransfer") s.autoTransfer = on;
        else if (key == "setclearedlevel") s.setClearedLevel = on;
        else if (key == "setdirect") s.setDirect = on;
        else if (key == "setheading") s.setHeading = on;
        else if (key == "setspeed") s.setSpeed = on;
        else if (key == "setsquawk") s.setSquawk = on;
        else if (key == "sound") s.sound = on;
        else if (key == "soundfile") s.soundFile = val;
        else if (key == "pollmin" && ToInt(val, n)) s.pollMin = n < 20 ? 20 : n;
        else if (key == "pollmax" && ToInt(val, n)) s.pollMax = n;
        else if (key == "responsetimeout" && ToInt(val, n)) s.responseTimeout = n;
        else if (key == "minlogonlevel" && ToInt(val, n)) s.minLogonLevel = n;
        else if (key == "logonaltitudegraceseconds" && ToInt(val, n)) s.logonAltitudeGraceSeconds = n;
        else if (key == "transitionaltitudeft" && ToInt(val, n)) s.transitionAltitudeFt = n;
        else if (key == "failedlogoncooldownseconds" && ToInt(val, n)) s.failedLogonCooldownSeconds = n;
        else if (key == "station") s.station = Upper(val);
        else if (key == "dcldefaultaltitude" && ToInt(val, n)) s.dclDefaultAltitude = n;
        else if (key == "dclremark") s.dclRemark = val;
        else if (key == "radarbox") s.radarBox = on;
        else if (key == "radarboxidle") s.radarBoxIdle = on;
        else if (key == "radarboxx" && ToSignedInt(val, n)) s.radarBoxX = n;
        else if (key == "radarboxy" && ToSignedInt(val, n)) s.radarBoxY = n;
        else if (key == "radarboxfont" && !val.empty()) s.radarBoxFont = val;
        else if (key == "radarboxfontsize" && ToInt(val, n) && n >= 6 && n <= 40) s.radarBoxFontSize = n;
        else if (key == "downlinkline") s.downlinkLine = on;
        else if (key == "downlinkx" && ToSignedInt(val, n)) s.downlinkX = n;
        else if (key == "downlinky" && ToSignedInt(val, n)) s.downlinkY = n;
        else if (key == "taguplink") s.tagUplink = on;
        else if (key == "taguplinkdelay" && ToInt(val, n)) s.tagUplinkDelay = n;
        else if (key == "messagewindowrows" && ToInt(val, n) && n >= 1 && n <= 50) s.messageWindowRows = n;
    }
    if (s.pollMax < s.pollMin)
        s.pollMax = s.pollMin;
}

} // namespace vcl
