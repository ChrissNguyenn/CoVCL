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
// CPDLC sessions of one ground station: logons, uplinks and their answers, pilot requests, DCL, transfer.
//
// The core has no EuroScope or network code. Hoppie messages go in through OnMessage; the plugin's actions
// produce packets to send (TakeOutgoing), changes to apply to EuroScope flight plans when the pilot answers
// WILCO (TakeEffects) and lines for the chat window (TakeNotices).
#pragma once

#include <map>
#include <string>
#include <vector>

#include "Hoppie.h"
#include "Messages.h"
#include "TagUplink.h"

namespace vcl {

inline constexpr int LOGON_FLOOR_MARGIN_FT = 300;  // hysteresis so aircraft level at the floor are not logged off by jitter

// True when minLogonLevel > 0 and pressureAltitudeFt is below the floor minus the margin.
bool BelowLogonFloor(int pressureAltitudeFt, int minLogonLevel);

enum class MsgStatus { None, Open, Wilco, Unable, Standby, Roger, Affirm, Negative, Answered, TimedOut };
enum class AcState { None, LogonRequested, Connected, Ended };
enum class XferState { None, Sent, Done };

const char* StatusName(MsgStatus s);

struct LogEntry {
    bool uplink = false;
    int min = -1;
    int mrn = -1;
    std::string ra;
    std::string text;
    Kind kind = Kind::None;
    int value = 0;
    std::string point;
    MsgStatus status = MsgStatus::None;
    long long time = 0;
    bool fromTag = false;
    long long seq = 0;
};

struct Aircraft {
    std::string callsign;
    AcState state = AcState::None;
    int logonMin = -1;
    std::vector<LogEntry> log;
    int pendingRequest = -1;     // index of a pilot message that still needs an answer
    bool requestOnStandby = false;
    int openUplink = -1;         // index of the last uplink waiting for the pilot's answer
    DclRequest dcl;              // departure clearance asked by telex
    bool dclPending = false;
    int dclUplink = -1;
    XferState xfer = XferState::None;
    int xferContact = -1;
    long long lastActivity = 0;
    std::string station;         // Hoppie station it talks to when not ours; "" ours
};

struct Outgoing {
    std::string to;
    std::string type;    // cpdlc or telex
    std::string packet;
    std::string from;    // our Hoppie station it goes from
};

struct Effect {          // pilot WILCO to an uplink: apply it to the EuroScope flight plan
    std::string callsign;
    Kind kind = Kind::None;
    int value = 0;
    std::string point;
};

struct Notice {          // line for the chat window
    std::string callsign;
    std::string text;
    bool attention = false;  // play the sound
};

class Core {
public:
    void SetStation(const std::string& address, const std::string& unitName);
    const std::string& Station() const { return station_; }
    const std::string& UnitName() const { return unitName_; }

    // via: the Hoppie station the message came to, when not ours. Replies go from it.
    void OnMessage(const HoppieMessage& m, long long now, const std::string& via = "");

    bool AcceptLogon(const std::string& callsign, long long now);
    bool RejectLogon(const std::string& callsign, long long now);
    // Rejects a pending logon below minLogonLevel, or accepts it when autoAccept is set (no-op if !hasAltitude).
    bool ProcessLogon(const std::string& callsign, bool hasAltitude, int pressureAltitudeFt,
                      int minLogonLevel, bool autoAccept, long long now);
    // Sends LOGOFF once if a connected aircraft is below minLogonLevel.
    bool CheckFloorLogoff(const std::string& callsign, int pressureAltitudeFt, int minLogonLevel, long long now);
    // Sends an uplink; answering = true answers the pending pilot request with it.
    bool Send(const std::string& callsign, const Uplink& u, long long now, bool answering = false);
    // UNABLE, STANDBY, ROGER... to the pending pilot request (STANDBY keeps it pending).
    bool AnswerRequest(const std::string& callsign, const std::string& word, long long now);
    // NEXT DATA AUTHORITY (when nextStation is not empty) and CONTACT; LOGOFF follows the pilot's WILCO.
    bool StartTransfer(const std::string& callsign, const std::string& nextStation, const std::string& unitName,
                       const std::string& frequency, long long now);
    bool SendLogoff(const std::string& callsign, long long now);
    bool SendDcl(const std::string& callsign, const std::string& text, long long now);
    bool RejectDcl(const std::string& callsign, const std::string& text, long long now);
    // Free text (no answer required) to an aircraft that asked for a DCL: STANDBY, a remark.
    bool SendDclText(const std::string& callsign, const std::string& text, long long now);
    // Records a controller tag change for debounced uplink (ignored unless enabled, tracked and CPDLC-connected).
    void OnTagChange(const std::string& callsign, Kind kind, int value, const std::string& point,
                     bool trackedByMe, bool enabled, long long now);
    std::vector<TagDue> TakeDueTagUplinks(long long now, int delaySeconds);
    // Sends one due tag uplink (or answers a matching pending pilot request) and reports it in chat.
    bool SendTagUplink(const TagDue& d, bool trackedByMe, bool enabled, int currentAltitudeFt,
                       int transitionAltitudeFt, long long now);
    void Tick(long long now, int responseTimeoutSeconds);

    Aircraft* Find(const std::string& callsign);
    const Aircraft* Find(const std::string& callsign) const;
    const std::map<std::string, Aircraft>& All() const { return aircraft_; }
    void Forget(const std::string& callsign);
    void Clear();

    std::vector<Outgoing> TakeOutgoing();
    std::vector<Effect> TakeEffects();
    std::vector<Notice> TakeNotices();

private:
    Aircraft& Get(const std::string& callsign);
    int Push(Aircraft& ac, const vcl::Uplink& u, int mrn, long long now);
    void Note(const std::string& callsign, const std::string& text, bool attention = false);
    void OnCpdlc(Aircraft& ac, const CpdlcPacket& p, long long now);
    void OnTelex(Aircraft& ac, const std::string& text, long long now);

    std::string station_, unitName_;
    int nextMin_ = 1;
    long long nextSeq_ = 0;
    std::map<std::string, Aircraft> aircraft_;
    TagUplink tagUplink_;
    std::vector<Outgoing> out_;
    std::vector<Effect> effects_;
    std::vector<Notice> notices_;
};

} // namespace vcl
