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
// Hoppie ACARS HTTPS transport abstraction and libcurl implementation.
// Never redirects POSTs carrying the logon code and never exposes the logon code in errors.
#pragma once

#include <atomic>
#include <string>

namespace vcl {

inline constexpr const char* kDefaultHoppieUrl = "https://www.hoppie.nl/acars/system/connect.html";

struct HoppieRequest {
    std::string logon;  // Secret Hoppie logon code; NEVER log or include in errors.
    std::string from;   // Hoppie ground station address, e.g. "VVHM".
    std::string to;     // Aircraft callsign or "SERVER".
    std::string type;   // "ping", "poll", "cpdlc", "telex".
    std::string packet;
};

struct HoppieTransportResult {
    bool ok = false;       // True when HTTP 200 was received.
    int httpStatus = 0;
    std::string body;
    std::string error;     // Always sanitized via RedactSecret.
};

class IHoppieTransport {
public:
    virtual ~IHoppieTransport() = default;
    virtual HoppieTransportResult Send(const HoppieRequest& req, int timeoutMs,
                                       const std::atomic<bool>* cancel = nullptr) = 0;
};

// Real HTTPS transport to Hoppie's connect.html backed by libcurl.
// Enforces TLS verification (SSL_VERIFYPEER=1, SSL_VERIFYHOST=2), disables redirects (FOLLOWLOCATION=0),
// applies connect and total read timeouts, and honours cancel flags promptly on plugin unload.
class LibcurlHoppieTransport : public IHoppieTransport {
public:
    explicit LibcurlHoppieTransport(std::string url = kDefaultHoppieUrl);
    ~LibcurlHoppieTransport() override;

    HoppieTransportResult Send(const HoppieRequest& req, int timeoutMs,
                               const std::atomic<bool>* cancel = nullptr) override;

    const std::string& Url() const { return url_; }

private:
    std::string url_;
};

} // namespace vcl
