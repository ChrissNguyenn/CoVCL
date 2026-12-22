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
// Configuration: TopSkyCPDLC.txt station/freetext/DCL tables and CPDLC plugin settings.
#pragma once

#include <string>
#include <vector>

namespace vcl {

// [STATIONS]  LOGIN:<logon address>:<unit name>:<EuroScope position id or controller callsign/glob>
struct Station {
    std::string address;     // Hoppie station, e.g. VVHA
    std::string name;        // spoken unit name, e.g. HANOI CTL
    std::string positionId;  // EuroScope position id (e.g. HN1) or callsign/glob (e.g. VVHM_*_CTR)
};

// [FREETEXT]  FREETEXT:<response attribute>:<text>
struct FreeText {
    std::string ra;
    std::string text;
};

// [DCL]  DCL:<departure airport or *>:<SID or AHDG>:<template with <placeholders>>
struct DclTemplate {
    std::string airport;
    std::string type;
    std::string text;
};

struct CpdlcConfig {
    std::vector<Station> stations;
    std::vector<FreeText> freeTexts;
    std::vector<DclTemplate> dcl;

    const Station* ByPosition(const std::string& positionId) const;
    const Station* ByAddress(const std::string& address) const;
    // Matches by exact EuroScope positionId first, then exact controller callsign, then glob pattern.
    const Station* MatchStation(const std::string& positionId, const std::string& callsign) const;
    // Template for a departure airport: its own line first, then '*'. type: "SID" or "AHDG".
    const DclTemplate* Dcl(const std::string& airport, const std::string& type) const;
};

void ParseTopSkyCpdlc(const std::string& text, CpdlcConfig& out);

// CPDLC settings: Key=Value lines, // or ; comments (also configurable via [cpdlc] in config.toml).
struct Settings {
    bool autoConnect = false;       // connect to Hoppie automatically when EuroScope connects as a controller
    bool autoAcceptLogon = true;    // auto-accept logons at/above minLogonLevel (or after altitude grace)
    bool autoTransfer = true;       // on handoff: NEXT DATA AUTHORITY + CONTACT, LOGOFF after WILCO
    bool setClearedLevel = true;    // on WILCO: set the EuroScope cleared level, direct, heading, speed, squawk
    bool setDirect = true;
    bool setHeading = true;
    bool setSpeed = true;
    bool setSquawk = true;
    bool sound = true;
    std::string soundFile;
    int pollMin = 45;               // Hoppie asks clients to poll at random 45-75 s intervals
    int pollMax = 75;
    int responseTimeout = 300;      // seconds before an unanswered uplink is marked as timed out
    int minLogonLevel = 150;        // minimum flight level for CPDLC logon and auto LOGOFF (0: off)
    int logonAltitudeGraceSeconds = 60;  // fail open when radar altitude is missing for this many seconds
    int transitionAltitudeFt = 9000;     // Vietnam transition altitude (ft)
    int failedLogonCooldownSeconds = 30; // cooldown after failed Hoppie logon before retrying the same key
    std::string station;            // fixed Hoppie station instead of the one of the position
    int dclDefaultAltitude = 9000;  // <cfl> when the flight plan has no cleared level
    std::string dclRemark;          // <rmk>
    // Clickable box next to the aircraft on the radar screen
    bool radarBox = true;
    bool radarBoxIdle = true;       // also for logged-on aircraft with nothing pending (DL)
    int radarBoxX = -24;            // centre of the box from the aircraft, pixels to the right and down
    int radarBoxY = 14;
    std::string radarBoxFont = "Arial";
    int radarBoxFontSize = 11;      // pixels
    // Pending downlink line under the aircraft on the radar screen
    bool downlinkLine = true;
    int downlinkX = -40;            // left end of the text from the aircraft, pixels to the right and down
    int downlinkY = 26;
    // Automatic CPDLC uplink when controller-assigned data changes on the tag (CFL, heading, speed, mach, direct)
    bool tagUplink = true;
    int tagUplinkDelay = 3;         // seconds a tag value must stay unchanged before sending
    // Maximum number of rows shown in the CPDLC message window on the radar screen
    int messageWindowRows = 12;
};

void ParseSettings(const std::string& text, Settings& s);

} // namespace vcl
