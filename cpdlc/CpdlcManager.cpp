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
#include "CpdlcManager.h"

#include <algorithm>
#include <chrono>
#include <ctime>

#include "Text.h"

namespace vcl {

namespace {

bool IsAuthError(const std::string& error)
{
    const std::string l = Lower(error);
    return l.find("logon") != std::string::npos || l.find("illegal") != std::string::npos ||
           l.find("invalid") != std::string::npos || l.find("unauthorized") != std::string::npos;
}

int ComputeBackoffSeconds(int failures)
{
    if (failures <= 0)
        return 5;
    const int shift = std::min(failures - 1, 6);
    return std::min(300, 5 * (1 << shift));
}

} // namespace

CpdlcManager::CpdlcManager(std::shared_ptr<IHoppieTransport> transport,
                           ClockFn clockFn,
                           RandIntFn randFn)
    : transport_(std::move(transport)),
      clockFn_(std::move(clockFn)),
      randFn_(std::move(randFn)),
      rng_(std::random_device{}())
{
    if (!clockFn_) {
        clockFn_ = []() -> long long {
            return static_cast<long long>(std::time(nullptr));
        };
    }
}

CpdlcManager::~CpdlcManager()
{
    Stop();
}

long long CpdlcManager::Now() const
{
    return clockFn_();
}

int CpdlcManager::PickPollIntervalLocked()
{
    const int lo = std::max(1, settings_.pollMin);
    const int hi = std::max(lo, settings_.pollMax);
    if (randFn_)
        return std::max(lo, std::min(hi, randFn_(lo, hi)));
    std::uniform_int_distribution<int> dist(lo, hi);
    return dist(rng_);
}

void CpdlcManager::Start()
{
    std::lock_guard<std::mutex> lock(mutex_);
    if (workerRunning_)
        return;
    stopRequested_.store(false, std::memory_order_relaxed);
    cancelRequest_.store(false, std::memory_order_relaxed);
    workerRunning_ = true;
    worker_ = std::thread(&CpdlcManager::WorkerLoop, this);
}

void CpdlcManager::Stop()
{
    std::thread toJoin;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!workerRunning_)
            return;
        stopRequested_.store(true, std::memory_order_relaxed);
        cancelRequest_.store(true, std::memory_order_relaxed);
        ++sessionGen_;
        workerRunning_ = false;
        toJoin = std::move(worker_);
    }
    cv_.notify_all();
    if (toJoin.joinable())
        toJoin.join();
}

void CpdlcManager::SetSettings(const Settings& settings)
{
    std::lock_guard<std::mutex> lock(mutex_);
    settings_ = settings;
    if (settings_.pollMax < settings_.pollMin)
        settings_.pollMax = settings_.pollMin;
}

Settings CpdlcManager::GetSettings() const
{
    std::lock_guard<std::mutex> lock(mutex_);
    return settings_;
}

void CpdlcManager::SetCpdlcConfig(const CpdlcConfig& config)
{
    std::lock_guard<std::mutex> lock(mutex_);
    cpdlcConfig_ = config;
}

CpdlcConfig CpdlcManager::GetCpdlcConfig() const
{
    std::lock_guard<std::mutex> lock(mutex_);
    return cpdlcConfig_;
}

void CpdlcManager::SetPostSendPollDelaySeconds(int seconds)
{
    std::lock_guard<std::mutex> lock(mutex_);
    postSendPollDelaySeconds_ = std::max(0, seconds);
}

void CpdlcManager::SetRequestTimeoutMs(int timeoutMs)
{
    std::lock_guard<std::mutex> lock(mutex_);
    requestTimeoutMs_ = std::max(100, timeoutMs);
}

void CpdlcManager::SetLogonCode(const std::string& code)
{
    const std::string trimmed = Trim(code);
    logger_.SetSecret(trimmed);
    std::lock_guard<std::mutex> lock(mutex_);
    if (trimmed != logonCode_) {
        logonCode_ = trimmed;
        // Clear any failed-logon cooldown immediately when the key changes.
        cooldownKey_.clear();
        cooldownStation_.clear();
        cooldownReason_.clear();
        cooldownUntil_ = 0;
        lastError_.clear();
    }
}

bool CpdlcManager::HasLogonCode() const
{
    std::lock_guard<std::mutex> lock(mutex_);
    return !logonCode_.empty();
}

bool CpdlcManager::ResolveStation(const std::string& positionId, const std::string& callsign, Station& out) const
{
    std::lock_guard<std::mutex> lock(mutex_);
    const Station* s = cpdlcConfig_.MatchStation(positionId, callsign);
    if (!s)
        return false;
    out = *s;
    return true;
}

bool CpdlcManager::Connect(const std::string& station, const std::string& unitName, std::string& errorOut)
{
    const std::string st = Upper(Trim(station));
    const std::string un = Upper(Trim(unitName.empty() ? st : unitName));
    if (st.empty()) {
        errorOut = "no Hoppie station configured for this position";
        return false;
    }

    const long long now = Now();
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (logonCode_.empty()) {
            errorOut = "no Hoppie logon code set (use .covcl cpdlc key <code>)";
            return false;
        }
        if (!cooldownReason_.empty() && now < cooldownUntil_ &&
            cooldownKey_ == logonCode_ && cooldownStation_ == st) {
            errorOut = cooldownReason_;
            lastError_ = cooldownReason_;
            return false;
        }
        if (connState_ != ConnState::Disconnected && station_ == st) {
            return true;
        }

        ++sessionGen_;
        cancelRequest_.store(true, std::memory_order_relaxed);
        station_ = st;
        unitName_ = un;
        connState_ = ConnState::Connecting;
        lastError_.clear();
        pingPending_ = true;
        sendQueue_.clear();
        consecutiveFailures_ = 0;
        nextPollAt_ = now;
        logonFirstSeen_.clear();
        core_.Clear();
        core_.SetStation(station_, unitName_);
        logger_.Info("connecting to Hoppie as " + station_ + " (" + unitName_ + ")");
    }
    cv_.notify_all();
    return true;
}

void CpdlcManager::Disconnect()
{
    std::string prevStation;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (connState_ == ConnState::Disconnected)
            return;
        prevStation = station_;
        ++sessionGen_;
        cancelRequest_.store(true, std::memory_order_relaxed);
        connState_ = ConnState::Disconnected;
        pingPending_ = false;
        sendQueue_.clear();
        consecutiveFailures_ = 0;
        logonFirstSeen_.clear();
        station_.clear();
        unitName_.clear();
        core_.SetStation("", "");
    }
    cv_.notify_all();
    logger_.Info("disconnected from Hoppie (" + prevStation + ")");
}

ConnState CpdlcManager::ConnectionState() const
{
    std::lock_guard<std::mutex> lock(mutex_);
    return connState_;
}

std::string CpdlcManager::StationAddress() const
{
    std::lock_guard<std::mutex> lock(mutex_);
    return station_;
}

std::string CpdlcManager::UnitName() const
{
    std::lock_guard<std::mutex> lock(mutex_);
    return unitName_;
}

std::string CpdlcManager::LastError() const
{
    std::lock_guard<std::mutex> lock(mutex_);
    return lastError_;
}

int CpdlcManager::ConsecutiveFailures() const
{
    std::lock_guard<std::mutex> lock(mutex_);
    return consecutiveFailures_;
}

long long CpdlcManager::NextPollAt() const
{
    std::lock_guard<std::mutex> lock(mutex_);
    return nextPollAt_;
}

void CpdlcManager::DrainCoreOutgoingLocked()
{
    auto out = core_.TakeOutgoing();
    for (auto& o : out)
        sendQueue_.push_back(std::move(o));
}

void CpdlcManager::PushNoticeLocked(const std::string& callsign, const std::string& text, bool attention)
{
    extraNotices_.push_back({callsign, text, attention});
}

void CpdlcManager::Tick(long long now, const std::vector<AircraftTrack>& tracks)
{
    std::map<std::string, AircraftTrack> byCallsign;
    for (const auto& t : tracks)
        byCallsign[Upper(t.callsign)] = t;

    bool woke = false;
    std::vector<std::string> graceLogs;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (connState_ == ConnState::Connected) {
            std::vector<std::string> callsigns;
            callsigns.reserve(core_.All().size());
            for (const auto& kv : core_.All())
                callsigns.push_back(kv.first);

            for (const std::string& cs : callsigns) {
                Aircraft* ac = core_.Find(cs);
                if (!ac)
                    continue;
                const auto tit = byCallsign.find(cs);
                const bool hasAlt = tit != byCallsign.end() && tit->second.hasAltitude;
                const int altFt = hasAlt ? tit->second.pressureAltitudeFt : 0;

                if (ac->state == AcState::LogonRequested) {
                    const auto [fit, inserted] = logonFirstSeen_.emplace(cs, now);
                    if (hasAlt) {
                        core_.ProcessLogon(cs, true, altFt, settings_.minLogonLevel,
                                           settings_.autoAcceptLogon, now);
                        if (ac->state != AcState::LogonRequested)
                            logonFirstSeen_.erase(cs);
                    } else if (settings_.minLogonLevel <= 0) {
                        core_.ProcessLogon(cs, false, 0, 0, settings_.autoAcceptLogon, now);
                        if (ac->state != AcState::LogonRequested)
                            logonFirstSeen_.erase(cs);
                    } else if (settings_.autoAcceptLogon) {
                        const long long waited = now - fit->second;
                        if (waited >= settings_.logonAltitudeGraceSeconds) {
                            if (core_.AcceptLogon(cs, now)) {
                                logonFirstSeen_.erase(cs);
                                graceLogs.push_back("logon accepted for " + cs + " after " +
                                                    std::to_string(settings_.logonAltitudeGraceSeconds) +
                                                    "s altitude grace (floor could not be checked)");
                            }
                        }
                    }
                } else {
                    logonFirstSeen_.erase(cs);
                }

                if (ac->state == AcState::Connected && hasAlt) {
                    core_.CheckFloorLogoff(cs, altFt, settings_.minLogonLevel, now);
                }
            }

            core_.Tick(now, settings_.responseTimeout);

            const auto dueTags = core_.TakeDueTagUplinks(now, settings_.tagUplinkDelay);
            for (const auto& d : dueTags) {
                const auto tit = byCallsign.find(Upper(d.callsign));
                const bool tracked = tit != byCallsign.end() && tit->second.trackedByMe;
                const int curAlt = tit != byCallsign.end() ? tit->second.pressureAltitudeFt : 0;
                core_.SendTagUplink(d, tracked, settings_.tagUplink, curAlt,
                                    settings_.transitionAltitudeFt, now);
            }

            const size_t before = sendQueue_.size();
            DrainCoreOutgoingLocked();
            if (sendQueue_.size() > before)
                woke = true;
        }
    }
    for (const auto& msg : graceLogs)
        logger_.Info(msg);
    if (woke)
        cv_.notify_all();
}

bool CpdlcManager::DequeueNextWorkLocked(long long now, WorkItem& out)
{
    if (connState_ == ConnState::Disconnected || logonCode_.empty() || station_.empty())
        return false;

    if (pingPending_) {
        pingPending_ = false;
        out.kind = JobKind::Ping;
        out.gen = sessionGen_;
        out.req = {logonCode_, station_, "SERVER", "ping", ""};
        return true;
    }

    if (connState_ != ConnState::Connected)
        return false;

    if (!sendQueue_.empty()) {
        Outgoing msg = std::move(sendQueue_.front());
        sendQueue_.pop_front();
        out.kind = JobKind::Send;
        out.gen = sessionGen_;
        out.req = {logonCode_, msg.from.empty() ? station_ : msg.from, msg.to, msg.type, msg.packet};
        return true;
    }

    if (now >= nextPollAt_) {
        out.kind = JobKind::Poll;
        out.gen = sessionGen_;
        out.req = {logonCode_, station_, "SERVER", "poll", ""};
        return true;
    }

    return false;
}

void CpdlcManager::HandleWorkResultLocked(const WorkItem& item, const HoppieTransportResult& res, long long now)
{
    // Discard stale results from a previous connection generation.
    if (item.gen != sessionGen_ || stopRequested_.load(std::memory_order_relaxed))
        return;

    if (!res.ok) {
        const std::string err = RedactSecret(res.error.empty() ? "Hoppie transport error" : res.error, logonCode_);
        lastError_ = err;
        ++consecutiveFailures_;
        if (item.kind == JobKind::Ping) {
            connState_ = ConnState::Disconnected;
            cooldownKey_ = logonCode_;
            cooldownStation_ = station_;
            cooldownReason_ = err;
            cooldownUntil_ = now + settings_.failedLogonCooldownSeconds;
            PushNoticeLocked("CPDLC", "Connect failed (" + station_ + "): " + err, true);
            logger_.Warn("Hoppie connect failed for " + station_ + ": " + err);
            station_.clear();
            unitName_.clear();
            core_.SetStation("", "");
        } else {
            const int backoff = ComputeBackoffSeconds(consecutiveFailures_);
            nextPollAt_ = now + backoff;
            logger_.Warn("Hoppie " + item.req.type + " failed for " + station_ + ": " + err +
                         " (retry in " + std::to_string(backoff) + "s)");
            if (item.kind == JobKind::Send)
                PushNoticeLocked(item.req.to, "Hoppie send failed: " + err, true);
        }
        return;
    }

    const HoppieReply reply = ParseReply(res.body);
    if (!reply.ok) {
        const std::string err = RedactSecret(reply.error.empty() ? "Hoppie error" : reply.error, logonCode_);
        lastError_ = err;
        if (item.kind == JobKind::Ping || IsAuthError(err)) {
            const std::string failedStation = station_;
            connState_ = ConnState::Disconnected;
            sendQueue_.clear();
            cooldownKey_ = logonCode_;
            cooldownStation_ = failedStation;
            cooldownReason_ = err;
            cooldownUntil_ = now + settings_.failedLogonCooldownSeconds;
            PushNoticeLocked("CPDLC", "Hoppie rejected logon (" + failedStation + "): " + err, true);
            logger_.Error("Hoppie rejected logon for " + failedStation + ": " + err +
                          " (cooldown " + std::to_string(settings_.failedLogonCooldownSeconds) + "s)");
            station_.clear();
            unitName_.clear();
            core_.SetStation("", "");
        } else {
            ++consecutiveFailures_;
            const int backoff = ComputeBackoffSeconds(consecutiveFailures_);
            nextPollAt_ = now + backoff;
            logger_.Warn("Hoppie error on " + item.req.type + " for " + station_ + ": " + err +
                         " (retry in " + std::to_string(backoff) + "s)");
            if (item.kind == JobKind::Send)
                PushNoticeLocked(item.req.to, "Hoppie error: " + err, true);
        }
        return;
    }

    // Success!
    consecutiveFailures_ = 0;
    lastError_.clear();

    if (item.kind == JobKind::Ping) {
        connState_ = ConnState::Connected;
        nextPollAt_ = now;  // immediate first poll after connect
        PushNoticeLocked("CPDLC", "Connected to Hoppie as " + station_ + " (" + unitName_ + ")", false);
        logger_.Info("connected to Hoppie as " + station_);
        return;
    }

    if (item.kind == JobKind::Send) {
        // Schedule an earlier follow-up poll so pilot replies come back promptly.
        const long long soon = now + postSendPollDelaySeconds_;
        if (nextPollAt_ > soon || nextPollAt_ <= now)
            nextPollAt_ = soon;
        return;
    }

    if (item.kind == JobKind::Poll) {
        for (const auto& msg : reply.messages) {
            core_.OnMessage(msg, now);
        }
        DrainCoreOutgoingLocked();
        nextPollAt_ = now + PickPollIntervalLocked();
    }
}

bool CpdlcManager::StepWorkerOnce()
{
    WorkItem item;
    int timeoutMs = 15000;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (stopRequested_.load(std::memory_order_relaxed))
            return false;
        if (!DequeueNextWorkLocked(Now(), item))
            return false;
        timeoutMs = requestTimeoutMs_;
        cancelRequest_.store(false, std::memory_order_relaxed);
    }

    HoppieTransportResult res;
    if (transport_) {
        res = transport_->Send(item.req, timeoutMs, &cancelRequest_);
    } else {
        res.ok = false;
        res.error = "no Hoppie transport configured";
    }

    {
        std::lock_guard<std::mutex> lock(mutex_);
        HandleWorkResultLocked(item, res, Now());
    }
    return true;
}

void CpdlcManager::WorkerLoop()
{
    for (;;) {
        WorkItem item;
        int timeoutMs = 15000;
        {
            std::unique_lock<std::mutex> lock(mutex_);
            for (;;) {
                if (stopRequested_.load(std::memory_order_relaxed))
                    return;
                const long long now = Now();
                if (DequeueNextWorkLocked(now, item)) {
                    timeoutMs = requestTimeoutMs_;
                    cancelRequest_.store(false, std::memory_order_relaxed);
                    break;
                }
                if (connState_ == ConnState::Connected && nextPollAt_ > now) {
                    const long long waitSec = std::min<long long>(nextPollAt_ - now, 5);
                    cv_.wait_for(lock, std::chrono::seconds(waitSec));
                } else {
                    cv_.wait_for(lock, std::chrono::milliseconds(250));
                }
            }
        }

        HoppieTransportResult res;
        if (transport_) {
            res = transport_->Send(item.req, timeoutMs, &cancelRequest_);
        } else {
            res.ok = false;
            res.error = "no Hoppie transport configured";
        }

        {
            std::lock_guard<std::mutex> lock(mutex_);
            HandleWorkResultLocked(item, res, Now());
        }
    }
}

bool CpdlcManager::AcceptLogon(const std::string& callsign)
{
    bool ok = false;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        ok = core_.AcceptLogon(callsign, Now());
        if (ok) {
            logonFirstSeen_.erase(Upper(callsign));
            DrainCoreOutgoingLocked();
        }
    }
    if (ok)
        cv_.notify_all();
    return ok;
}

bool CpdlcManager::RejectLogon(const std::string& callsign)
{
    bool ok = false;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        ok = core_.RejectLogon(callsign, Now());
        if (ok) {
            logonFirstSeen_.erase(Upper(callsign));
            DrainCoreOutgoingLocked();
        }
    }
    if (ok)
        cv_.notify_all();
    return ok;
}

bool CpdlcManager::Send(const std::string& callsign, const Uplink& u, bool answering)
{
    bool ok = false;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (connState_ != ConnState::Connected)
            return false;
        ok = core_.Send(callsign, u, Now(), answering);
        if (ok)
            DrainCoreOutgoingLocked();
    }
    if (ok)
        cv_.notify_all();
    return ok;
}

bool CpdlcManager::SendFreeText(const std::string& callsign, const std::string& text, const std::string& ra)
{
    const std::string t = Trim(text);
    if (Trim(callsign).empty() || t.empty())
        return false;
    return Send(callsign, Text(t, ra), false);
}

bool CpdlcManager::AnswerRequest(const std::string& callsign, const std::string& word)
{
    bool ok = false;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (connState_ != ConnState::Connected)
            return false;
        ok = core_.AnswerRequest(callsign, word, Now());
        if (ok)
            DrainCoreOutgoingLocked();
    }
    if (ok)
        cv_.notify_all();
    return ok;
}

bool CpdlcManager::GrantPendingRequest(const std::string& callsign, int currentAltitudeFt)
{
    bool ok = false;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (connState_ != ConnState::Connected)
            return false;
        Aircraft* ac = core_.Find(callsign);
        if (!ac || ac->pendingRequest < 0 || ac->pendingRequest >= static_cast<int>(ac->log.size()))
            return false;
        const Request req = ParseRequest(ac->log[static_cast<size_t>(ac->pendingRequest)].text);
        const Uplink u = Grant(req, currentAltitudeFt, settings_.transitionAltitudeFt);
        if (u.text.empty())
            return false;
        ok = core_.Send(callsign, u, Now(), true);
        if (ok)
            DrainCoreOutgoingLocked();
    }
    if (ok)
        cv_.notify_all();
    return ok;
}

bool CpdlcManager::StartTransfer(const std::string& callsign, const std::string& nextStation,
                                 const std::string& unitName, const std::string& frequency)
{
    bool ok = false;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (connState_ != ConnState::Connected)
            return false;
        ok = core_.StartTransfer(callsign, nextStation, unitName, frequency, Now());
        if (ok)
            DrainCoreOutgoingLocked();
    }
    if (ok)
        cv_.notify_all();
    return ok;
}

bool CpdlcManager::SendLogoff(const std::string& callsign)
{
    bool ok = false;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (connState_ != ConnState::Connected)
            return false;
        ok = core_.SendLogoff(callsign, Now());
        if (ok) {
            logonFirstSeen_.erase(Upper(callsign));
            DrainCoreOutgoingLocked();
        }
    }
    if (ok)
        cv_.notify_all();
    return ok;
}

void CpdlcManager::OnTagChange(const std::string& callsign, Kind kind, int value,
                               const std::string& point, bool trackedByMe)
{
    std::lock_guard<std::mutex> lock(mutex_);
    if (connState_ != ConnState::Connected)
        return;
    core_.OnTagChange(callsign, kind, value, point, trackedByMe, settings_.tagUplink, Now());
}

void CpdlcManager::ForgetAircraft(const std::string& callsign)
{
    std::lock_guard<std::mutex> lock(mutex_);
    logonFirstSeen_.erase(Upper(callsign));
    core_.Forget(callsign);
}

bool CpdlcManager::GetBadge(const std::string& callsign, long long now, Badge& out) const
{
    std::lock_guard<std::mutex> lock(mutex_);
    const Aircraft* ac = core_.Find(callsign);
    if (!ac)
        return false;
    out = BadgeFor(*ac, now);
    return !out.status.empty();
}

AcState CpdlcManager::GetAircraftState(const std::string& callsign) const
{
    std::lock_guard<std::mutex> lock(mutex_);
    const Aircraft* ac = core_.Find(callsign);
    return ac ? ac->state : AcState::None;
}

bool CpdlcManager::GetPendingRequestText(const std::string& callsign, std::string& outText) const
{
    std::lock_guard<std::mutex> lock(mutex_);
    const Aircraft* ac = core_.Find(callsign);
    if (!ac || ac->pendingRequest < 0 || ac->pendingRequest >= static_cast<int>(ac->log.size()))
        return false;
    outText = ac->log[static_cast<size_t>(ac->pendingRequest)].text;
    return true;
}

bool CpdlcManager::HasActiveAlert(long long now) const
{
    std::lock_guard<std::mutex> lock(mutex_);
    for (const auto& kv : core_.All()) {
        const Badge b = BadgeFor(kv.second, now);
        if (b.blink || b.tone == Tone::Request || b.tone == Tone::Unable || b.tone == Tone::Error)
            return true;
    }
    return false;
}

std::vector<RadarBoxItem> CpdlcManager::GetRadarBoxes(long long now) const
{
    std::vector<RadarBoxItem> out;
    std::lock_guard<std::mutex> lock(mutex_);
    if (!settings_.radarBox)
        return out;
    for (const auto& kv : core_.All()) {
        const Badge b = BadgeFor(kv.second, now);
        if (!b.box)
            continue;
        if (!settings_.radarBoxIdle && b.status == "DL")
            continue;
        out.push_back({kv.first, b});
    }
    return out;
}

std::vector<RadarDownlinkItem> CpdlcManager::GetRadarDownlinks() const
{
    std::vector<RadarDownlinkItem> out;
    std::lock_guard<std::mutex> lock(mutex_);
    if (!settings_.downlinkLine)
        return out;
    for (const auto& kv : core_.All()) {
        const Downlink d = DownlinkLine(kv.second);
        if (d.shown)
            out.push_back({kv.first, d});
    }
    return out;
}

std::string CpdlcManager::GetWindowTitle() const
{
    std::lock_guard<std::mutex> lock(mutex_);
    if (connState_ == ConnState::Connecting)
        return "CPDLC - CONNECTING " + station_;
    if (connState_ != ConnState::Connected)
        return MessageWindowTitle("", "");
    return MessageWindowTitle(station_, unitName_);
}

std::vector<MessageRow> CpdlcManager::GetWindowRows() const
{
    std::lock_guard<std::mutex> lock(mutex_);
    return MessageWindowRows(core_, settings_.messageWindowRows);
}

std::vector<WindowButton> CpdlcManager::GetWindowButtons(const MessageRow& row, int currentAltitudeFt) const
{
    std::lock_guard<std::mutex> lock(mutex_);
    return MessageWindowButtons(row, currentAltitudeFt, settings_.transitionAltitudeFt);
}

std::vector<Effect> CpdlcManager::TakeEffects()
{
    std::lock_guard<std::mutex> lock(mutex_);
    return core_.TakeEffects();
}

std::vector<Notice> CpdlcManager::TakeNotices()
{
    std::lock_guard<std::mutex> lock(mutex_);
    auto notices = core_.TakeNotices();
    for (auto& n : extraNotices_)
        notices.push_back(std::move(n));
    extraNotices_.clear();
    return notices;
}

} // namespace vcl
