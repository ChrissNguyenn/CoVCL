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
// Debounced tag-change tracker for automatic CPDLC uplinks (CFL, heading, speed, mach, direct).
#pragma once

#include <map>
#include <string>
#include <utility>
#include <vector>

#include "Messages.h"

namespace vcl {

inline constexpr int LEVEL_MAINTAIN_BAND_FT = 300;  // within +/-300 ft of current pressure altitude -> MAINTAIN

struct TagDue {
    std::string callsign;
    Kind kind = Kind::None;
    int value = 0;
    std::string point;
};

// True when the tag value is a real clearance (excludes 0 resets, EuroScope's 1/2 approach CFL values, empty directs).
bool IsValidTagValue(Kind kind, int value, const std::string& point);

// Builds the matching CPDLC uplink using the existing message builders.
Uplink BuildTagUplink(const TagDue& d, int currentAltitudeFt, int transitionAltitudeFt);

// True when a parsed pilot request matches the tag clearance in type and value.
bool MatchesRequest(const Request& r, const TagDue& d);

class TagUplink {
public:
    void OnChange(const std::string& callsign, Kind kind, int value, const std::string& point, long long now);
    // Records a sent or WILCO'd clearance so EuroScope writebacks and repeated updates do not echo.
    void Record(const std::string& callsign, Kind kind, int value, const std::string& point);
    std::vector<TagDue> Due(long long now, int delaySeconds);
    void Forget(const std::string& callsign);
    void Clear();

private:
    struct Value {
        int value = 0;
        std::string point;
        bool operator==(const Value& o) const { return value == o.value && point == o.point; }
    };
    struct Pending {
        Value val;
        long long updatedAt = 0;
    };
    using Key = std::pair<std::string, Kind>;

    std::map<Key, Value> last_;
    std::map<Key, Pending> pending_;
};

} // namespace vcl
