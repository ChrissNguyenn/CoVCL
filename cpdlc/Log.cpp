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
#include "Log.h"

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <ctime>
#ifdef _WIN32
#include <share.h>
#endif

#include "Hoppie.h"
#include "Text.h"

namespace vcl {

const char* LogLevelName(LogLevel level)
{
    switch (level) {
    case LogLevel::Debug: return "DEBUG";
    case LogLevel::Info:  return "INFO";
    case LogLevel::Warn:  return "WARN";
    case LogLevel::Error: return "ERROR";
    }
    return "INFO";
}

std::string FormatUtcIso(long long epochSeconds)
{
    const std::time_t tt = static_cast<std::time_t>(epochSeconds);
    std::tm tmUtc {};
#ifdef _WIN32
    if (gmtime_s(&tmUtc, &tt) != 0)
        return "1970-01-01T00:00:00Z";
#else
    if (!gmtime_r(&tt, &tmUtc))
        return "1970-01-01T00:00:00Z";
#endif
    char buf[32];
    std::snprintf(buf, sizeof buf, "%04d-%02d-%02dT%02d:%02d:%02dZ",
                  tmUtc.tm_year + 1900, tmUtc.tm_mon + 1, tmUtc.tm_mday,
                  tmUtc.tm_hour, tmUtc.tm_min, tmUtc.tm_sec);
    return buf;
}

std::string RedactSecret(std::string text, const std::string& secret)
{
    if (!secret.empty()) {
        text = ReplaceAll(text, secret, "[REDACTED]");
        const std::string encoded = UrlEncode(secret);
        if (!encoded.empty() && encoded != secret)
            text = ReplaceAll(text, encoded, "[REDACTED]");
    }
    // Defense-in-depth: scrub any logon=<value> parameter in URL/form strings.
    std::string lower = Lower(text);
    size_t pos = 0;
    while ((pos = lower.find("logon=", pos)) != std::string::npos) {
        const size_t valStart = pos + 6;
        const size_t valEnd = text.find_first_of("& \t\r\n\"'\\", valStart);
        const size_t len = (valEnd == std::string::npos ? text.size() : valEnd) - valStart;
        text.replace(valStart, len, "[REDACTED]");
        lower = Lower(text);
        pos = valStart + 10;
    }
    // Defense-in-depth: scrub any "Authorization: <value>" header fragment.
    pos = 0;
    while ((pos = lower.find("authorization:", pos)) != std::string::npos) {
        size_t valStart = pos + 14;
        while (valStart < text.size() && (text[valStart] == ' ' || text[valStart] == '\t'))
            ++valStart;
        const size_t valEnd = text.find_first_of("\r\n", valStart);
        const size_t len = (valEnd == std::string::npos ? text.size() : valEnd) - valStart;
        text.replace(valStart, len, "[REDACTED]");
        lower = Lower(text);
        pos = valStart + 10;
    }
    return text;
}

Logger::Logger(LogLevel level) : level_(level) {}

Logger::~Logger()
{
    std::lock_guard<std::mutex> lock(mutex_);
    if (file_) {
        std::fclose(file_);
        file_ = nullptr;
    }
}

void Logger::SetLevel(LogLevel level)
{
    std::lock_guard<std::mutex> lock(mutex_);
    level_ = level;
}

LogLevel Logger::Level() const
{
    std::lock_guard<std::mutex> lock(mutex_);
    return level_;
}

void Logger::SetSecret(const std::string& secret)
{
    std::lock_guard<std::mutex> lock(mutex_);
    secret_ = Trim(secret);
}

void Logger::SetSink(Sink sink)
{
    std::lock_guard<std::mutex> lock(mutex_);
    sink_ = std::move(sink);
}

bool Logger::SetLogFile(const std::string& path, std::string& error)
{
    std::FILE* opened = nullptr;
    if (!path.empty()) {
#ifdef _WIN32
        opened = _fsopen(path.c_str(), "ab", _SH_DENYNO);
#else
        opened = std::fopen(path.c_str(), "ab");
#endif
        if (!opened) {
#ifdef _WIN32
            char errBuf[128] = {};
            strerror_s(errBuf, sizeof errBuf, errno);
            error = "cannot open log file '" + path + "': " + errBuf;
#else
            error = "cannot open log file '" + path + "': " + std::strerror(errno);
#endif
            return false;
        }
    }
    std::lock_guard<std::mutex> lock(mutex_);
    if (file_) {
        std::fclose(file_);
        file_ = nullptr;
    }
    file_ = opened;
    return true;
}

void Logger::Log(LogLevel level, const std::string& message)
{
    Sink sinkCopy;
    std::string secretCopy;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (static_cast<int>(level) < static_cast<int>(level_))
            return;
        sinkCopy = sink_;
        secretCopy = secret_;
    }
    const std::string clean = RedactSecret(message, secretCopy);
    const std::string line = FormatUtcIso(static_cast<long long>(std::time(nullptr))) + " [" +
                             LogLevelName(level) + "] " + clean;
    if (sinkCopy)
        sinkCopy(level, line);
    std::lock_guard<std::mutex> lock(mutex_);
    if (file_) {
        std::fprintf(file_, "%s\n", line.c_str());
        std::fflush(file_);
    }
}

} // namespace vcl
