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
// Parser for `.covcl cpdlc ...` EuroScope dot commands. Portable and unit-testable.
#pragma once

#include <string>

namespace vcl {

enum class CpdlcCommandKind {
    None,
    Key,
    Connect,
    Disconnect,
    Text,
    Window,
    Help,
    Invalid
};

struct CpdlcCommand {
    CpdlcCommandKind kind = CpdlcCommandKind::None;
    std::string arg1;   // key code, optional station override, or aircraft callsign
    std::string arg2;   // free-text message body
    std::string error;  // human-readable usage/error message (never includes secret values)
};

// Returns true when sCommandLine starts with ".covcl cpdlc" (case-insensitive) and populates out.
bool ParseCpdlcCommand(const std::string& commandLine, CpdlcCommand& out);

} // namespace vcl
