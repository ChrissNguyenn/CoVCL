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
// Per-aircraft CPDLC badge status, short message, colour tone, and pending downlink line. No EuroScope code.
#pragma once

#include <string>

#include "Session.h"

namespace vcl {

enum class Tone { None, Request, Standby, Waiting, Unable, Error, LoggedOn, Ended };

struct Badge {
    std::string status;   // LOG? DCL? REQ STBY SENT XFR UNABL NEG NOANS DL DCL DCL+ END, empty: nothing
    std::string message;  // the message the status is about, at most 15 characters
    Tone tone = Tone::None;
    bool blink = false;   // waits for the controller (logon, pilot request, DCL request)
    bool box = false;     // gets a box next to the aircraft on the radar displays
};

// recentSeconds: how long an UNABLE, a NEGATIVE or an uplink without answer stays shown.
Badge BadgeFor(const Aircraft& ac, long long now, int recentSeconds = 120);

// Pending pilot downlink line drawn in blue under the aircraft on the radar displays.
struct Downlink {
    bool shown = false;
    std::string text;      // short text to draw (includes "  N" when count > 1)
    std::string fullText;  // full request text for the tooltip
    int count = 0;         // number of unanswered downlinks tracked on this aircraft
};

Downlink DownlinkLine(const Aircraft& ac);

// DCL cross-check badge against EuroScope ground state.
Badge DclBadge(char vsmrState, const std::string& groundState);

} // namespace vcl
