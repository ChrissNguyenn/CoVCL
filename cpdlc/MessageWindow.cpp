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
#include "MessageWindow.h"

#include <algorithm>
#include <cstdio>

#include "Messages.h"
#include "Text.h"

namespace vcl {

namespace {

std::string CleanText(const std::string& text)
{
    return Trim(ReplaceAll(ReplaceAll(text, "@_@", " "), "@", ""));
}

} // namespace

std::string MessageWindowTitle(const std::string& station, const std::string& unitName)
{
    const std::string s = Trim(station);
    const std::string u = Trim(unitName);
    if (s.empty())
        return "CPDLC - NOT CONNECTED";
    if (u.empty() || Upper(u) == Upper(s))
        return "CPDLC - " + s;
    return "CPDLC - " + s + " / " + u;
}

std::string FormatUtcHHMM(long long epochSeconds)
{
    const long long secs = ((epochSeconds % 86400) + 86400) % 86400;
    const int hh = static_cast<int>(secs / 3600);
    const int mm = static_cast<int>((secs % 3600) / 60);
    char buf[8];
    std::snprintf(buf, sizeof buf, "%02d%02d", hh, mm);
    return buf;
}

std::vector<MessageRow> MessageWindowRows(const Core& core, int maxRows, size_t textWidth)
{
    std::vector<MessageRow> rows;
    if (maxRows <= 0)
        return rows;

    for (const auto& kv : core.All()) {
        const Aircraft& ac = kv.second;
        for (size_t i = 0; i < ac.log.size(); ++i) {
            const LogEntry& e = ac.log[i];
            MessageRow r;
            r.time = FormatUtcHHMM(e.time);
            r.callsign = ac.callsign;
            r.uplink = e.uplink;
            r.fromTag = e.fromTag;
            r.fullText = CleanText(e.text);
            if (e.fromTag) {
                const size_t bodyWidth = textWidth > 6 ? textWidth - 6 : textWidth;
                r.text = Trim(ShortText(e.text, bodyWidth)) + " (tag)";
            } else {
                r.text = Trim(ShortText(e.text, textWidth));
            }
            r.logIndex = i;
            r.rawTime = e.time;
            r.seq = e.seq;

            if (e.uplink) {
                r.action = RowAction::None;
                r.status = StatusName(e.status);
                switch (e.status) {
                case MsgStatus::Open:
                    r.tone = Tone::Waiting;
                    break;
                case MsgStatus::Standby:
                    r.tone = Tone::Standby;
                    break;
                case MsgStatus::Unable:
                case MsgStatus::Negative:
                    r.tone = Tone::Unable;
                    break;
                case MsgStatus::TimedOut:
                    r.tone = Tone::Error;
                    break;
                default:
                    r.tone = Tone::LoggedOn;
                    break;
                }
            } else {
                const bool activeLogon = ac.state == AcState::LogonRequested && e.min == ac.logonMin &&
                                         e.status == MsgStatus::Open;
                const bool activeDcl = ac.dclPending && e.kind == Kind::Dcl && e.status == MsgStatus::Open;
                const bool activeReq = static_cast<int>(i) == ac.pendingRequest;
                if (activeLogon) {
                    r.action = RowAction::Logon;
                    r.tone = Tone::Request;
                    r.status = StatusName(e.status);
                } else if (activeDcl) {
                    r.action = RowAction::Dcl;
                    r.tone = Tone::Request;
                    r.status = StatusName(e.status);
                } else if (activeReq) {
                    r.action = RowAction::Request;
                    const bool stby = e.status == MsgStatus::Standby || ac.requestOnStandby;
                    r.tone = stby ? Tone::Standby : Tone::Request;
                    r.status = stby ? "STANDBY" : StatusName(e.status);
                } else {
                    r.action = RowAction::None;
                    r.status = e.status == MsgStatus::Open ? "" : StatusName(e.status);
                    if (e.status == MsgStatus::Standby) {
                        r.tone = Tone::Standby;
                    } else if (e.status == MsgStatus::Unable || e.status == MsgStatus::Negative) {
                        r.tone = Tone::Unable;
                    } else if (e.status == MsgStatus::TimedOut) {
                        r.tone = Tone::Error;
                    } else if (e.status == MsgStatus::None) {
                        const std::string w = ResponseWord(e.text);
                        if (w == "UNABLE" || w == "NEGATIVE")
                            r.tone = Tone::Unable;
                        else if (w == "STANDBY")
                            r.tone = Tone::Standby;
                        else
                            r.tone = Tone::LoggedOn;
                    } else {
                        r.tone = Tone::LoggedOn;
                    }
                }
            }
            rows.push_back(std::move(r));
        }
    }

    std::sort(rows.begin(), rows.end(), [](const MessageRow& a, const MessageRow& b) {
        if (a.rawTime != b.rawTime)
            return a.rawTime > b.rawTime;
        if (a.seq != b.seq)
            return a.seq > b.seq;
        if (a.logIndex != b.logIndex)
            return a.logIndex > b.logIndex;
        return a.callsign < b.callsign;
    });
    if (rows.size() > static_cast<size_t>(maxRows))
        rows.resize(static_cast<size_t>(maxRows));
    return rows;
}

std::vector<WindowButton> MessageWindowButtons(const MessageRow& row, int currentAltitudeFt, int transitionAltitudeFt)
{
    std::vector<WindowButton> buttons;
    switch (row.action) {
    case RowAction::Logon:
        buttons.push_back({WindowButtonKind::AcceptLogon, "ACCEPT LOGON", ""});
        buttons.push_back({WindowButtonKind::RejectLogon, "REJECT LOGON", ""});
        break;
    case RowAction::Request: {
        const Uplink g = Grant(ParseRequest(row.fullText), currentAltitudeFt, transitionAltitudeFt);
        if (!g.text.empty())
            buttons.push_back({WindowButtonKind::AcceptRequest, "ACCEPT: " + CleanText(g.text), ""});
        buttons.push_back({WindowButtonKind::AnswerRequest, "STANDBY", "STANDBY"});
        buttons.push_back({WindowButtonKind::AnswerRequest, "UNABLE", "UNABLE"});
        buttons.push_back({WindowButtonKind::AnswerRequest, "UNABLE DUE TRAFFIC", "UNABLE DUE TRAFFIC"});
        break;
    }
    case RowAction::Dcl:
        buttons.push_back({WindowButtonKind::SendDcl, "SEND DCL...", ""});
        buttons.push_back({WindowButtonKind::RejectDcl, "REJECT DCL", ""});
        break;
    case RowAction::None:
        break;
    }
    return buttons;
}

} // namespace vcl
