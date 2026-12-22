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
#include "TagUplink.h"

#include <cstdlib>

#include "Text.h"

namespace vcl {

bool IsValidTagValue(Kind kind, int value, const std::string& point)
{
    switch (kind) {
    case Kind::Level:
        return value > 2;  // 0: cleared, 1: ILS approach, 2: visual approach
    case Kind::Heading:
        return value >= 1 && value <= 360;
    case Kind::Speed:
    case Kind::Mach:
        return value > 0;
    case Kind::Direct:
        return !Trim(point).empty();
    default:
        return false;
    }
}

Uplink BuildTagUplink(const TagDue& d, int currentAltitudeFt, int transitionAltitudeFt)
{
    switch (d.kind) {
    case Kind::Level:
        if (std::abs(d.value - currentAltitudeFt) <= LEVEL_MAINTAIN_BAND_FT)
            return Maintain(d.value, transitionAltitudeFt);
        return d.value > currentAltitudeFt ? Climb(d.value, transitionAltitudeFt)
                                           : Descend(d.value, transitionAltitudeFt);
    case Kind::Heading:
        return FlyHeading(d.value);
    case Kind::Speed:
        return MaintainSpeed(d.value);
    case Kind::Mach:
        return MaintainMach(d.value);
    case Kind::Direct:
        return DirectTo(d.point);
    default:
        return Uplink();
    }
}

bool MatchesRequest(const Request& r, const TagDue& d)
{
    if (r.kind == Kind::None || r.kind != d.kind)
        return false;
    if (r.kind == Kind::Direct)
        return Upper(Trim(r.point)) == Upper(Trim(d.point));
    return r.value == d.value;
}

void TagUplink::OnChange(const std::string& callsign, Kind kind, int value, const std::string& point, long long now)
{
    const std::string cs = Upper(callsign);
    const std::string pt = Upper(Trim(point));
    const Key key{cs, kind};
    if (!IsValidTagValue(kind, value, pt)) {
        pending_.erase(key);
        return;
    }
    const Value v{kind == Kind::Direct ? 0 : value, kind == Kind::Direct ? pt : ""};
    const auto it = last_.find(key);
    if (it != last_.end() && it->second == v) {
        pending_.erase(key);
        return;
    }
    pending_[key] = {v, now};
}

void TagUplink::Record(const std::string& callsign, Kind kind, int value, const std::string& point)
{
    const std::string pt = Upper(Trim(point));
    if (!IsValidTagValue(kind, value, pt))
        return;
    const Key key{Upper(callsign), kind};
    const Value v{kind == Kind::Direct ? 0 : value, kind == Kind::Direct ? pt : ""};
    last_[key] = v;
    const auto pit = pending_.find(key);
    if (pit != pending_.end() && pit->second.val == v)
        pending_.erase(pit);
}

std::vector<TagDue> TagUplink::Due(long long now, int delaySeconds)
{
    const int delay = delaySeconds < 0 ? 0 : delaySeconds;
    std::vector<TagDue> due;
    for (auto it = pending_.begin(); it != pending_.end();) {
        if (now - it->second.updatedAt < delay) {
            ++it;
            continue;
        }
        const auto lit = last_.find(it->first);
        if (lit == last_.end() || !(lit->second == it->second.val))
            due.push_back({it->first.first, it->first.second, it->second.val.value, it->second.val.point});
        it = pending_.erase(it);
    }
    return due;
}

void TagUplink::Forget(const std::string& callsign)
{
    const std::string cs = Upper(callsign);
    for (auto it = pending_.begin(); it != pending_.end();)
        it = it->first.first == cs ? pending_.erase(it) : std::next(it);
    for (auto it = last_.begin(); it != last_.end();)
        it = it->first.first == cs ? last_.erase(it) : std::next(it);
}

void TagUplink::Clear()
{
    pending_.clear();
    last_.clear();
}

} // namespace vcl
