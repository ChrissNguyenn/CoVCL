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
#include "Session.h"

#include "Text.h"

namespace vcl {

const char* StatusName(MsgStatus s)
{
    switch (s) {
    case MsgStatus::Open: return "OPEN";
    case MsgStatus::Wilco: return "WILCO";
    case MsgStatus::Unable: return "UNABLE";
    case MsgStatus::Standby: return "STANDBY";
    case MsgStatus::Roger: return "ROGER";
    case MsgStatus::Affirm: return "AFFIRM";
    case MsgStatus::Negative: return "NEGATIVE";
    case MsgStatus::Answered: return "ANSWERED";
    case MsgStatus::TimedOut: return "NO ANSWER";
    default: return "";
    }
}

static MsgStatus FromWord(const std::string& w)
{
    if (w == "WILCO") return MsgStatus::Wilco;
    if (w == "UNABLE") return MsgStatus::Unable;
    if (w == "STANDBY") return MsgStatus::Standby;
    if (w == "ROGER") return MsgStatus::Roger;
    if (w == "AFFIRM") return MsgStatus::Affirm;
    if (w == "NEGATIVE") return MsgStatus::Negative;
    return MsgStatus::None;
}

static bool NeedsAnswer(const std::string& ra)
{
    return ra == "WU" || ra == "AN" || ra == "R" || ra == "Y";
}

void Core::SetStation(const std::string& address, const std::string& unitName)
{
    station_ = Upper(address);
    unitName_ = Upper(unitName);
}

Aircraft& Core::Get(const std::string& callsign)
{
    const std::string cs = Upper(callsign);
    Aircraft& ac = aircraft_[cs];
    ac.callsign = cs;
    return ac;
}

Aircraft* Core::Find(const std::string& callsign)
{
    const auto it = aircraft_.find(Upper(callsign));
    return it == aircraft_.end() ? nullptr : &it->second;
}

const Aircraft* Core::Find(const std::string& callsign) const
{
    const auto it = aircraft_.find(Upper(callsign));
    return it == aircraft_.end() ? nullptr : &it->second;
}

void Core::Forget(const std::string& callsign)
{
    aircraft_.erase(Upper(callsign));
    tagUplink_.Forget(callsign);
}

void Core::Clear()
{
    aircraft_.clear();
    tagUplink_.Clear();
    out_.clear();
    effects_.clear();
}

void Core::Note(const std::string& callsign, const std::string& text, bool attention)
{
    notices_.push_back({callsign, text, attention});
}

int Core::Push(Aircraft& ac, const vcl::Uplink& u, int mrn, long long now)
{
    const int min = nextMin_++;
    out_.push_back({ac.callsign, "cpdlc", BuildCpdlc(min, mrn, u.ra, u.text), ac.station.empty() ? station_ : ac.station});
    LogEntry e;
    e.uplink = true;
    e.min = min;
    e.mrn = mrn;
    e.ra = u.ra;
    e.text = u.text;
    e.kind = u.kind;
    e.value = u.value;
    e.point = u.point;
    e.status = NeedsAnswer(u.ra) ? MsgStatus::Open : MsgStatus::None;
    e.time = now;
    e.seq = ++nextSeq_;
    ac.log.push_back(e);
    const int idx = static_cast<int>(ac.log.size()) - 1;
    if (e.status == MsgStatus::Open)
        ac.openUplink = idx;
    ac.lastActivity = now;
    tagUplink_.Record(ac.callsign, u.kind, u.value, u.point);
    Note(ac.callsign, ">> " + ReplaceAll(u.text, "@", ""));
    return idx;
}

void Core::OnMessage(const HoppieMessage& m, long long now, const std::string& via)
{
    if (m.from.empty())
        return;
    Get(m.from).station = Upper(via);
    if (m.type == "cpdlc") {
        CpdlcPacket p;
        if (!ParseCpdlc(m.packet, p)) {
            Note(Upper(m.from), "<< unreadable CPDLC message: " + m.packet, true);
            return;
        }
        OnCpdlc(Get(m.from), p, now);
    } else if (m.type == "telex") {
        OnTelex(Get(m.from), m.packet, now);
    }
}

void Core::OnCpdlc(Aircraft& ac, const CpdlcPacket& p, long long now)
{
    const std::string text = Upper(p.text);
    ac.lastActivity = now;
    LogEntry e;
    e.min = p.min;
    e.mrn = p.mrn;
    e.ra = p.ra;
    e.text = p.text;
    e.time = now;
    e.seq = ++nextSeq_;

    if (StartsWith(text, "REQUEST LOGON") || text == "LOGON REQUEST") {
        e.status = MsgStatus::Open;
        ac.log.push_back(e);
        ac.state = AcState::LogonRequested;
        ac.logonMin = p.min;
        Note(ac.callsign, "<< REQUEST LOGON", true);
        return;
    }
    if (text == "LOGOFF") {
        ac.log.push_back(e);
        ac.state = AcState::Ended;
        tagUplink_.Forget(ac.callsign);
        Note(ac.callsign, "<< LOGOFF");
        return;
    }
    const std::string word = ResponseWord(text);
    if (!word.empty() && p.mrn >= 0) {
        int idx = -1;
        for (int i = static_cast<int>(ac.log.size()) - 1; i >= 0; --i)
            if (ac.log[i].uplink && ac.log[i].min == p.mrn) {
                idx = i;
                break;
            }
        ac.log.push_back(e);
        if (idx < 0) {
            Note(ac.callsign, "<< " + p.text);
            return;
        }
        LogEntry& up = ac.log[idx];
        up.status = FromWord(word);
        if (up.status != MsgStatus::Standby && ac.openUplink == idx)
            ac.openUplink = -1;
        Note(ac.callsign, "<< " + p.text + " (" + ReplaceAll(up.text, "@", "") + ")",
             word == "UNABLE" || word == "NEGATIVE");
        if (word != "WILCO")
            return;
        switch (up.kind) {
        case Kind::Level:
        case Kind::Direct:
        case Kind::Speed:
        case Kind::Mach:
            tagUplink_.Record(ac.callsign, up.kind, up.value, up.point);
            effects_.push_back({ac.callsign, up.kind, up.value, up.point});
            break;
        case Kind::Heading:
            // Do not overwrite EuroScope assigned heading on WILCO to FLY PRESENT HEADING (value == 0).
            if (up.value > 0) {
                tagUplink_.Record(ac.callsign, up.kind, up.value, up.point);
                effects_.push_back({ac.callsign, up.kind, up.value, up.point});
            }
            break;
        case Kind::Squawk:
            // Do not clear EuroScope squawk on WILCO to SQUAWK IDENT (point empty).
            if (!up.point.empty()) {
                tagUplink_.Record(ac.callsign, up.kind, up.value, up.point);
                effects_.push_back({ac.callsign, up.kind, up.value, up.point});
            }
            break;
        default:
            break;
        }
        if (ac.state == AcState::Connected && up.kind == Kind::Contact && ac.xfer == XferState::Sent &&
            idx == ac.xferContact) {
            Push(ac, vcl::Logoff(), -1, now);
            ac.state = AcState::Ended;
            ac.xfer = XferState::Done;
            tagUplink_.Forget(ac.callsign);
        }
        return;
    }
    // A pilot request or report.
    if (NeedsAnswer(p.ra))
        e.status = MsgStatus::Open;
    ac.log.push_back(e);
    if (e.status == MsgStatus::Open) {
        ac.pendingRequest = static_cast<int>(ac.log.size()) - 1;
        ac.requestOnStandby = false;
    }
    Note(ac.callsign, "<< " + p.text, true);
}

void Core::OnTelex(Aircraft& ac, const std::string& text, long long now)
{
    ac.lastActivity = now;
    LogEntry e;
    e.text = Trim(text);
    e.time = now;
    e.seq = ++nextSeq_;
    const DclRequest d = ParseDclRequest(text);
    if (d.ok) {
        e.kind = Kind::Dcl;
        e.status = MsgStatus::Open;
        ac.dcl = d;
        ac.dclPending = true;
        ac.log.push_back(e);
        Note(ac.callsign, "<< DCL request: " + e.text, true);
        return;
    }
    ac.log.push_back(e);
    Note(ac.callsign, "<< telex: " + e.text, true);
}

bool Core::AcceptLogon(const std::string& callsign, long long now)
{
    Aircraft* ac = Find(callsign);
    if (!ac || ac->state != AcState::LogonRequested)
        return false;
    for (auto& e : ac->log)
        if (!e.uplink && e.min == ac->logonMin && e.status == MsgStatus::Open)
            e.status = MsgStatus::Answered;
    Push(*ac, LogonAccepted(), ac->logonMin, now);
    ac->state = AcState::Connected;
    ac->xfer = XferState::None;
    tagUplink_.Forget(ac->callsign);
    if (!station_.empty())
        Push(*ac, CurrentAtcUnit(station_, unitName_.empty() ? station_ : unitName_), -1, now);
    return true;
}

bool Core::RejectLogon(const std::string& callsign, long long now)
{
    Aircraft* ac = Find(callsign);
    if (!ac || ac->state != AcState::LogonRequested)
        return false;
    for (auto& e : ac->log)
        if (!e.uplink && e.min == ac->logonMin && e.status == MsgStatus::Open)
            e.status = MsgStatus::Answered;
    Push(*ac, Answer("UNABLE"), ac->logonMin, now);
    ac->state = AcState::None;
    return true;
}

bool Core::Send(const std::string& callsign, const vcl::Uplink& u, long long now, bool answering)
{
    if (u.text.empty())
        return false;
    Aircraft& ac = Get(callsign);
    int mrn = -1;
    if (answering && ac.pendingRequest >= 0) {
        mrn = ac.log[ac.pendingRequest].min;
        ac.log[ac.pendingRequest].status = MsgStatus::Answered;
        ac.pendingRequest = -1;
        ac.requestOnStandby = false;
    }
    Push(ac, u, mrn, now);
    return true;
}

bool Core::AnswerRequest(const std::string& callsign, const std::string& word, long long now)
{
    Aircraft* ac = Find(callsign);
    if (!ac || ac->pendingRequest < 0)
        return false;
    const int at = ac->pendingRequest;   // Push appends to ac->log: hold the index, never a reference into it
    const std::string w = Upper(word);
    Push(*ac, Answer(w), ac->log[at].min, now);
    if (w == "STANDBY") {
        ac->requestOnStandby = true;
        ac->log[at].status = MsgStatus::Standby;
    } else {
        ac->log[at].status = MsgStatus::Answered;
        ac->pendingRequest = -1;
        ac->requestOnStandby = false;
    }
    return true;
}

bool Core::StartTransfer(const std::string& callsign, const std::string& nextStation, const std::string& unitName,
                         const std::string& frequency, long long now)
{
    Aircraft* ac = Find(callsign);
    if (!ac || ac->state != AcState::Connected || ac->xfer != XferState::None || frequency.empty())
        return false;
    if (!nextStation.empty() && Upper(nextStation) != station_)
        Push(*ac, NextDataAuthority(nextStation), -1, now);
    ac->xferContact = Push(*ac, ContactUnit(unitName, frequency), -1, now);
    ac->xfer = XferState::Sent;
    return true;
}

bool Core::SendLogoff(const std::string& callsign, long long now)
{
    Aircraft* ac = Find(callsign);
    if (!ac || (ac->state != AcState::Connected && ac->state != AcState::LogonRequested))
        return false;
    Push(*ac, vcl::Logoff(), -1, now);
    ac->state = AcState::Ended;
    tagUplink_.Forget(ac->callsign);
    return true;
}

bool Core::SendDcl(const std::string& callsign, const std::string& text, long long now)
{
    if (Trim(text).empty())
        return false;
    Aircraft& ac = Get(callsign);
    vcl::Uplink u = Text(text, "WU");
    u.kind = Kind::Dcl;
    ac.dclUplink = Push(ac, u, -1, now);
    ac.dclPending = false;
    for (auto& e : ac.log)
        if (!e.uplink && e.kind == Kind::Dcl && e.status == MsgStatus::Open)
            e.status = MsgStatus::Answered;
    return true;
}

bool Core::SendDclText(const std::string& callsign, const std::string& text, long long now)
{
    Aircraft* ac = Find(callsign);
    if (!ac || Trim(text).empty())
        return false;
    Push(*ac, Text(text, "NE"), -1, now);
    return true;
}

bool Core::RejectDcl(const std::string& callsign, const std::string& text, long long now)
{
    Aircraft* ac = Find(callsign);
    if (!ac || !ac->dclPending)
        return false;
    Push(*ac, Text(text, "NE"), -1, now);
    ac->dclPending = false;
    for (auto& e : ac->log)
        if (!e.uplink && e.kind == Kind::Dcl && e.status == MsgStatus::Open)
            e.status = MsgStatus::Answered;
    return true;
}

void Core::Tick(long long now, int responseTimeoutSeconds)
{
    for (auto& kv : aircraft_) {
        Aircraft& ac = kv.second;
        if (ac.openUplink < 0)
            continue;
        LogEntry& up = ac.log[ac.openUplink];
        if (up.status == MsgStatus::Open && now - up.time > responseTimeoutSeconds) {
            up.status = MsgStatus::TimedOut;
            ac.openUplink = -1;
            ac.lastActivity = now;  // shown as NOANS for a while
            Note(ac.callsign, "no answer to: " + ReplaceAll(up.text, "@", ""), true);
        }
    }
}

std::vector<Outgoing> Core::TakeOutgoing()
{
    std::vector<Outgoing> v;
    v.swap(out_);
    return v;
}

std::vector<Effect> Core::TakeEffects()
{
    std::vector<Effect> v;
    v.swap(effects_);
    return v;
}

std::vector<Notice> Core::TakeNotices()
{
    std::vector<Notice> v;
    v.swap(notices_);
    return v;
}

bool BelowLogonFloor(int pressureAltitudeFt, int minLogonLevel)
{
    return minLogonLevel > 0 && pressureAltitudeFt < minLogonLevel * 100 - LOGON_FLOOR_MARGIN_FT;
}

bool Core::ProcessLogon(const std::string& callsign, bool hasAltitude, int pressureAltitudeFt,
                        int minLogonLevel, bool autoAccept, long long now)
{
    Aircraft* ac = Find(callsign);
    if (!ac || ac->state != AcState::LogonRequested)
        return false;
    if (minLogonLevel > 0) {
        if (!hasAltitude)
            return false;
        if (BelowLogonFloor(pressureAltitudeFt, minLogonLevel)) {
            RejectLogon(callsign, now);
            Note(ac->callsign, "logon rejected: below " + FormatLevel(minLogonLevel * 100, 0));
            return true;
        }
    }
    return autoAccept && AcceptLogon(callsign, now);
}

bool Core::CheckFloorLogoff(const std::string& callsign, int pressureAltitudeFt, int minLogonLevel, long long now)
{
    Aircraft* ac = Find(callsign);
    if (!ac || ac->state != AcState::Connected || !BelowLogonFloor(pressureAltitudeFt, minLogonLevel))
        return false;
    SendLogoff(callsign, now);
    Note(ac->callsign, "auto LOGOFF below " + FormatLevel(minLogonLevel * 100, 0));
    return true;
}

void Core::OnTagChange(const std::string& callsign, Kind kind, int value, const std::string& point,
                       bool trackedByMe, bool enabled, long long now)
{
    if (!enabled || !trackedByMe)
        return;
    const Aircraft* ac = Find(callsign);
    if (!ac || ac->state != AcState::Connected)
        return;
    tagUplink_.OnChange(ac->callsign, kind, value, point, now);
}

std::vector<TagDue> Core::TakeDueTagUplinks(long long now, int delaySeconds)
{
    return tagUplink_.Due(now, delaySeconds);
}

bool Core::SendTagUplink(const TagDue& d, bool trackedByMe, bool enabled, int currentAltitudeFt,
                         int transitionAltitudeFt, long long now)
{
    if (!enabled || !trackedByMe)
        return false;
    Aircraft* ac = Find(d.callsign);
    if (!ac || ac->state != AcState::Connected)
        return false;
    Uplink u;
    bool answering = false;
    if (ac->pendingRequest >= 0 && ac->pendingRequest < static_cast<int>(ac->log.size())) {
        const Request req = ParseRequest(ac->log[ac->pendingRequest].text);
        if (MatchesRequest(req, d)) {
            u = Grant(req, currentAltitudeFt, transitionAltitudeFt);
            answering = !u.text.empty();
        }
    }
    if (!answering)
        u = BuildTagUplink(d, currentAltitudeFt, transitionAltitudeFt);
    if (!Send(d.callsign, u, now, answering))
        return false;
    ac->log.back().fromTag = true;
    Note(ac->callsign, ReplaceAll(u.text, "@", "") + " sent (tag)");
    return true;
}

} // namespace vcl
