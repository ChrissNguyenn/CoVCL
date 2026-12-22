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
// Portable unit tests for CoVCL's native CPDLC subsystem (no EuroScope, no real network).
#include <atomic>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "cpdlc/Badge.h"
#include "cpdlc/Commands.h"
#include "cpdlc/Config.h"
#include "cpdlc/CpdlcManager.h"
#include "cpdlc/DclOwners.h"
#include "cpdlc/Hoppie.h"
#include "cpdlc/HoppieClient.h"
#include "cpdlc/Log.h"
#include "cpdlc/LogonStore.h"
#include "cpdlc/MessageWindow.h"
#include "cpdlc/Messages.h"
#include "cpdlc/Session.h"
#include "cpdlc/TagUplink.h"
#include "cpdlc/Text.h"

using namespace vcl;

namespace {

int g_failed = 0;
int g_checks = 0;

std::vector<std::pair<const char*, std::function<void()>>>& Tests()
{
    static std::vector<std::pair<const char*, std::function<void()>>> t;
    return t;
}

struct Register {
    Register(const char* n, std::function<void()> f) { Tests().push_back({n, std::move(f)}); }
};

#define TEST(name)                                      \
    static void name();                                 \
    static Register reg_##name(#name, name);            \
    static void name()

#define CHECK(c)                                                                \
    do {                                                                        \
        ++g_checks;                                                             \
        if (!(c)) {                                                             \
            ++g_failed;                                                         \
            std::printf("  FAILED %s:%d: %s\n", __FILE__, __LINE__, #c);        \
        }                                                                       \
    } while (0)

#define CHECK_EQ(a, b)                                                                      \
    do {                                                                                    \
        ++g_checks;                                                                         \
        auto va = (a);                                                                      \
        auto vb = (b);                                                                      \
        if (!(va == vb)) {                                                                  \
            ++g_failed;                                                                     \
            std::printf("  FAILED %s:%d: %s == %s\n", __FILE__, __LINE__, #a, #b);          \
        }                                                                                   \
    } while (0)

HoppieMessage Msg(const std::string& from, const std::string& packet, const std::string& type = "cpdlc")
{
    return HoppieMessage{from, type, packet};
}

std::string ReadWholeFile(const std::filesystem::path& p)
{
    std::ifstream in(p, std::ios::binary);
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

std::filesystem::path TempFilePath(const std::string& name)
{
    const auto now = std::chrono::steady_clock::now().time_since_epoch().count();
    return std::filesystem::temp_directory_path() / ("covcl_test_" + std::to_string(now) + "_" + name);
}

class FakeHoppieTransport : public IHoppieTransport {
public:
    using Handler = std::function<HoppieTransportResult(const HoppieRequest&, int, const std::atomic<bool>*)>;

    explicit FakeHoppieTransport(Handler h = nullptr) : handler_(std::move(h)) {}

    void SetHandler(Handler h)
    {
        std::lock_guard<std::mutex> lock(mu_);
        handler_ = std::move(h);
    }

    HoppieTransportResult Send(const HoppieRequest& req, int timeoutMs,
                               const std::atomic<bool>* cancel) override
    {
        const int cur = ++inFlight_;
        int prevMax = maxInFlight_.load();
        while (cur > prevMax && !maxInFlight_.compare_exchange_weak(prevMax, cur)) {}

        Handler h;
        {
            std::lock_guard<std::mutex> lock(mu_);
            requests_.push_back(req);
            h = handler_;
        }

        HoppieTransportResult res;
        if (h) {
            res = h(req, timeoutMs, cancel);
        } else {
            res.ok = true;
            res.httpStatus = 200;
            res.body = "ok";
        }
        --inFlight_;
        return res;
    }

    std::vector<HoppieRequest> Requests() const
    {
        std::lock_guard<std::mutex> lock(mu_);
        return requests_;
    }

    int MaxInFlight() const { return maxInFlight_.load(); }

private:
    mutable std::mutex mu_;
    Handler handler_;
    std::vector<HoppieRequest> requests_;
    std::atomic<int> inFlight_{0};
    std::atomic<int> maxInFlight_{0};
};

} // namespace

// ---- Core Hoppie & message tests ----

TEST(reply_with_messages)
{
    HoppieReply r = ParseReply("ok {VJC123 cpdlc {/data2/1//Y/REQUEST LOGON}} "
                               "{HVN45 telex {REQUEST PREDEP CLEARANCE HVN45 A321 TO VVTS AT VVNB STAND 12 ATIS A}}");
    CHECK(r.ok);
    CHECK_EQ(r.messages.size(), size_t(2));
    CHECK_EQ(r.messages[0].from, std::string("VJC123"));
    CHECK_EQ(r.messages[0].type, std::string("cpdlc"));
    CHECK_EQ(r.messages[0].packet, std::string("/data2/1//Y/REQUEST LOGON"));
    CHECK_EQ(r.messages[1].type, std::string("telex"));
}

TEST(reply_plain_ok_error_and_peek_ids)
{
    CHECK(ParseReply("ok").ok);
    CHECK(ParseReply("ok\n").messages.empty());
    HoppieReply e = ParseReply("error {illegal logon code}");
    CHECK(!e.ok);
    CHECK_EQ(e.error, std::string("illegal logon code"));
    HoppieReply p = ParseReply("ok {123 VJC1 cpdlc {/data2/3/7/N/WILCO}}");
    CHECK_EQ(p.messages.size(), size_t(1));
    CHECK_EQ(p.messages[0].from, std::string("VJC1"));
}

TEST(cpdlc_packets)
{
    CpdlcPacket p;
    CHECK(ParseCpdlc("/data2/12/5/N/WILCO", p));
    CHECK_EQ(p.min, 12);
    CHECK_EQ(p.mrn, 5);
    CHECK_EQ(p.ra, std::string("N"));
    CHECK_EQ(p.text, std::string("WILCO"));
    CHECK(ParseCpdlc("/DATA2/1//Y/REQUEST DIRECT TO ANBOV/DUE WX", p));
    CHECK_EQ(p.mrn, -1);
    CHECK_EQ(p.text, std::string("REQUEST DIRECT TO ANBOV/DUE WX"));
    CHECK(!ParseCpdlc("REQUEST LOGON", p));
    CHECK_EQ(BuildCpdlc(4, -1, "WU", "CLIMB TO @FL350@"), std::string("/data2/4//WU/CLIMB TO @FL350@"));
    CHECK_EQ(BuildCpdlc(5, 1, "NE", "LOGON ACCEPTED"), std::string("/data2/5/1/NE/LOGON ACCEPTED"));
}

TEST(form_body_is_url_encoded)
{
    CHECK_EQ(FormBody("abc", "VVHN", "VJC1", "cpdlc", "/data2/1//WU/CLIMB TO @FL350@"),
             std::string("logon=abc&from=VVHN&to=VJC1&type=cpdlc&packet=%2Fdata2%2F1%2F%2FWU%2FCLIMB%20TO%20%40FL350%40"));
}

TEST(topsky_cpdlc_file_and_station_matching)
{
    CpdlcConfig c;
    ParseTopSkyCpdlc("[DCL]\r\nDCL:*:SID:<adep2> PDC <number> CLRD TO <ades> VIA <sid> RWY <drwy> ALT <cfl> SQUAWK <assr>.\r\n"
                     "DCL:VVTS:SID:TSN <ades>\r\n[FREETEXT]\r\nFREETEXT:R:NO DELAY EXPECTED\r\nFREETEXT:WU:REPORT: TOD\r\n"
                     "[STATIONS]\r\n//VVHN\r\nLOGIN:VVHA:HANOI CTL:HN1\r\nLOGIN:VVHM:HO CHI MINH CTL:VVHM_*_CTR\r\n"
                     "LOGIN:VVHM:HO CHI MINH CTL:VVHM_CTR\r\nLOGIN:VVNB:NOI BAI:NBT\r\n", c);
    CHECK_EQ(c.stations.size(), size_t(4));
    CHECK(c.ByPosition("hn1") != nullptr);
    CHECK_EQ(c.ByPosition("HN1")->address, std::string("VVHA"));
    CHECK_EQ(c.ByPosition("HN1")->name, std::string("HANOI CTL"));
    CHECK(c.ByPosition("XX") == nullptr);
    CHECK(c.MatchStation("HN1", "VVHN_1_CTR") != nullptr);
    CHECK_EQ(c.MatchStation("HN1", "VVHN_1_CTR")->address, std::string("VVHA"));
    CHECK(c.MatchStation("HCM", "VVHM_CTR") != nullptr);
    CHECK_EQ(c.MatchStation("HCM", "VVHM_CTR")->address, std::string("VVHM"));
    CHECK(c.MatchStation("VHS3", "VVHM_3_CTR") != nullptr);
    CHECK_EQ(c.MatchStation("VHS3", "VVHM_3_CTR")->address, std::string("VVHM"));
    CHECK(c.MatchStation("XX", "WSSS_CTR") == nullptr);
    CHECK_EQ(c.freeTexts.size(), size_t(2));
    CHECK_EQ(c.freeTexts[1].text, std::string("REPORT: TOD"));
    CHECK_EQ(c.Dcl("VVTS", "SID")->text, std::string("TSN <ades>"));
    CHECK(c.Dcl("VVNB", "SID")->airport == "*");
}

TEST(settings_file)
{
    Settings s;
    CHECK_EQ(s.minLogonLevel, 150);
    CHECK_EQ(s.transitionAltitudeFt, 9000);
    CHECK_EQ(s.logonAltitudeGraceSeconds, 60);
    CHECK_EQ(s.pollMin, 45);
    CHECK_EQ(s.pollMax, 75);
    ParseSettings("// comment\nAutoAcceptLogon=1\nPollMin=10\nPollMax=30\nStation=vvhn\nDclRemark=RMK X\n", s);
    CHECK(s.autoAcceptLogon);
    CHECK_EQ(s.pollMin, 20);  // not faster than 20 s
    CHECK_EQ(s.pollMax, 30);
    CHECK_EQ(s.station, std::string("VVHN"));
    CHECK_EQ(s.dclRemark, std::string("RMK X"));
    CHECK(s.radarBox && s.radarBoxIdle);
    CHECK_EQ(s.radarBoxX, -24);
    ParseSettings("RadarBox=0\nRadarBoxIdle=0\nRadarBoxX=+30\nRadarBoxY=-12\nRadarBoxFont=Arial\nRadarBoxFontSize=99\n", s);
    CHECK(!s.radarBox && !s.radarBoxIdle);
    CHECK_EQ(s.radarBoxX, 30);
    CHECK_EQ(s.radarBoxY, -12);
    CHECK_EQ(s.radarBoxFont, std::string("Arial"));
    CHECK_EQ(s.radarBoxFontSize, 11);  // 99 px refused
    int n = 0;
    CHECK(ToSignedInt(" -7 ", n) && n == -7);
    CHECK(!ToSignedInt("-", n) && !ToSignedInt("1-2", n));
}

TEST(all_required_uplinks_and_downlinks)
{
    // Vietnam transition altitude = 9000 ft
    CHECK_EQ(FormatLevel(10000, 9000), std::string("FL100"));
    CHECK_EQ(FormatLevel(9000, 9000), std::string("9000 FT"));
    CHECK_EQ(FormatLevel(35000, 9000), std::string("FL350"));

    // UM0, UM1
    CHECK_EQ(Answer("UNABLE").text, std::string("UNABLE"));
    CHECK_EQ(Answer("UNABLE").ra, std::string("NE"));
    CHECK_EQ(Answer("STANDBY").text, std::string("STANDBY"));
    CHECK_EQ(Answer("STANDBY").ra, std::string("NE"));

    // UM20, UM23
    CHECK_EQ(Climb(35000, 9000).text, std::string("CLIMB TO @FL350@"));
    CHECK_EQ(Climb(35000, 9000).ra, std::string("WU"));
    CHECK_EQ(Descend(8000, 9000).text, std::string("DESCEND TO @8000 FT@"));
    CHECK_EQ(Descend(8000, 9000).ra, std::string("WU"));

    // UM74
    CHECK_EQ(DirectTo("anbov").text, std::string("PROCEED DIRECT TO @ANBOV@"));
    CHECK_EQ(DirectTo("anbov").ra, std::string("WU"));

    // UM96
    CHECK_EQ(FlyPresentHeading().text, std::string("FLY PRESENT HEADING"));
    CHECK_EQ(FlyPresentHeading().ra, std::string("WU"));

    // UM106, UM108, UM109, UM116
    CHECK_EQ(MaintainSpeed(250).text, std::string("MAINTAIN @250 KT@"));
    CHECK_EQ(MaintainMach(78).text, std::string("MAINTAIN @M.78@"));
    CHECK_EQ(MaintainSpeedOrLess(250).text, std::string("MAINTAIN @250 KT@ OR LESS"));
    CHECK_EQ(MaintainMachOrLess(78).text, std::string("MAINTAIN @M.78@ OR LESS"));
    CHECK_EQ(MaintainSpeedOrGreater(280).text, std::string("MAINTAIN @280 KT@ OR GREATER"));
    CHECK_EQ(MaintainMachOrGreater(80).text, std::string("MAINTAIN @M.80@ OR GREATER"));
    CHECK_EQ(ResumeNormalSpeed().text, std::string("RESUME NORMAL SPEED"));
    CHECK_EQ(ResumeNormalSpeed().ra, std::string("WU"));

    // UM117, UM120b
    CHECK_EQ(ContactUnit("Ho Chi Minh", "120.700").text, std::string("CONTACT @HO CHI MINH@ @120.700@"));
    CHECK_EQ(MonitorUnit("Hanoi", "125.500").text, std::string("MONITOR @HANOI@ @125.500@"));
    CHECK_EQ(MonitorUnit("Hanoi", "125.500").ra, std::string("WU"));

    // UM123, UM157, UM179, UM190, Logoff
    CHECK_EQ(SquawkCode("2341").text, std::string("SQUAWK @2341@"));
    CHECK_EQ(CheckStuckMicrophone("120.700").text, std::string("CHECK STUCK MICROPHONE @120.700@"));
    CHECK_EQ(CheckStuckMicrophone("120.700").ra, std::string("NE"));
    CHECK_EQ(SquawkIdent().text, std::string("SQUAWK IDENT"));
    CHECK_EQ(SquawkIdent().ra, std::string("WU"));
    CHECK_EQ(FlyHeading(90).text, std::string("FLY HEADING @090@"));
    CHECK_EQ(FlyHeading(360).text, std::string("FLY HEADING @360@"));
    CHECK_EQ(Logoff().text, std::string("LOGOFF"));
    CHECK_EQ(Logoff().ra, std::string("N"));

    // Downlinks: DM6 (level), DM18 (speed/mach), DM22 (direct)
    Request r = ParseRequest("REQUEST CLIMB TO FL370 DUE TO WEATHER");
    CHECK(r.kind == Kind::Level);
    CHECK_EQ(r.value, 37000);
    CHECK_EQ(Grant(r, 33000, 9000).text, std::string("CLIMB TO @FL370@"));

    r = ParseRequest("REQUEST FL310");
    CHECK_EQ(Grant(r, 35000, 9000).text, std::string("DESCEND TO @FL310@"));

    r = ParseRequest("REQUEST SPEED 250 KT");
    CHECK(r.kind == Kind::Speed);
    CHECK_EQ(Grant(r, 35000, 9000).text, std::string("MAINTAIN @250 KT@"));

    r = ParseRequest("REQUEST MACH .78");
    CHECK(r.kind == Kind::Mach);
    CHECK_EQ(Grant(r, 35000, 9000).text, std::string("MAINTAIN @M.78@"));

    r = ParseRequest("REQUEST DIRECT TO ANBOV");
    CHECK(r.kind == Kind::Direct);
    CHECK_EQ(Grant(r, 0, 9000).text, std::string("PROCEED DIRECT TO @ANBOV@"));

    r = ParseRequest("REQUEST HEADING 090");
    CHECK_EQ(Grant(r, 0, 9000).text, std::string("FLY HEADING @090@"));

    r = ParseRequest("REQUEST VOICE CONTACT");
    CHECK(r.kind == Kind::None);
    CHECK(Grant(r, 0, 9000).text.empty());

    // Pilot response words
    for (const char* w : {"WILCO", "UNABLE", "STANDBY", "ROGER", "AFFIRM", "NEGATIVE"})
        CHECK_EQ(ResponseWord(w), std::string(w));
    CHECK(ResponseWord("HELLO").empty());
}

TEST(dcl_request_and_template)
{
    DclRequest d = ParseDclRequest("REQUEST PREDEP CLEARANCE HVN45 A321 TO VVTS AT VVNB STAND 12 ATIS A");
    CHECK(d.ok);
    CHECK_EQ(d.destination, std::string("VVTS"));
    CHECK_EQ(d.departure, std::string("VVNB"));
    CHECK_EQ(d.stand, std::string("12"));
    CHECK_EQ(d.atis, std::string("A"));
    CHECK(!ParseDclRequest("HELLO").ok);
    std::map<std::string, std::string> v = {{"adep2", "VVNB"}, {"number", "001"}, {"ades", "VVTS"}, {"sid", "ANBOV1A"},
                                            {"drwy", "29R"}, {"cfl", "9000"}, {"assr", "2201"}, {"freq", "121.900"}};
    CHECK_EQ(FillTemplate("<adep2> PDC <number> CLRD TO <ades> VIA <sid> RWY <drwy> ALT <cfl> SQUAWK <assr>. <rmk> "
                          "REPORT READY ON <freq>.", v),
             std::string("VVNB PDC 001 CLRD TO VVTS VIA ANBOV1A RWY 29R ALT 9000 SQUAWK 2201. REPORT READY ON 121.900."));
}

TEST(short_text)
{
    CHECK_EQ(ShortText("CLIMB TO @FL350@"), std::string("CLB FL350"));
    CHECK_EQ(ShortText("REQUEST DIRECT TO ANBOV"), std::string("RQ DCT ANBOV"));
    CHECK_EQ(ShortText("CONTACT @HO CHI MINH CTL@ @120.700@").size(), size_t(15));
    CHECK_EQ(ShortText("FLY PRESENT HEADING"), std::string("PRSNT HDG"));
    CHECK_EQ(ShortText("RESUME NORMAL SPEED"), std::string("NORM SPD"));
    CHECK_EQ(ShortText("SQUAWK IDENT"), std::string("SQ IDENT"));
}

// ---- Core session state machine tests ----

TEST(logon_uplink_wilco_effect)
{
    Core c;
    c.SetStation("VVHA", "HANOI CTL");
    c.OnMessage(Msg("VJC123", "/data2/1//Y/REQUEST LOGON"), 100);
    CHECK(c.Find("VJC123")->state == AcState::LogonRequested);
    CHECK(c.AcceptLogon("VJC123", 101));
    std::vector<Outgoing> out = c.TakeOutgoing();
    CHECK_EQ(out.size(), size_t(2));
    CHECK_EQ(out[0].packet, std::string("/data2/1/1/NE/LOGON ACCEPTED"));
    CHECK_EQ(out[1].packet, std::string("/data2/2//NE/CURRENT ATC UNIT@_@VVHA@_@HANOI CTL"));
    CHECK(c.Find("VJC123")->state == AcState::Connected);

    CHECK(c.Send("VJC123", Climb(35000, 9000), 110));
    out = c.TakeOutgoing();
    CHECK_EQ(out[0].packet, std::string("/data2/3//WU/CLIMB TO @FL350@"));
    CHECK_EQ(c.Find("VJC123")->openUplink, 3);
    c.OnMessage(Msg("VJC123", "/data2/2/3/N/WILCO"), 150);
    std::vector<Effect> fx = c.TakeEffects();
    CHECK_EQ(fx.size(), size_t(1));
    CHECK(fx[0].kind == Kind::Level);
    CHECK_EQ(fx[0].value, 35000);
    CHECK_EQ(c.Find("VJC123")->openUplink, -1);
    CHECK(c.Find("VJC123")->log[3].status == MsgStatus::Wilco);

    // WILCO to FLY PRESENT HEADING and SQUAWK IDENT must not emit clobbering effects
    CHECK(c.Send("VJC123", FlyPresentHeading(), 160));   // MIN 4
    c.TakeOutgoing();
    c.OnMessage(Msg("VJC123", "/data2/3/4/N/WILCO"), 165);
    CHECK(c.TakeEffects().empty());

    CHECK(c.Send("VJC123", SquawkIdent(), 170));         // MIN 5
    c.TakeOutgoing();
    c.OnMessage(Msg("VJC123", "/data2/4/5/N/WILCO"), 175);
    CHECK(c.TakeEffects().empty());
}

TEST(pilot_request_standby_then_grant)
{
    Core c;
    c.SetStation("VVHA", "HANOI CTL");
    c.OnMessage(Msg("VJC1", "/data2/1//Y/REQUEST LOGON"), 0);
    c.AcceptLogon("VJC1", 1);
    c.OnMessage(Msg("VJC1", "/data2/2//Y/REQUEST CLIMB TO FL370"), 10);
    Aircraft* ac = c.Find("VJC1");
    CHECK(ac->pendingRequest >= 0);
    c.TakeOutgoing();
    CHECK(c.AnswerRequest("VJC1", "STANDBY", 11));
    CHECK(ac->pendingRequest >= 0 && ac->requestOnStandby);
    CHECK_EQ(c.TakeOutgoing()[0].packet, std::string("/data2/3/2/NE/STANDBY"));
    CHECK(c.Send("VJC1", Grant(ParseRequest(ac->log[ac->pendingRequest].text), 33000, 9000), 20, true));
    CHECK_EQ(c.TakeOutgoing()[0].packet, std::string("/data2/4/2/WU/CLIMB TO @FL370@"));
    CHECK_EQ(ac->pendingRequest, -1);
}

TEST(transfer_contact_wilco_logoff)
{
    Core c;
    c.SetStation("VVHA", "HANOI CTL");
    c.OnMessage(Msg("VJC1", "/data2/1//Y/REQUEST LOGON"), 0);
    c.AcceptLogon("VJC1", 1);
    c.TakeOutgoing();
    CHECK(c.StartTransfer("VJC1", "VVHC", "HO CHI MINH CTL", "120.700", 5));
    std::vector<Outgoing> out = c.TakeOutgoing();
    CHECK_EQ(out.size(), size_t(2));
    CHECK_EQ(out[0].packet, std::string("/data2/3//NE/NEXT DATA AUTHORITY @VVHC@"));
    CHECK_EQ(out[1].packet, std::string("/data2/4//WU/CONTACT @HO CHI MINH CTL@ @120.700@"));
    CHECK(!c.StartTransfer("VJC1", "VVHC", "HO CHI MINH CTL", "120.700", 6));  // only once
    c.OnMessage(Msg("VJC1", "/data2/2/4/N/WILCO"), 30);
    out = c.TakeOutgoing();
    CHECK_EQ(out.size(), size_t(1));
    CHECK_EQ(out[0].packet, std::string("/data2/5//N/LOGOFF"));
    CHECK(c.Find("VJC1")->state == AcState::Ended);
}

TEST(reject_logon_and_unknown_answer)
{
    Core c;
    c.OnMessage(Msg("AB1", "/data2/7//Y/REQUEST LOGON"), 0);
    CHECK(c.RejectLogon("AB1", 1));
    CHECK_EQ(c.TakeOutgoing()[0].packet, std::string("/data2/1/7/NE/UNABLE"));
    CHECK(c.Find("AB1")->state == AcState::None);
    c.OnMessage(Msg("AB1", "/data2/8/99/N/WILCO"), 2);
    CHECK(c.TakeEffects().empty());
}

TEST(badge_follows_the_session)
{
    Core c;
    c.SetStation("VVHA", "HANOI CTL");
    c.OnMessage(Msg("VJC1", "/data2/1//Y/REQUEST LOGON"), 0);
    Badge b = BadgeFor(*c.Find("VJC1"), 0);
    CHECK_EQ(b.status, std::string("LOG?"));
    CHECK(b.tone == Tone::Request && b.blink && b.box);
    c.AcceptLogon("VJC1", 1);
    b = BadgeFor(*c.Find("VJC1"), 2);
    CHECK_EQ(b.status, std::string("DL"));
    CHECK(b.tone == Tone::LoggedOn && !b.blink && b.box);
    c.OnMessage(Msg("VJC1", "/data2/2//Y/REQUEST CLIMB TO FL370"), 10);
    b = BadgeFor(*c.Find("VJC1"), 10);
    CHECK_EQ(b.status, std::string("REQ"));
    CHECK_EQ(b.message, ShortText("REQUEST CLIMB TO FL370"));
    CHECK(b.blink);
    c.AnswerRequest("VJC1", "STANDBY", 11);
    b = BadgeFor(*c.Find("VJC1"), 11);
    CHECK(b.status == "STBY" && b.tone == Tone::Standby && !b.blink);
    c.AnswerRequest("VJC1", "UNABLE", 12);
    c.Send("VJC1", Climb(35000, 9000), 20);
    b = BadgeFor(*c.Find("VJC1"), 20);
    CHECK(b.status == "SENT" && b.tone == Tone::Waiting && b.box);
    c.OnMessage(Msg("VJC1", "/data2/3/5/N/UNABLE"), 30);
    b = BadgeFor(*c.Find("VJC1"), 40);
    CHECK_EQ(b.status, std::string("UNABL"));
    CHECK(b.tone == Tone::Unable && b.box);
    b = BadgeFor(*c.Find("VJC1"), 30 + 121);
    CHECK_EQ(b.status, std::string("DL"));
}

TEST(badge_no_answer_transfer_and_end)
{
    Core c;
    c.SetStation("VVHA", "HANOI CTL");
    c.OnMessage(Msg("VJC1", "/data2/1//Y/REQUEST LOGON"), 0);
    c.AcceptLogon("VJC1", 1);
    c.Send("VJC1", DirectTo("ANBOV"), 10);
    c.Tick(400, 300);
    Badge b = BadgeFor(*c.Find("VJC1"), 400);
    CHECK(b.status == "NOANS" && b.tone == Tone::Error && b.box);
    c.StartTransfer("VJC1", "VVHC", "HO CHI MINH CTL", "120.700", 500);
    b = BadgeFor(*c.Find("VJC1"), 500);
    CHECK(b.status == "XFR" && b.tone == Tone::Waiting && b.box);
    c.OnMessage(Msg("VJC1", "/data2/2/5/N/WILCO"), 510);
    b = BadgeFor(*c.Find("VJC1"), 510);
    CHECK(b.status == "END" && b.tone == Tone::Ended && !b.box);
    Aircraft none;
    CHECK(BadgeFor(none, 0).status.empty() && !BadgeFor(none, 0).box);
}

TEST(logon_floor_and_auto_logoff)
{
    CHECK(!BelowLogonFloor(16000, 150));
    CHECK(!BelowLogonFloor(14700, 150));
    CHECK(BelowLogonFloor(14699, 150));
    CHECK(!BelowLogonFloor(5000, 0));

    Core c;
    c.SetStation("VVHA", "HANOI CTL");
    c.OnMessage(Msg("VJC1", "/data2/1//Y/REQUEST LOGON"), 100);
    c.TakeNotices();
    CHECK(c.ProcessLogon("VJC1", true, 12000, 150, true, 100));
    CHECK_EQ(c.TakeOutgoing()[0].packet, std::string("/data2/1/1/NE/UNABLE"));
    CHECK(c.Find("VJC1")->state == AcState::None);

    c.OnMessage(Msg("VJC2", "/data2/2//Y/REQUEST LOGON"), 110);
    CHECK(!c.ProcessLogon("VJC2", false, 0, 150, true, 110));
    CHECK(c.Find("VJC2")->state == AcState::LogonRequested);
    CHECK(c.ProcessLogon("VJC2", true, 16000, 150, true, 111));
    CHECK(c.Find("VJC2")->state == AcState::Connected);
    c.TakeOutgoing();

    CHECK(!c.CheckFloorLogoff("VJC2", 14800, 150, 120));
    CHECK(c.CheckFloorLogoff("VJC2", 14600, 150, 125));
    CHECK_EQ(c.TakeOutgoing()[0].packet, std::string("/data2/4//N/LOGOFF"));
    CHECK(c.Find("VJC2")->state == AcState::Ended);
    CHECK(!c.CheckFloorLogoff("VJC2", 12000, 150, 126));
}

TEST(downlink_line_pilot_request)
{
    Core c;
    c.SetStation("VVHA", "HANOI CTL");
    c.OnMessage(Msg("VJC1", "/data2/1//Y/REQUEST LOGON"), 0);
    CHECK(!DownlinkLine(*c.Find("VJC1")).shown);
    c.AcceptLogon("VJC1", 1);
    c.OnMessage(Msg("VJC1", "/data2/2//Y/REQUEST CLIMB TO FL370"), 10);
    Downlink d = DownlinkLine(*c.Find("VJC1"));
    CHECK(d.shown);
    CHECK_EQ(d.count, 1);
    CHECK_EQ(d.text, std::string("RQ CLB FL370"));
    CHECK_EQ(d.fullText, std::string("REQUEST CLIMB TO FL370"));
    c.Send("VJC1", Climb(37000, 9000), 12, true);
    CHECK(!DownlinkLine(*c.Find("VJC1")).shown);
}

TEST(tag_uplink_debounce_dedupe_and_request_match)
{
    TagUplink t;
    // Scrolling through CFL values sends only the final value after delay seconds
    t.OnChange("hvn123", Kind::Level, 31000, "", 10);
    t.OnChange("HVN123", Kind::Level, 33000, "", 11);
    t.OnChange("HVN123", Kind::Level, 35000, "", 12);
    CHECK(t.Due(14, 3).empty());
    std::vector<TagDue> due = t.Due(15, 3);
    CHECK_EQ(due.size(), size_t(1));
    if (!due.empty()) {
        CHECK_EQ(due[0].callsign, std::string("HVN123"));
        CHECK(due[0].kind == Kind::Level);
        CHECK_EQ(due[0].value, 35000);
        CHECK_EQ(BuildTagUplink(due[0], 31000, 9000).text, std::string("CLIMB TO @FL350@"));
        CHECK_EQ(BuildTagUplink(due[0], 37000, 9000).text, std::string("DESCEND TO @FL350@"));
    }
    CHECK(t.Due(16, 3).empty());

    // Reset / clear and special EuroScope values cancel pending changes
    t.OnChange("HVN123", Kind::Level, 37000, "", 20);
    t.OnChange("HVN123", Kind::Level, 0, "", 21);
    CHECK(t.Due(30, 3).empty());
    t.OnChange("HVN123", Kind::Level, 1, "", 30);
    t.OnChange("HVN123", Kind::Level, 2, "", 30);
    t.OnChange("HVN123", Kind::Heading, 0, "", 30);
    t.OnChange("HVN123", Kind::Heading, 361, "", 30);
    t.OnChange("HVN123", Kind::Speed, 0, "", 30);
    t.OnChange("HVN123", Kind::Mach, 0, "", 30);
    t.OnChange("HVN123", Kind::Direct, 0, "   ", 30);
    CHECK(t.Due(40, 3).empty());

    // Maintain band +/-300 ft
    CHECK_EQ(BuildTagUplink({"HVN123", Kind::Level, 35000, ""}, 35000, 9000).text, std::string("MAINTAIN @FL350@"));
    CHECK_EQ(BuildTagUplink({"HVN123", Kind::Level, 35000, ""}, 34700, 9000).text, std::string("MAINTAIN @FL350@"));
    CHECK_EQ(BuildTagUplink({"HVN123", Kind::Level, 35000, ""}, 35300, 9000).text, std::string("MAINTAIN @FL350@"));
    CHECK_EQ(BuildTagUplink({"HVN123", Kind::Level, 35000, ""}, 34600, 9000).text, std::string("CLIMB TO @FL350@"));
    CHECK_EQ(BuildTagUplink({"HVN123", Kind::Level, 35000, ""}, 35400, 9000).text, std::string("DESCEND TO @FL350@"));
    CHECK_EQ(BuildTagUplink({"HVN123", Kind::Level, 8000, ""}, 12000, 9000).text, std::string("DESCEND TO @8000 FT@"));

    Core c;
    c.SetStation("VVHA", "HANOI CTL");
    // Not connected: ignored
    c.OnTagChange("HVN123", Kind::Level, 35000, "", true, true, 0);
    CHECK(c.TakeDueTagUplinks(10, 3).empty());

    c.OnMessage(Msg("HVN123", "/data2/1//Y/REQUEST LOGON"), 0);
    c.AcceptLogon("HVN123", 1);
    c.TakeOutgoing();

    // Not tracked / disabled: ignored
    c.OnTagChange("HVN123", Kind::Level, 35000, "", false, true, 5);
    c.OnTagChange("HVN123", Kind::Level, 35000, "", true, false, 5);
    CHECK(c.TakeDueTagUplinks(10, 3).empty());

    // Debounce scrolling CFL
    c.OnTagChange("HVN123", Kind::Level, 31000, "", true, true, 10);
    c.OnTagChange("HVN123", Kind::Level, 35000, "", true, true, 12);
    CHECK(c.TakeDueTagUplinks(14, 3).empty());
    due = c.TakeDueTagUplinks(15, 3);
    CHECK_EQ(due.size(), size_t(1));
    CHECK(c.SendTagUplink(due[0], true, true, 31000, 9000, 15));
    CHECK_EQ(c.TakeOutgoing()[0].packet, std::string("/data2/3//WU/CLIMB TO @FL350@"));

    // No echo after WILCO
    c.OnMessage(Msg("HVN123", "/data2/2/3/N/WILCO"), 20);
    CHECK_EQ(c.TakeEffects().size(), size_t(1));
    c.OnTagChange("HVN123", Kind::Level, 35000, "", true, true, 20);
    CHECK(c.TakeDueTagUplinks(30, 3).empty());

    // Speed & Mach tag uplinks
    c.OnTagChange("HVN123", Kind::Speed, 250, "", true, true, 31);
    c.OnTagChange("HVN123", Kind::Mach, 78, "", true, true, 31);
    due = c.TakeDueTagUplinks(34, 3);
    CHECK_EQ(due.size(), size_t(2));
    for (const auto& d : due)
        CHECK(c.SendTagUplink(d, true, true, 35000, 9000, 34));
    auto out = c.TakeOutgoing();
    CHECK_EQ(out.size(), size_t(2));
    if (out.size() == 2) {
        CHECK_EQ(out[0].packet, std::string("/data2/4//WU/MAINTAIN @250 KT@"));
        CHECK_EQ(out[1].packet, std::string("/data2/5//WU/MAINTAIN @M.78@"));
    }

    // Tag change answers matching pending pilot request with MRN
    c.OnMessage(Msg("HVN123", "/data2/3//Y/REQUEST DIRECT TO ANBOV"), 40);
    c.OnTagChange("HVN123", Kind::Direct, 0, "ANBOV", true, true, 41);
    due = c.TakeDueTagUplinks(44, 3);
    CHECK_EQ(due.size(), size_t(1));
    CHECK(c.SendTagUplink(due[0], true, true, 35000, 9000, 44));
    CHECK_EQ(c.TakeOutgoing()[0].packet, std::string("/data2/6/3/WU/PROCEED DIRECT TO @ANBOV@"));
    CHECK_EQ(c.Find("HVN123")->pendingRequest, -1);

    // Non-matching tag change sends clearance without clearing pending request
    c.OnMessage(Msg("HVN123", "/data2/4//Y/REQUEST CLIMB TO FL390"), 50);
    c.OnTagChange("HVN123", Kind::Level, 37000, "", true, true, 51);
    due = c.TakeDueTagUplinks(54, 3);
    CHECK_EQ(due.size(), size_t(1));
    CHECK(c.SendTagUplink(due[0], true, true, 35000, 9000, 54));
    CHECK_EQ(c.TakeOutgoing()[0].packet, std::string("/data2/7//WU/CLIMB TO @FL370@"));
    CHECK(c.Find("HVN123")->pendingRequest >= 0);

    // Logoff clears pending tag changes
    c.OnTagChange("HVN123", Kind::Heading, 180, "", true, true, 60);
    CHECK(c.SendLogoff("HVN123", 61));
    c.TakeOutgoing();
    CHECK(c.TakeDueTagUplinks(70, 3).empty());
}

TEST(message_window_model_and_edit_guard)
{
    CHECK_EQ(MessageWindowTitle("VVHA", "HANOI CTL"), std::string("CPDLC - VVHA / HANOI CTL"));
    CHECK_EQ(MessageWindowTitle("VVHA", ""), std::string("CPDLC - VVHA"));
    CHECK_EQ(MessageWindowTitle("VVHA", "VVHA"), std::string("CPDLC - VVHA"));
    CHECK_EQ(MessageWindowTitle("", ""), std::string("CPDLC - NOT CONNECTED"));
    CHECK_EQ(FormatUtcHHMM(0), std::string("0000"));
    CHECK_EQ(FormatUtcHHMM(12 * 3600 + 34 * 60 + 56), std::string("1234"));
    CHECK_EQ(FormatUtcHHMM(23 * 3600 + 59 * 60 + 59), std::string("2359"));

    Core c;
    c.SetStation("VVHA", "HANOI CTL");
    c.OnMessage(Msg("LOG1", "/data2/1//Y/REQUEST LOGON"), 10);
    auto rows = MessageWindowRows(c, 12);
    CHECK_EQ(rows.size(), size_t(1));
    CHECK_EQ(rows[0].tone, Tone::Request);
    CHECK_EQ(rows[0].status, std::string("OPEN"));
    CHECK_EQ(rows[0].action, RowAction::Logon);
    auto btns = MessageWindowButtons(rows[0]);
    CHECK_EQ(btns.size(), size_t(2));
    CHECK_EQ(btns[0].kind, WindowButtonKind::AcceptLogon);
    CHECK_EQ(btns[1].kind, WindowButtonKind::RejectLogon);

    c.AcceptLogon("LOG1", 20);
    c.OnMessage(Msg("LOG1", "/data2/2//Y/REQUEST CLIMB TO FL370"), 30);
    rows = MessageWindowRows(c, 12);
    CHECK_EQ(rows[0].tone, Tone::Request);
    CHECK_EQ(rows[0].action, RowAction::Request);
    btns = MessageWindowButtons(rows[0], 33000, 9000);
    CHECK_EQ(btns.size(), size_t(4));
    CHECK_EQ(btns[0].label, std::string("ACCEPT: CLIMB TO FL370"));

    // Standby -> Amber, still actionable
    c.AnswerRequest("LOG1", "STANDBY", 35);
    rows = MessageWindowRows(c, 20);
    CHECK_EQ(rows[1].tone, Tone::Standby);
    CHECK_EQ(rows[1].status, std::string("STANDBY"));
    CHECK_EQ(rows[1].action, RowAction::Request);

    // Grant -> open uplink (Waiting), pilot request answered (LoggedOn)
    c.Send("LOG1", Climb(37000, 9000), 40, true);
    rows = MessageWindowRows(c, 20);
    CHECK(rows[0].uplink);
    CHECK_EQ(rows[0].tone, Tone::Waiting);
    CHECK_EQ(rows[0].status, std::string("OPEN"));
    CHECK_EQ(rows[2].tone, Tone::LoggedOn);
    CHECK_EQ(rows[2].status, std::string("ANSWERED"));

    // Pilot UNABLE -> Unable tone
    const int climbMin = c.Find("LOG1")->log.back().min;
    c.OnMessage(Msg("LOG1", "/data2/3/" + std::to_string(climbMin) + "/N/UNABLE"), 50);
    rows = MessageWindowRows(c, 20);
    CHECK_EQ(rows[0].tone, Tone::Unable);
    CHECK_EQ(rows[1].tone, Tone::Unable);
    CHECK_EQ(rows[1].status, std::string("UNABLE"));

    // Timed-out uplink -> Error tone, NO ANSWER
    c.Send("LOG1", MaintainSpeed(250), 100);
    c.Tick(500, 300);
    rows = MessageWindowRows(c, 20);
    CHECK_EQ(rows[0].tone, Tone::Error);
    CHECK_EQ(rows[0].status, std::string("NO ANSWER"));

    // Tag-triggered uplink gets (tag) marker
    c.OnTagChange("LOG1", Kind::Level, 35000, "", true, true, 510);
    auto due = c.TakeDueTagUplinks(513, 3);
    CHECK_EQ(due.size(), size_t(1));
    CHECK(c.SendTagUplink(due[0], true, true, 37000, 9000, 513));
    rows = MessageWindowRows(c, 3);
    CHECK_EQ(rows.size(), size_t(3));
    CHECK(rows[0].fromTag);
    CHECK(rows[0].text.find("(tag)") != std::string::npos);

    // Unparseable pilot request omits ACCEPT button
    MessageRow unp;
    unp.action = RowAction::Request;
    unp.fullText = "REQUEST WEATHER DEVIATION RIGHT 20NM";
    btns = MessageWindowButtons(unp, 35000, 9000);
    CHECK_EQ(btns.size(), size_t(3));
    CHECK_EQ(btns[0].label, std::string("STANDBY"));

    EditPopupGuard g;
    CHECK(!g.Accept(7));
    g.Opened(7);
    CHECK(g.Accept(7));
    CHECK(!g.Accept(7));
    g.Opened(7);
    g.Opened(9);
    CHECK(!g.Accept(7));
    CHECK(g.Accept(9));
}

TEST(dcl_owners_and_badge)
{
    static const char* kEse =
        "[AIRSPACE]\r\n"
        "SECTOR:VVTS-TSG_1:00000:00500\r\nOWNER:TSG:TST:TSA:VVHM\r\nDEPAPT:VVTS\r\n"
        "SECTOR:VVTS-VVTS_DEL:00000:00500\r\nOWNER:TSD\r\nDEPAPT:VVTS\r\n";
    const auto owners = DepartureOwners(kEse);
    CHECK_EQ(owners.size(), size_t(1));
    const OnlineController del{"VVTS_DEL", "TSD", 2}, twr{"VVTS_TWR", "TST", 4}, ctr{"VVHM_CTR", "VVHM", 6};
    CHECK_EQ(DclOwner(owners.at("VVTS"), {ctr, twr, del})->callsign, std::string("VVTS_DEL"));
    CHECK_EQ(DclOwner(owners.at("VVTS"), {ctr})->callsign, std::string("VVHM_CTR"));
    CHECK_EQ(DclBadge('C', "TAXI").status, std::string("NO DCL WILCO"));
    CHECK_EQ(DclBadge('W', "TAXI").status, std::string("DCL"));
}

// ---- CoVCL M12: Commands, Local Logon Store, Redaction & Log File, CpdlcManager ----

TEST(commands_parser)
{
    CpdlcCommand cmd;
    CHECK(!ParseCpdlcCommand(".covcl reload", cmd));
    CHECK(ParseCpdlcCommand(".covcl cpdlc", cmd));
    CHECK(cmd.kind == CpdlcCommandKind::Help);

    CHECK(ParseCpdlcCommand(".covcl cpdlc key MYSECRET123", cmd));
    CHECK(cmd.kind == CpdlcCommandKind::Key);
    CHECK_EQ(cmd.arg1, std::string("MYSECRET123"));

    // Missing key or key with space rejected without leaking secret
    CHECK(ParseCpdlcCommand(".covcl cpdlc key", cmd));
    CHECK(cmd.kind == CpdlcCommandKind::Invalid);
    CHECK(ParseCpdlcCommand(".covcl cpdlc key bad secret", cmd));
    CHECK(cmd.kind == CpdlcCommandKind::Invalid);
    CHECK(cmd.error.find("secret") == std::string::npos);

    CHECK(ParseCpdlcCommand(".covcl cpdlc connect", cmd));
    CHECK(cmd.kind == CpdlcCommandKind::Connect);
    CHECK(cmd.arg1.empty());

    CHECK(ParseCpdlcCommand(".covcl cpdlc connect vvha", cmd));
    CHECK(cmd.kind == CpdlcCommandKind::Connect);
    CHECK_EQ(cmd.arg1, std::string("VVHA"));

    CHECK(ParseCpdlcCommand(".covcl cpdlc disconnect", cmd));
    CHECK(cmd.kind == CpdlcCommandKind::Disconnect);

    CHECK(ParseCpdlcCommand(".covcl cpdlc text hvn123 REPORT READY FOR DESCENT", cmd));
    CHECK(cmd.kind == CpdlcCommandKind::Text);
    CHECK_EQ(cmd.arg1, std::string("HVN123"));
    CHECK_EQ(cmd.arg2, std::string("REPORT READY FOR DESCENT"));

    CHECK(ParseCpdlcCommand(".covcl cpdlc text hvn123", cmd));
    CHECK(cmd.kind == CpdlcCommandKind::Invalid);

    CHECK(ParseCpdlcCommand(".covcl cpdlc window", cmd));
    CHECK(cmd.kind == CpdlcCommandKind::Window);
}

TEST(logon_store_local_file_only)
{
    const auto path = TempFilePath("hoppie_logon.txt");
    std::error_code ec;
    std::filesystem::remove(path, ec);

    CHECK(LoadLogonCode(path.string()).empty());

    std::string err;
    CHECK(!SaveLogonCode(path.string(), "   ", err));
    CHECK(SaveLogonCode(path.string(), "  TOPSECRET_CODE_42  ", err));
    CHECK_EQ(LoadLogonCode(path.string()), std::string("TOPSECRET_CODE_42"));

    std::filesystem::remove(path, ec);
}

TEST(logger_redacts_secret_in_log_file)
{
    const auto logPath = TempFilePath("cpdlc_redact.log");
    std::error_code ec;
    std::filesystem::remove(logPath, ec);

    const std::string secret = "HOPPIE_S3CR3T+CODE/99";
    const std::string encoded = UrlEncode(secret);
    CHECK(encoded != secret);

    {
        Logger logger(LogLevel::Debug);
        std::string err;
        CHECK(logger.SetLogFile(logPath.string(), err));
        logger.SetSecret(secret);

        logger.Info("raw code leaked: " + secret);
        logger.Warn("encoded code leaked: " + encoded);
        logger.Error("form body logon=" + encoded + "&from=VVHM&to=SERVER");
        logger.Error("header Authorization: Bearer " + secret + "\r\nnext");
    }

    const std::string contents = ReadWholeFile(logPath);
    CHECK(!contents.empty());
    CHECK(contents.find(secret) == std::string::npos);
    CHECK(contents.find(encoded) == std::string::npos);
    CHECK(contents.find("[REDACTED]") != std::string::npos);

    std::filesystem::remove(logPath, ec);
}

TEST(manager_connect_poll_uplink_wilco_and_random_interval)
{
    long long fakeNow = 1000;
    int forcedRand = 62;
    auto fake = std::make_shared<FakeHoppieTransport>();
    CpdlcManager mgr(fake, [&]() { return fakeNow; }, [&](int lo, int hi) {
        CHECK_EQ(lo, 45);
        CHECK_EQ(hi, 75);
        return forcedRand;
    });
    mgr.SetPostSendPollDelaySeconds(5);

    std::string err;
    // Cannot connect without logon code
    CHECK(!mgr.Connect("VVHM", "HO CHI MINH CTL", err));
    CHECK(!err.empty());

    mgr.SetLogonCode("DEMO_CODE_XYZ");
    CHECK(mgr.Connect("VVHM", "HO CHI MINH CTL", err));
    CHECK(mgr.ConnectionState() == ConnState::Connecting);

    // Step 1: ping succeeds -> Connected, schedules immediate first poll
    CHECK(mgr.StepWorkerOnce());
    CHECK(mgr.ConnectionState() == ConnState::Connected);
    CHECK_EQ(mgr.NextPollAt(), fakeNow);

    // Step 2: first poll brings REQUEST LOGON from HVN123
    fake->SetHandler([](const HoppieRequest& req, int, const std::atomic<bool>*) {
        HoppieTransportResult r;
        r.ok = true;
        r.httpStatus = 200;
        if (req.type == "poll")
            r.body = "ok {HVN123 cpdlc {/data2/1//Y/REQUEST LOGON}}";
        else
            r.body = "ok";
        return r;
    });
    CHECK(mgr.StepWorkerOnce());
    CHECK_EQ(mgr.NextPollAt(), fakeNow + 62);
    CHECK(mgr.GetAircraftState("HVN123") == AcState::LogonRequested);

    // Tick with altitude FL350 (above FL150) auto-accepts logon and queues 2 uplinks
    mgr.Tick(fakeNow + 1, {{"HVN123", true, 35000, true}});
    CHECK(mgr.GetAircraftState("HVN123") == AcState::Connected);

    // Sends run before next poll!
    fake->SetHandler([](const HoppieRequest&, int, const std::atomic<bool>*) {
        return HoppieTransportResult{true, 200, "ok", ""};
    });
    CHECK(mgr.StepWorkerOnce());  // LOGON ACCEPTED
    CHECK(mgr.StepWorkerOnce());  // CURRENT ATC UNIT
    CHECK(!mgr.StepWorkerOnce()); // Nothing due yet until post-send poll delay

    const auto reqs = fake->Requests();
    CHECK_EQ(reqs.size(), size_t(4));
    if (reqs.size() == 4) {
        CHECK_EQ(reqs[0].type, std::string("ping"));
        CHECK_EQ(reqs[1].type, std::string("poll"));
        CHECK_EQ(reqs[2].type, std::string("cpdlc"));
        CHECK_EQ(reqs[3].type, std::string("cpdlc"));
    }

    // Send Climb FL370 -> pilot WILCO produces Effect
    CHECK(mgr.Send("HVN123", Climb(37000, 9000)));
    CHECK(mgr.StepWorkerOnce());

    fakeNow += 10;
    fake->SetHandler([](const HoppieRequest& req, int, const std::atomic<bool>*) {
        if (req.type == "poll")
            return HoppieTransportResult{true, 200, "ok {HVN123 cpdlc {/data2/2/3/N/WILCO}}", ""};
        return HoppieTransportResult{true, 200, "ok", ""};
    });
    CHECK(mgr.StepWorkerOnce());
    const auto fx = mgr.TakeEffects();
    CHECK_EQ(fx.size(), size_t(1));
    if (!fx.empty()) {
        CHECK_EQ(fx[0].callsign, std::string("HVN123"));
        CHECK(fx[0].kind == Kind::Level);
        CHECK_EQ(fx[0].value, 37000);
    }
}

TEST(manager_backoff_on_failure_and_recovery)
{
    long long fakeNow = 2000;
    auto fake = std::make_shared<FakeHoppieTransport>();
    CpdlcManager mgr(fake, [&]() { return fakeNow; }, [](int lo, int) { return lo; });
    mgr.SetLogonCode("KEY1");
    std::string err;
    CHECK(mgr.Connect("VVHA", "HANOI CTL", err));
    CHECK(mgr.StepWorkerOnce());  // ping ok -> Connected

    // Transient network errors trigger exponential backoff: 5s, 10s, 20s
    fake->SetHandler([](const HoppieRequest&, int, const std::atomic<bool>*) {
        return HoppieTransportResult{false, 0, "", "connection timed out"};
    });
    CHECK(mgr.StepWorkerOnce());
    CHECK_EQ(mgr.ConsecutiveFailures(), 1);
    CHECK_EQ(mgr.NextPollAt(), fakeNow + 5);

    fakeNow += 5;
    CHECK(mgr.StepWorkerOnce());
    CHECK_EQ(mgr.ConsecutiveFailures(), 2);
    CHECK_EQ(mgr.NextPollAt(), fakeNow + 10);

    fakeNow += 10;
    CHECK(mgr.StepWorkerOnce());
    CHECK_EQ(mgr.ConsecutiveFailures(), 3);
    CHECK_EQ(mgr.NextPollAt(), fakeNow + 20);

    // Recovery resets failure count and returns to normal 45-75 s cadence
    fakeNow += 20;
    fake->SetHandler([](const HoppieRequest&, int, const std::atomic<bool>*) {
        return HoppieTransportResult{true, 200, "ok", ""};
    });
    CHECK(mgr.StepWorkerOnce());
    CHECK_EQ(mgr.ConsecutiveFailures(), 0);
    CHECK_EQ(mgr.NextPollAt(), fakeNow + 45);
}

TEST(manager_failed_logon_cooldown_and_key_change)
{
    long long fakeNow = 5000;
    auto fake = std::make_shared<FakeHoppieTransport>([](const HoppieRequest& req, int, const std::atomic<bool>*) {
        if (req.logon == "WRONG_KEY")
            return HoppieTransportResult{true, 200, "error {invalid logon code}", ""};
        return HoppieTransportResult{true, 200, "ok", ""};
    });
    CpdlcManager mgr(fake, [&]() { return fakeNow; });
    mgr.SetLogonCode("WRONG_KEY");

    std::string err;
    CHECK(mgr.Connect("VVHM", "HO CHI MINH CTL", err));
    CHECK(mgr.StepWorkerOnce());  // Hoppie rejects WRONG_KEY -> enters 30s cooldown
    CHECK(mgr.ConnectionState() == ConnState::Disconnected);
    CHECK_EQ(fake->Requests().size(), size_t(1));

    // Repeated connect attempts during cooldown do NOT touch Hoppie
    for (int i = 0; i < 5; ++i) {
        fakeNow += 3;
        err.clear();
        CHECK(!mgr.Connect("VVHM", "HO CHI MINH CTL", err));
        CHECK(err.find("invalid logon code") != std::string::npos);
        CHECK(!mgr.StepWorkerOnce());
    }
    CHECK_EQ(fake->Requests().size(), size_t(1));  // still strictly 1 call!

    // Changing the logon code clears cooldown immediately
    mgr.SetLogonCode("GOOD_KEY");
    CHECK(mgr.Connect("VVHM", "HO CHI MINH CTL", err));
    CHECK(mgr.StepWorkerOnce());
    CHECK(mgr.ConnectionState() == ConnState::Connected);
    CHECK_EQ(fake->Requests().size(), size_t(2));
}

TEST(manager_altitude_grace_fail_open_and_floor)
{
    long long fakeNow = 8000;
    auto fake = std::make_shared<FakeHoppieTransport>();
    CpdlcManager mgr(fake, [&]() { return fakeNow; });

    std::vector<std::string> logLines;
    mgr.GetLogger().SetSink([&](LogLevel, const std::string& line) {
        logLines.push_back(line);
    });
    mgr.SetLogonCode("KEY_GRACE");

    std::string err;
    CHECK(mgr.Connect("VVHM", "HO CHI MINH CTL", err));
    CHECK(mgr.StepWorkerOnce());  // ping ok

    // Poll delivers two logons: GHOST1 (no radar altitude) and LOW1 (at 10,000 ft, below FL150)
    fake->SetHandler([](const HoppieRequest& req, int, const std::atomic<bool>*) {
        if (req.type == "poll") {
            return HoppieTransportResult{
                true, 200,
                "ok {GHOST1 cpdlc {/data2/1//Y/REQUEST LOGON}} {LOW1 cpdlc {/data2/2//Y/REQUEST LOGON}}",
                ""};
        }
        return HoppieTransportResult{true, 200, "ok", ""};
    });
    CHECK(mgr.StepWorkerOnce());

    // t = 8000: LOW1 rejected immediately; GHOST1 waits during 60s grace
    mgr.Tick(fakeNow, {{"LOW1", true, 10000, true}});
    CHECK(mgr.GetAircraftState("LOW1") == AcState::None);
    CHECK(mgr.GetAircraftState("GHOST1") == AcState::LogonRequested);

    // t = 8059: still waiting inside grace period
    mgr.Tick(fakeNow + 59, {});
    CHECK(mgr.GetAircraftState("GHOST1") == AcState::LogonRequested);

    // t = 8060: grace expires -> fail open, accepted, and logged once at INFO
    mgr.Tick(fakeNow + 60, {});
    CHECK(mgr.GetAircraftState("GHOST1") == AcState::Connected);

    int graceLogCount = 0;
    for (const auto& l : logLines) {
        if (l.find("GHOST1") != std::string::npos && l.find("altitude grace") != std::string::npos)
            ++graceLogCount;
    }
    CHECK_EQ(graceLogCount, 1);

    // Connected aircraft later descending below FL150 gets auto-logoff
    mgr.Tick(fakeNow + 70, {{"GHOST1", true, 14000, true}});
    CHECK(mgr.GetAircraftState("GHOST1") == AcState::Ended);
}

TEST(manager_background_thread_one_inflight_and_clean_stop)
{
    std::atomic<bool> requestStarted{false};
    auto fake = std::make_shared<FakeHoppieTransport>([&](const HoppieRequest&, int, const std::atomic<bool>* cancel) {
        requestStarted.store(true);
        // Simulate a slow Hoppie request that exits quickly when cancelled on plugin unload
        for (int i = 0; i < 200; ++i) {
            if (cancel && cancel->load())
                return HoppieTransportResult{false, 0, "", "request cancelled"};
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        return HoppieTransportResult{true, 200, "ok", ""};
    });

    CpdlcManager mgr(fake);
    mgr.SetLogonCode("THREAD_TEST_KEY");
    mgr.Start();

    std::string err;
    CHECK(mgr.Connect("VVHM", "HO CHI MINH CTL", err));

    // Wait for the background thread to enter the in-flight request
    for (int i = 0; i < 200 && !requestStarted.load(); ++i)
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    CHECK(requestStarted.load());

    // Stop() must abort the in-flight request and join quickly (never hang EuroScope on exit)
    const auto t0 = std::chrono::steady_clock::now();
    mgr.Stop();
    const auto elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                               std::chrono::steady_clock::now() - t0)
                               .count();
    CHECK(elapsedMs < 1500);
    CHECK_EQ(fake->MaxInFlight(), 1);
}

#ifdef COVCL_TEST_LIBCURL
TEST(libcurl_transport_guards)
{
    LibcurlHoppieTransport emptyUrl("");
    HoppieRequest req{"SECRET_CURL_99", "VVHM", "SERVER", "ping", ""};
    auto r = emptyUrl.Send(req, 1000);
    CHECK(!r.ok);
    CHECK(r.error.find("SECRET_CURL_99") == std::string::npos);

    LibcurlHoppieTransport normal(kDefaultHoppieUrl);
    std::atomic<bool> cancelled{true};
    auto r2 = normal.Send(req, 1000, &cancelled);
    CHECK(!r2.ok);
    CHECK_EQ(r2.error, std::string("request cancelled"));
}
#endif

int main()
{
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    for (auto& t : Tests()) {
        const int before = g_failed;
        std::printf("run  %s\n", t.first);
        t.second();
        std::printf("%s %s\n", g_failed == before ? "ok  " : "FAIL", t.first);
    }
    std::printf("%d checks, %d failed\n", g_checks, g_failed);
    return g_failed == 0 ? 0 : 1;
}
