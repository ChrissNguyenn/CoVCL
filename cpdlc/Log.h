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
// Structured file/sink logger that redacts Hoppie logon codes and Authorization secrets before output.
#pragma once

#include <cstdio>
#include <functional>
#include <mutex>
#include <string>

namespace vcl {

enum class LogLevel { Debug = 0, Info = 1, Warn = 2, Error = 3 };

const char* LogLevelName(LogLevel level);

// Formats Unix epoch seconds as UTC ISO-8601 ("YYYY-MM-DDTHH:MM:SSZ").
std::string FormatUtcIso(long long epochSeconds);

// Replaces any occurrence of secret (raw or URL-encoded), "logon=..." params, and "Authorization: ..." values.
std::string RedactSecret(std::string text, const std::string& secret = "");

class Logger {
public:
    using Sink = std::function<void(LogLevel, const std::string&)>;

    explicit Logger(LogLevel level = LogLevel::Info);
    ~Logger();

    Logger(const Logger&) = delete;
    Logger& operator=(const Logger&) = delete;

    void SetLevel(LogLevel level);
    LogLevel Level() const;

    // Registers the current Hoppie logon code so every log line redacts it automatically.
    void SetSecret(const std::string& secret);

    // Optional sink invoked for each formatted line (used in unit tests).
    void SetSink(Sink sink);

    // Opens an append log file (shared readable while open on Windows). Empty path closes the file.
    // Returns false and fills error on failure without crashing.
    bool SetLogFile(const std::string& path, std::string& error);

    void Log(LogLevel level, const std::string& message);
    void Debug(const std::string& message) { Log(LogLevel::Debug, message); }
    void Info(const std::string& message) { Log(LogLevel::Info, message); }
    void Warn(const std::string& message) { Log(LogLevel::Warn, message); }
    void Error(const std::string& message) { Log(LogLevel::Error, message); }

private:
    mutable std::mutex mutex_;
    LogLevel level_;
    std::string secret_;
    Sink sink_;
    std::FILE* file_ = nullptr;
};

} // namespace vcl
