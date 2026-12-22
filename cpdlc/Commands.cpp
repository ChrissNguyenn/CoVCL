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
#include "Commands.h"

#include "Text.h"

namespace vcl {

bool ParseCpdlcCommand(const std::string& commandLine, CpdlcCommand& out)
{
    out = CpdlcCommand{};
    const std::string trimmed = Trim(commandLine);
    const std::string lower = Lower(trimmed);
    if (lower == ".covcl cpdlc") {
        out.kind = CpdlcCommandKind::Help;
        out.error = "Usage: .covcl cpdlc key <code> | connect [station] | disconnect | text <callsign> <message> | window";
        return true;
    }
    if (!StartsWith(lower, ".covcl cpdlc "))
        return false;

    const std::string rest = Trim(trimmed.substr(13));
    if (rest.empty()) {
        out.kind = CpdlcCommandKind::Help;
        out.error = "Usage: .covcl cpdlc key <code> | connect [station] | disconnect | text <callsign> <message> | window";
        return true;
    }

    const size_t sp = rest.find_first_of(" \t");
    const std::string sub = Lower(sp == std::string::npos ? rest : rest.substr(0, sp));
    const std::string afterSub = sp == std::string::npos ? "" : Trim(rest.substr(sp + 1));

    if (sub == "key") {
        if (afterSub.empty()) {
            out.kind = CpdlcCommandKind::Invalid;
            out.error = "Usage: .covcl cpdlc key <hoppie-logon-code>";
            return true;
        }
        // Reject whitespace inside a logon code to prevent malformed input.
        if (afterSub.find_first_of(" \t\r\n") != std::string::npos) {
            out.kind = CpdlcCommandKind::Invalid;
            out.error = "Hoppie logon code must not contain spaces";
            return true;
        }
        out.kind = CpdlcCommandKind::Key;
        out.arg1 = afterSub;
        return true;
    }

    if (sub == "connect") {
        out.kind = CpdlcCommandKind::Connect;
        if (!afterSub.empty()) {
            const auto parts = SplitWs(afterSub);
            if (!parts.empty())
                out.arg1 = Upper(parts[0]);
        }
        return true;
    }

    if (sub == "disconnect") {
        out.kind = CpdlcCommandKind::Disconnect;
        return true;
    }

    if (sub == "window") {
        out.kind = CpdlcCommandKind::Window;
        return true;
    }

    if (sub == "text") {
        const size_t sp2 = afterSub.find_first_of(" \t");
        if (afterSub.empty() || sp2 == std::string::npos) {
            out.kind = CpdlcCommandKind::Invalid;
            out.error = "Usage: .covcl cpdlc text <callsign> <message>";
            return true;
        }
        const std::string cs = Upper(Trim(afterSub.substr(0, sp2)));
        const std::string msg = Trim(afterSub.substr(sp2 + 1));
        if (cs.empty() || msg.empty()) {
            out.kind = CpdlcCommandKind::Invalid;
            out.error = "Usage: .covcl cpdlc text <callsign> <message>";
            return true;
        }
        out.kind = CpdlcCommandKind::Text;
        out.arg1 = cs;
        out.arg2 = msg;
        return true;
    }

    out.kind = CpdlcCommandKind::Invalid;
    out.error = "Unknown CPDLC command. Use: key, connect, disconnect, text, window";
    return true;
}

} // namespace vcl
