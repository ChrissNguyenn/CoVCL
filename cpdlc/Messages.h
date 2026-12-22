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
// CPDLC message texts: uplinks the controller sends, pilot requests, departure clearance (DCL).
//
// Parameters are framed with '@' as Hoppie clients expect ("CLIMB TO @FL350@").
#pragma once

#include <map>
#include <string>

namespace vcl {

enum class Kind {
    None,
    Level,           // value = altitude in feet
    Direct,          // point
    Heading,         // value = degrees (0 for present heading)
    Speed,           // value = knots (0 for resume normal speed)
    Mach,            // value = mach x 100
    Squawk,          // point = code (empty for ident)
    Contact,
    NextAuthority,
    Logoff,
    LogonAccepted,
    CurrentUnit,
    Dcl,
    FreeText,
    Answer           // UNABLE (UM0), STANDBY (UM1), ROGER ... to a pilot message
};

struct Uplink {
    std::string text;
    std::string ra = "NE";   // response attribute the pilot must use: WU, AN, R, Y, N, NE
    Kind kind = Kind::None;
    int value = 0;
    std::string point;
};

// "FL350" above the transition altitude, "5000 FT" at or below it.
std::string FormatLevel(int altitudeFt, int transitionAltitudeFt);

// Standard ICAO Doc 4444 / Hoppie CPDLC uplinks:
Uplink Climb(int altitudeFt, int transitionAltitudeFt);             // UM20
Uplink Descend(int altitudeFt, int transitionAltitudeFt);           // UM23
Uplink Maintain(int altitudeFt, int transitionAltitudeFt);          // UM19
Uplink DirectTo(const std::string& point);                          // UM74
Uplink FlyPresentHeading();                                         // UM96
Uplink FlyHeading(int degrees);                                     // UM190
Uplink MaintainSpeed(int knots);                                    // UM106
Uplink MaintainMach(int machTimes100);                              // UM106 (Mach)
Uplink MaintainSpeedOrLess(int knots);                              // UM108
Uplink MaintainMachOrLess(int machTimes100);                        // UM108 (Mach)
Uplink MaintainSpeedOrGreater(int knots);                           // UM109
Uplink MaintainMachOrGreater(int machTimes100);                     // UM109 (Mach)
Uplink ResumeNormalSpeed();                                         // UM116
Uplink ContactUnit(const std::string& unitName, const std::string& frequency);  // UM117
Uplink MonitorUnit(const std::string& unitName, const std::string& frequency);  // UM120b
Uplink NextDataAuthority(const std::string& station);               // UM160
Uplink SquawkCode(const std::string& code);                         // UM123
Uplink CheckStuckMicrophone(const std::string& frequency);          // UM157
Uplink SquawkIdent();                                               // UM179
Uplink Logoff();                                                    // LOGOFF
Uplink LogonAccepted();                                             // LOGON ACCEPTED
Uplink CurrentAtcUnit(const std::string& station, const std::string& unitName);
Uplink Answer(const std::string& word);                             // UM0 UNABLE, UM1 STANDBY, ROGER ...
Uplink Text(const std::string& text, const std::string& ra);

// "FL350", "FL 350", "F350", "35000FT", "35000 FT", "35000" -> feet; 0 if none.
int ParseLevel(const std::string& text);
// "250", "250KT" -> knots; "M.78", "M78", ".78", "MACH .78" -> mach x 100 (negative to tell them apart: -78).
int ParseSpeed(const std::string& text);

// A pilot request (DM6 level, DM18 speed/mach, DM22 direct, heading) and the clearance that grants it.
struct Request {
    Kind kind = Kind::None;
    int value = 0;           // feet, degrees, knots or -mach
    std::string point;
    int climb = 0;           // +1 climb, -1 descent, 0 unknown (decide from the current level)
};

Request ParseRequest(const std::string& text);
// The uplink that grants a request; text empty if the request is not one of the known kinds.
Uplink Grant(const Request& r, int currentAltitudeFt, int transitionAltitudeFt);

// First word of a pilot response: WILCO, UNABLE, STANDBY, ROGER, AFFIRM, NEGATIVE; empty otherwise.
std::string ResponseWord(const std::string& text);

// Telex "REQUEST PREDEP CLEARANCE <callsign> <type> TO <ades> AT <adep> STAND <stand> ATIS <letter>".
struct DclRequest {
    bool ok = false;
    std::string callsign, aircraftType, destination, departure, stand, atis;
};
DclRequest ParseDclRequest(const std::string& telex);

// Replaces <placeholder> (case-insensitive) by values[lower-case name]; unknown ones become empty.
std::string FillTemplate(const std::string& tmpl, const std::map<std::string, std::string>& values);

// Up to 15 characters for a EuroScope list cell ("CLIMB TO @FL350@" -> "CLB FL350").
std::string ShortText(const std::string& text, size_t width = 15);

} // namespace vcl
