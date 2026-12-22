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
#include "HoppieClient.h"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#endif
#include <curl/curl.h>

#include <algorithm>
#include <mutex>

#include "Hoppie.h"
#include "Log.h"

namespace vcl {

namespace {

constexpr size_t kMaxResponseBytes = 1 << 20;  // 1 MiB

std::once_flag g_curlInitOnce;

void EnsureCurlGlobalInit()
{
    std::call_once(g_curlInitOnce, [] {
        curl_global_init(CURL_GLOBAL_DEFAULT);
    });
}

struct WriteContext {
    std::string* body = nullptr;
    bool overflow = false;
};

size_t WriteCallback(char* ptr, size_t size, size_t nmemb, void* userdata)
{
    const size_t bytes = size * nmemb;
    auto* ctx = static_cast<WriteContext*>(userdata);
    if (!ctx || !ctx->body)
        return 0;
    if (ctx->body->size() + bytes > kMaxResponseBytes) {
        ctx->overflow = true;
        return 0;
    }
    ctx->body->append(ptr, bytes);
    return bytes;
}

int ProgressCallback(void* clientp, curl_off_t, curl_off_t, curl_off_t, curl_off_t)
{
    const auto* cancel = static_cast<const std::atomic<bool>*>(clientp);
    return (cancel && cancel->load(std::memory_order_relaxed)) ? 1 : 0;
}

} // namespace

LibcurlHoppieTransport::LibcurlHoppieTransport(std::string url)
    : url_(std::move(url))
{
    EnsureCurlGlobalInit();
}

LibcurlHoppieTransport::~LibcurlHoppieTransport() = default;

HoppieTransportResult LibcurlHoppieTransport::Send(const HoppieRequest& req, int timeoutMs,
                                                   const std::atomic<bool>* cancel)
{
    HoppieTransportResult res;
    if (url_.empty()) {
        res.error = "Hoppie URL is empty";
        return res;
    }
    if (cancel && cancel->load(std::memory_order_relaxed)) {
        res.error = "request cancelled";
        return res;
    }

    CURL* curl = curl_easy_init();
    if (!curl) {
        res.error = "curl_easy_init failed";
        return res;
    }

    const std::string formBody = FormBody(req.logon, req.from, req.to, req.type, req.packet);
    const long clampedTimeout = static_cast<long>(timeoutMs > 100 ? timeoutMs : 100);
    const long connectTimeout = clampedTimeout < 5000L ? clampedTimeout : 5000L;

    char errBuf[CURL_ERROR_SIZE] = {};
    WriteContext writeCtx{&res.body, false};

    struct curl_slist* headers = nullptr;
    headers = curl_slist_append(headers, "Content-Type: application/x-www-form-urlencoded");
    headers = curl_slist_append(headers, "Expect:");  // avoid 100-continue extra round-trip

    curl_easy_setopt(curl, CURLOPT_URL, url_.c_str());
    curl_easy_setopt(curl, CURLOPT_POST, 1L);
    curl_easy_setopt(curl, CURLOPT_POSTFIELDS, formBody.data());
    curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE, static_cast<long>(formBody.size()));
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(curl, CURLOPT_USERAGENT, "CoVCL-CPDLC/1.0");
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 0L);  // never redirect a POST carrying the logon code
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT_MS, clampedTimeout);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT_MS, connectTimeout);
    curl_easy_setopt(curl, CURLOPT_ERRORBUFFER, errBuf);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, &WriteCallback);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &writeCtx);
    if (cancel) {
        curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
        curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, &ProgressCallback);
        curl_easy_setopt(curl, CURLOPT_XFERINFODATA, const_cast<std::atomic<bool>*>(cancel));
    }

    const CURLcode rc = curl_easy_perform(curl);
    long httpCode = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &httpCode);
    res.httpStatus = static_cast<int>(httpCode);

    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);

    if (writeCtx.overflow) {
        res.ok = false;
        res.body.clear();
        res.error = "Hoppie response exceeded size limit";
        return res;
    }

    if (rc != CURLE_OK) {
        res.ok = false;
        if (rc == CURLE_ABORTED_BY_CALLBACK) {
            res.error = "request cancelled";
        } else {
            const std::string rawErr = errBuf[0] ? std::string(errBuf) : std::string(curl_easy_strerror(rc));
            res.error = RedactSecret(rawErr, req.logon);
        }
        return res;
    }

    if (res.httpStatus != 200) {
        res.ok = false;
        res.error = "HTTP " + std::to_string(res.httpStatus);
        return res;
    }

    res.ok = true;
    return res;
}

} // namespace vcl
