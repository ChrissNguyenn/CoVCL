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
// Hoppie ACARS network: request bodies and reply parsing (https://www.hoppie.nl/acars/system/tech.html).
//
// A client POSTs logon=<code>&from=<station>&to=<callsign|SERVER>&type=<type>&packet=<text> to
// https://www.hoppie.nl/acars/system/connect.html. Replies: "ok", "ok {FROM TYPE {PACKET}} {...}" for a
// poll, or "error {reason}". CPDLC packets are "/data2/<min>/<mrn>/<response attribute>/<text>".
#pragma once

#include <string>
#include <vector>

namespace vcl {

struct HoppieMessage {
    std::string from;   // sender callsign (aircraft)
    std::string type;   // cpdlc, telex, progress, ... (lower case)
    std::string packet;
};

struct HoppieReply {
    bool ok = false;
    std::string error;
    std::vector<HoppieMessage> messages;
};

HoppieReply ParseReply(const std::string& body);

std::string UrlEncode(const std::string& s);
std::string FormBody(const std::string& logon, const std::string& from, const std::string& to,
                     const std::string& type, const std::string& packet);

struct CpdlcPacket {
    int min = -1;       // message identification number
    int mrn = -1;       // message reference number (the message this one answers), -1 if none
    std::string ra;     // response attribute: WU, AN, R, Y, N, NE
    std::string text;
};

bool ParseCpdlc(const std::string& packet, CpdlcPacket& out);
std::string BuildCpdlc(int min, int mrn, const std::string& ra, const std::string& text);

} // namespace vcl
