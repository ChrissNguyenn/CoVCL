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
// Local persistence for the controller's personal Hoppie logon code.
// Stored ONLY in a local gitignored file beside CoVCL.dll - never written to config.toml.
#pragma once

#include <string>

namespace vcl {

inline constexpr const char* kLogonFileName = "CoVCL-hoppie-logon.txt";

// Reads and trims the Hoppie logon code from path. Returns empty string if absent or empty.
std::string LoadLogonCode(const std::string& path);

// Writes the trimmed Hoppie logon code to path. Never logs the code.
bool SaveLogonCode(const std::string& path, const std::string& code, std::string& error);

} // namespace vcl
