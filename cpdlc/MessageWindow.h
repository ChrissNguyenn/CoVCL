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
// Portable model for the CPDLC message window: recent messages across all aircraft and the
// answer buttons that apply to a selected row. No EuroScope or Windows code.
#pragma once

#include <cstddef>
#include <string>
#include <vector>

#include "Badge.h"
#include "Session.h"

namespace vcl {

enum class RowAction { None, Logon, Request, Dcl };

struct MessageRow {
    std::string time;       // HHMM UTC
    std::string callsign;
    bool uplink = false;    // false: downlink, true: uplink
    std::string text;       // short text for the table; includes " (tag)" when fromTag
    std::string fullText;   // clean full text (no '@') for selection bar and tooltip
    std::string status;     // OPEN, STANDBY, WILCO, UNABLE, NEGATIVE, NO ANSWER, ANSWERED, ...
    Tone tone = Tone::LoggedOn;
    RowAction action = RowAction::None;
    bool fromTag = false;
    size_t logIndex = 0;    // index in Aircraft::log
    long long rawTime = 0;  // original epoch seconds
    long long seq = 0;      // insertion order tie-breaker
};

enum class WindowButtonKind {
    AcceptLogon,
    RejectLogon,
    AcceptRequest,
    AnswerRequest,  // arg is STANDBY, UNABLE, or UNABLE DUE TRAFFIC
    SendDcl,
    RejectDcl
};

struct WindowButton {
    WindowButtonKind kind = WindowButtonKind::AnswerRequest;
    std::string label;
    std::string arg;
};

// Title bar text: "CPDLC - <station> / <unit name>" (falls back cleanly when not connected).
std::string MessageWindowTitle(const std::string& station, const std::string& unitName);

// Formats Unix epoch seconds as "HHMM" UTC.
std::string FormatUtcHHMM(long long epochSeconds);

// Builds up to maxRows message rows across all aircraft in core, newest first.
std::vector<MessageRow> MessageWindowRows(const Core& core, int maxRows = 12, size_t textWidth = 32);

// Returns the answer buttons that apply to a selected row.
// For RowAction::Request, currentAltitudeFt and transitionAltitudeFt compute the ACCEPT: <grant> label.
std::vector<WindowButton> MessageWindowButtons(const MessageRow& row, int currentAltitudeFt = 0,
                                               int transitionAltitudeFt = 0);

// EuroScope calls an edit popup's function more than once (Enter, then again when the popup closes), which sent
// every typed message twice. Act on the first call of the popup last opened only.
struct EditPopupGuard {
    int open = 0;
    void Opened(int fn) { open = fn; }
    bool Accept(int fn)
    {
        if (fn == 0 || open != fn)
            return false;
        open = 0;
        return true;
    }
};

} // namespace vcl
