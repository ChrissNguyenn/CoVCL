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
#include "DclOwners.h"

#include <algorithm>

#include "Text.h"

namespace vcl {

std::map<std::string, std::vector<std::string>> DepartureOwners(const std::string& ese)
{
    std::map<std::string, std::vector<std::string>> out;
    std::vector<std::string> owners;
    for (std::string line : Split(ese, '\n')) {
        line = Trim(line);
        if (StartsWith(line, "SECTOR:") || StartsWith(line, "[")) {
            owners.clear();
        } else if (StartsWith(line, "OWNER:")) {
            owners = Split(line.substr(6), ':');
        } else if (StartsWith(line, "DEPAPT:")) {
            for (const std::string& ap : Split(line.substr(7), ':')) {
                std::vector<std::string>& list = out[Upper(Trim(ap))];
                for (const std::string& o : owners)
                    if (!Trim(o).empty() && std::find(list.begin(), list.end(), Upper(Trim(o))) == list.end())
                        list.push_back(Upper(Trim(o)));
            }
        }
    }
    out.erase("");
    return out;
}

const OnlineController* DclOwner(const std::vector<std::string>& candidates,
                                 const std::vector<OnlineController>& online)
{
    const OnlineController* best = nullptr;
    size_t bestRank = 0;
    for (const OnlineController& c : online) {
        const auto it = std::find(candidates.begin(), candidates.end(), Upper(c.positionId));
        if (it == candidates.end() || c.facility <= 0)
            continue;
        const size_t rank = static_cast<size_t>(c.facility) * 1000 + static_cast<size_t>(it - candidates.begin());
        if (!best || rank < bestRank) {
            best = &c;
            bestRank = rank;
        }
    }
    return best;
}

} // namespace vcl
