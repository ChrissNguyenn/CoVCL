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
// Top-down airport DCL (PDC) ownership from sector file (.ese) OWNER lists. No EuroScope code.
#pragma once
#include <map>
#include <string>
#include <vector>

namespace vcl {

// Sector file (.ese) SECTOR blocks: airport (DEPAPT) -> the OWNER position IDs of its sectors, in file order,
// each once.
std::map<std::string, std::vector<std::string>> DepartureOwners(const std::string& ese);

struct OnlineController {
    std::string callsign;    // VVTS_DEL
    std::string positionId;  // TSD
    int facility = 0;        // EuroScope facility: 2 DEL, 3 GND, 4 TWR, 5 APP, 6 CTR
};

// The online candidate with the lowest facility (DEL before GND, TWR, APP, CTR); between equal facilities, the
// first in the sector file's OWNER order. nullptr when none is online.
const OnlineController* DclOwner(const std::vector<std::string>& candidates,
                                 const std::vector<OnlineController>& online);

} // namespace vcl
