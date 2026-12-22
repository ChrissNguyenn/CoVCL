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
// Thread-safe CPDLC controller managing Hoppie transport, background polling (45-75 s randomised),
// backoff, failed-logon cooldown, logon floor with altitude grace, and clean unload shutdown.
#pragma once

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <random>
#include <string>
#include <thread>
#include <vector>

#include "Badge.h"
#include "Config.h"
#include "HoppieClient.h"
#include "Log.h"
#include "MessageWindow.h"
#include "Session.h"

namespace vcl {

enum class ConnState { Disconnected, Connecting, Connected };

struct AircraftTrack {
    std::string callsign;
    bool hasAltitude = false;
    int pressureAltitudeFt = 0;
    bool trackedByMe = false;
};

struct RadarBoxItem {
    std::string callsign;
    Badge badge;
};

struct RadarDownlinkItem {
    std::string callsign;
    Downlink downlink;
};

class CpdlcManager {
public:
    using ClockFn = std::function<long long()>;
    using RandIntFn = std::function<int(int minVal, int maxVal)>;

    explicit CpdlcManager(std::shared_ptr<IHoppieTransport> transport,
                          ClockFn clockFn = nullptr,
                          RandIntFn randFn = nullptr);
    ~CpdlcManager();

    CpdlcManager(const CpdlcManager&) = delete;
    CpdlcManager& operator=(const CpdlcManager&) = delete;

    // Starts/stops the background Hoppie worker thread. Stop() cancels any in-flight request and joins cleanly.
    void Start();
    void Stop();

    // Configuration & logging
    void SetSettings(const Settings& settings);
    Settings GetSettings() const;
    void SetCpdlcConfig(const CpdlcConfig& config);
    CpdlcConfig GetCpdlcConfig() const;
    Logger& GetLogger() { return logger_; }

    // Timing hooks (primarily for fast deterministic unit tests)
    void SetPostSendPollDelaySeconds(int seconds);
    void SetRequestTimeoutMs(int timeoutMs);

    // Logon code (secret): stored in memory & registered for log redaction. Clears failed-logon cooldown on change.
    void SetLogonCode(const std::string& code);
    bool HasLogonCode() const;

    // Station lookup from loaded CpdlcConfig (matches positionId, exact callsign, or glob).
    bool ResolveStation(const std::string& positionId, const std::string& callsign, Station& out) const;

    // Connection control
    bool Connect(const std::string& station, const std::string& unitName, std::string& errorOut);
    void Disconnect();
    ConnState ConnectionState() const;
    std::string StationAddress() const;
    std::string UnitName() const;
    std::string LastError() const;
    int ConsecutiveFailures() const;
    long long NextPollAt() const;

    // Periodic 1 s tick from EuroScope main thread: evaluates logon floor/grace, auto-logoff, timeouts, tag uplinks.
    void Tick(long long now, const std::vector<AircraftTrack>& tracks);

    // Executes one worker step synchronously (used by the background thread and deterministic unit tests).
    // Returns true if a Hoppie network call was performed.
    bool StepWorkerOnce();

    // Controller CPDLC actions (thread-safe; enqueue outgoing Hoppie packets and wake worker)
    bool AcceptLogon(const std::string& callsign);
    bool RejectLogon(const std::string& callsign);
    bool Send(const std::string& callsign, const Uplink& u, bool answering = false);
    bool SendFreeText(const std::string& callsign, const std::string& text, const std::string& ra = "R");
    bool AnswerRequest(const std::string& callsign, const std::string& word);
    bool GrantPendingRequest(const std::string& callsign, int currentAltitudeFt);
    bool StartTransfer(const std::string& callsign, const std::string& nextStation,
                       const std::string& unitName, const std::string& frequency);
    bool SendLogoff(const std::string& callsign);
    void OnTagChange(const std::string& callsign, Kind kind, int value, const std::string& point,
                     bool trackedByMe);
    void ForgetAircraft(const std::string& callsign);

    // Queries for EuroScope tag items & RadarScreen UI
    bool GetBadge(const std::string& callsign, long long now, Badge& out) const;
    AcState GetAircraftState(const std::string& callsign) const;
    bool GetPendingRequestText(const std::string& callsign, std::string& outText) const;
    bool HasActiveAlert(long long now) const;
    std::vector<RadarBoxItem> GetRadarBoxes(long long now) const;
    std::vector<RadarDownlinkItem> GetRadarDownlinks() const;
    std::string GetWindowTitle() const;
    std::vector<MessageRow> GetWindowRows() const;
    std::vector<WindowButton> GetWindowButtons(const MessageRow& row, int currentAltitudeFt) const;

    // Drains WILCO effects and user chat notices for EuroScope main thread
    std::vector<Effect> TakeEffects();
    std::vector<Notice> TakeNotices();

private:
    enum class JobKind { None, Ping, Send, Poll };
    struct WorkItem {
        JobKind kind = JobKind::None;
        uint64_t gen = 0;
        HoppieRequest req;
    };

    long long Now() const;
    int PickPollIntervalLocked();
    void DrainCoreOutgoingLocked();
    void PushNoticeLocked(const std::string& callsign, const std::string& text, bool attention = false);
    void WorkerLoop();
    bool DequeueNextWorkLocked(long long now, WorkItem& out);
    void HandleWorkResultLocked(const WorkItem& item, const HoppieTransportResult& res, long long now);

    std::shared_ptr<IHoppieTransport> transport_;
    ClockFn clockFn_;
    RandIntFn randFn_;
    Logger logger_;

    mutable std::mutex mutex_;
    std::condition_variable cv_;
    std::thread worker_;
    bool workerRunning_ = false;
    std::atomic<bool> stopRequested_{false};
    std::atomic<bool> cancelRequest_{false};

    Settings settings_;
    CpdlcConfig cpdlcConfig_;
    Core core_;

    std::string logonCode_;
    ConnState connState_ = ConnState::Disconnected;
    uint64_t sessionGen_ = 0;
    std::string station_;
    std::string unitName_;
    std::string lastError_;

    bool pingPending_ = false;
    std::deque<Outgoing> sendQueue_;
    long long nextPollAt_ = 0;
    int consecutiveFailures_ = 0;
    int postSendPollDelaySeconds_ = 5;
    int requestTimeoutMs_ = 15000;

    // Cooldown after a failed Hoppie connect/auth error so a wrong code cannot hammer Hoppie.
    std::string cooldownKey_;
    std::string cooldownStation_;
    std::string cooldownReason_;
    long long cooldownUntil_ = 0;

    // First timestamp each LogonRequested aircraft was seen (for altitude grace period).
    std::map<std::string, long long> logonFirstSeen_;
    std::vector<Notice> extraNotices_;
    std::mt19937 rng_;
};

} // namespace vcl
