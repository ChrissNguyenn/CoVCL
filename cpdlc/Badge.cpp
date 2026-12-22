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
#include "Badge.h"

#include "Messages.h"
#include "Text.h"

namespace vcl {

namespace {

// The last uplink the pilot answered (WILCO, UNABLE...) or that got no answer, nullptr if none.
const LogEntry* LastAnswered(const Aircraft& ac)
{
    for (auto it = ac.log.rbegin(); it != ac.log.rend(); ++it)
        if (it->uplink && it->status != MsgStatus::None && it->status != MsgStatus::Open)
            return &*it;
    return nullptr;
}

std::string LastMessage(const Aircraft& ac)
{
    if (ac.log.empty())
        return "";
    const LogEntry& last = ac.log.back();
    const std::string st = StatusName(last.status);
    return ShortText(last.uplink && !st.empty() && last.status != MsgStatus::Open ? st + " " + last.text : last.text);
}

} // namespace

Badge BadgeFor(const Aircraft& ac, long long now, int recentSeconds)
{
    Badge b;
    const auto& log = ac.log;
    const LogEntry* answered = now - ac.lastActivity <= recentSeconds ? LastAnswered(ac) : nullptr;
    const bool refused = answered && ac.state != AcState::Ended &&
                         (answered->status == MsgStatus::Unable || answered->status == MsgStatus::Negative ||
                          answered->status == MsgStatus::TimedOut);
    if (ac.state == AcState::LogonRequested) {
        b.status = "LOG?", b.message = "RQ LOGON", b.tone = Tone::Request, b.blink = b.box = true;
    } else if (ac.dclPending) {
        b.status = "DCL?", b.message = ShortText("RQ DCL " + ac.dcl.departure), b.tone = Tone::Request;
        b.blink = b.box = true;
    } else if (ac.pendingRequest >= 0) {
        b.status = ac.requestOnStandby ? "STBY" : "REQ";
        b.message = ShortText(log[ac.pendingRequest].text);
        b.tone = ac.requestOnStandby ? Tone::Standby : Tone::Request;
        b.blink = !ac.requestOnStandby;
        b.box = true;
    } else if (ac.openUplink >= 0) {
        const LogEntry& up = log[ac.openUplink];
        b.status = ac.xfer == XferState::Sent && ac.openUplink == ac.xferContact ? "XFR"
                   : up.status == MsgStatus::Standby                            ? "STBY"
                                                                                 : "SENT";
        b.message = ShortText(up.text);
        b.tone = Tone::Waiting;
        b.box = true;
    } else if (refused) {
        b.status = answered->status == MsgStatus::Unable     ? "UNABL"
                   : answered->status == MsgStatus::Negative ? "NEG"
                                                             : "NOANS";
        b.message = ShortText(std::string(StatusName(answered->status)) + " " + answered->text);
        b.tone = answered->status == MsgStatus::TimedOut ? Tone::Error : Tone::Unable;
        b.box = true;
    } else if (ac.state == AcState::Connected) {
        const bool xfer = ac.xfer == XferState::Sent;  // CONTACT sent, no WILCO yet
        b.status = xfer ? "XFR" : "DL", b.tone = xfer ? Tone::Waiting : Tone::LoggedOn, b.box = true;
    } else if (ac.state == AcState::Ended) {
        b.status = "END", b.tone = Tone::Ended;
    } else if (ac.dclUplink >= 0) {
        const bool wilco = log[ac.dclUplink].status == MsgStatus::Wilco;
        b.status = wilco ? "DCL+" : "DCL";
        b.tone = wilco ? Tone::LoggedOn : Tone::Ended;
    }
    if (b.message.empty())
        b.message = LastMessage(ac);
    return b;
}

namespace {

std::string CleanText(const std::string& text)
{
    return Trim(ReplaceAll(ReplaceAll(text, "@_@", " "), "@", ""));
}

std::string OpenDclText(const Aircraft& ac)
{
    for (auto it = ac.log.rbegin(); it != ac.log.rend(); ++it)
        if (!it->uplink && it->kind == Kind::Dcl && it->status == MsgStatus::Open)
            return CleanText(it->text);
    return "";
}

} // namespace

Downlink DownlinkLine(const Aircraft& ac)
{
    Downlink d;
    const bool hasReq = ac.pendingRequest >= 0 && ac.pendingRequest < static_cast<int>(ac.log.size());
    const bool hasDcl = ac.dclPending;
    if (!hasReq && !hasDcl)
        return d;
    d.shown = true;
    d.count = (hasReq ? 1 : 0) + (hasDcl ? 1 : 0);
    if (hasReq) {
        const std::string& raw = ac.log[static_cast<size_t>(ac.pendingRequest)].text;
        d.text = Trim(ShortText(raw, 20));
        d.fullText = CleanText(raw);
        if (d.text.empty())
            d.text = "REQ";
        if (d.fullText.empty())
            d.fullText = d.text;
    } else {
        d.text = Trim(ShortText(ac.dcl.departure.empty() ? "RQ DCL" : "RQ DCL " + ac.dcl.departure, 20));
        d.fullText = OpenDclText(ac);
        if (d.fullText.empty())
            d.fullText = d.text;
    }
    if (d.count > 1)
        d.text += "  " + std::to_string(d.count);
    return d;
}

Badge DclBadge(char vsmrState, const std::string& groundState)
{
    Badge b;
    switch (vsmrState) {
    case 'R': b = {"DCL?", "", Tone::Request, true, false}; break;
    case 'S': b = {"DCL STBY", "", Tone::Standby, false, false}; break;
    case 'T': b = {"DCL MSG", "", Tone::Request, true, false}; break;
    case 'C': b = {"DCL SENT", "", Tone::Waiting, false, false}; break;
    case 'W': return {"DCL", "", Tone::LoggedOn, false, false};
    default: return b;
    }
    static const char* const moving[] = {"STUP", "PUSH", "TAXI", "LINEUP", "DEPA"};
    for (const char* gs : moving)
        if (groundState == gs) {
            b.status = vsmrState == 'C' ? "NO DCL WILCO" : vsmrState == 'T' ? "DCL MSG OPEN" : "DCL NOT SENT";
            b.message = groundState;
            b.tone = Tone::Error;
            b.blink = b.box = true;
        }
    return b;
}

} // namespace vcl
