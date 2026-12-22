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
#include "LogonStore.h"

#include <fstream>
#include <sstream>

#include "Text.h"

namespace vcl {

std::string LoadLogonCode(const std::string& path)
{
    if (path.empty())
        return "";
    std::ifstream in(path, std::ios::binary);
    if (!in.is_open())
        return "";
    std::ostringstream ss;
    ss << in.rdbuf();
    return Trim(ss.str());
}

bool SaveLogonCode(const std::string& path, const std::string& code, std::string& error)
{
    const std::string trimmed = Trim(code);
    if (path.empty()) {
        error = "logon file path is empty";
        return false;
    }
    if (trimmed.empty()) {
        error = "logon code cannot be empty";
        return false;
    }
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out.is_open()) {
        error = "cannot write logon file";
        return false;
    }
    out << trimmed << "\n";
    out.flush();
    if (!out.good()) {
        error = "failed writing logon file";
        return false;
    }
    return true;
}

} // namespace vcl
