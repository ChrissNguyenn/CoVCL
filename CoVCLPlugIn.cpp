#include "pch.h"
#include "CoVCLPlugIn.h"
#include "RadarScreen.h"
#include "cpdlc/Commands.h"
#include "cpdlc/HoppieClient.h"
#include "cpdlc/LogonStore.h"
#include "cpdlc/Text.h"
#include <cstdio>
#include <ctime>
#include <fstream>
#include <sstream>



CoVCLPlugIn::CoVCLPlugIn(void):CPlugIn(EuroScopePlugIn::COMPATIBILITY_CODE, MY_PLUGIN_NAME, MY_PLUGIN_VERSION, MY_PLUGIN_DEVELOPER, MY_PLUGIN_COPYRIGHT)
{
    GdiplusStartup(&gdiplusToken, &gdiplusStartupInput, NULL);

    char DllPathFile[_MAX_PATH];

    GetModuleFileNameA(HINSTANCE(&__ImageBase), DllPathFile, sizeof(DllPathFile));
    DllPath = DllPathFile;
    const size_t lastSlash = DllPath.find_last_of("\\/");
    if (lastSlash != std::string::npos)
        DllPath.resize(lastSlash + 1);
    else
        DllPath.clear();

    Cpdlc = std::make_unique<vcl::CpdlcManager>(std::make_shared<vcl::LibcurlHoppieTransport>());
    std::string logErr;
    Cpdlc->GetLogger().SetLogFile(DllPath + "CoVCL_cpdlc.log", logErr);

    LoadConfigFile();

    Cpdlc->Start();

    Stca = new CSTCA(CoVCLConfig);

    // Register tag items
    RegisterTagItemType("Two number ground speed", CoVCLTags::GS);
    RegisterTagItemType("Vertical Indicator", CoVCLTags::VZ_INDICATOR);
    RegisterTagItemType("Dynamic Coordinated Point (reduced)", CoVCLTags::COPXN_POINT_REDUCED);
    RegisterTagItemType("Dynamic Coordinated Level (reduced)", CoVCLTags::COPXN_ALT_REDUCED);
    RegisterTagItemType("Dynamic Coordinated Level (full)", CoVCLTags::COPXN_ALT_FULL);

    RegisterTagItemType("Dummy item", CoVCLTags::DUMMY);
    RegisterTagItemType("Dummy item (tagged)", CoVCLTags::DUMMY_TAGGED);

    RegisterTagItemType("Scratchpad Indicator (Detail)", CoVCLTags::SCRATCHPAD_INDIC);

    RegisterTagItemType("Conflict group (Detail)", CoVCLTags::CONFLICT_GROUP_DETAIL);
    RegisterTagItemType("Conflict group (Tagged)", CoVCLTags::CONFLICT_GROUP_TAGGED);

    RegisterTagItemType("RFL", CoVCLTags::RFL);

    RegisterTagItemType("CFL", CoVCLTags::CFL);
    RegisterTagItemType("CFL (Detail)", CoVCLTags::CFL_DETAILED);

    RegisterTagItemType("Approach Intention Code", CoVCLTags::APP_INTENTION);

    RegisterTagItemType("Vertical Speed", CoVCLTags::VZ);

    RegisterTagItemType("STCA Indicator", CoVCLTags::STCA);

    RegisterTagItemType("OCL Flag", CoVCLTags::OCL_FLAG);

    RegisterTagItemType("Assigned Speed", CoVCLTags::ASSIGNED_SPEED);

    RegisterTagItemFunction("Assign Conflict Group", CoVCLTags::FUNCTION_CONFLICT_POPUP);
    //RegisterTagItemFunction("Show OCL", CoVCLTags::FUNCTION_OCL_TP);

    RegisterTagItemFunction("Open ASP Popup", CoVCLTags::FUNCTION_OPEN_ASP);

    RegisterTagItemType("Stand", CoVCLTags::STAND);
    RegisterTagItemType("CPDLC Status", CoVCLTags::CPDLC_STATUS);
    RegisterTagItemType("CPDLC Message", CoVCLTags::CPDLC_MESSAGE);
    RegisterTagItemType("CPDLC Indicator", CoVCLTags::CPDLC_INDICATOR);

    RegisterTagItemFunction("CPDLC Menu", CoVCLTags::FUNCTION_CPDLC_MENU);
    RegisterTagItemFunction("CPDLC Action", CoVCLTags::FUNCTION_CPDLC_ACTION);
    RegisterTagItemFunction("CPDLC Free Text", CoVCLTags::FUNCTION_CPDLC_FREETEXT_EDIT);

    DisplayUserMessage("Message", "CoVCL PlugIn", string("Version " + string(MY_PLUGIN_VERSION) + " loaded.").c_str(), false, false, false, false, false);
}

CoVCLPlugIn::~CoVCLPlugIn()
{
    if (Cpdlc)
        Cpdlc->Stop();
    delete Stca;
    Stca = nullptr;
    GdiplusShutdown(gdiplusToken);
}

CRadarScreen* CoVCLPlugIn::OnRadarScreenCreated(const char* sDisplayName, bool NeedRadarContent, bool GeoReferenced, bool CanBeSaved, bool CanBeCreated)
{
    if (CanLoadRadarScreen)
        return new RadarScreen(this);
    else
        return NULL;
}

bool CoVCLPlugIn::OnCompileCommand(const char* sCommandLine)
{
    if (strcmp(sCommandLine, ".covcl reload") == 0) {
        LoadConfigFile();
        return true;
    }

    if (strcmp(sCommandLine, ".covcl reload-local") == 0 || strcmp(sCommandLine, ".covrl") == 0) {
        LoadConfigFile(false);
        return true;
    }

    if (strcmp(sCommandLine, ".covcl perf") == 0) {
        performanceMode = true;
        return true;
    }

     if (strcmp(sCommandLine, ".covcl debug") == 0) {
        Debug = !Debug;
        if (Debug) {
            DisplayUserMessage("CoVCL", "Debug", "Debug enabled", true, true, false, true, false);
        }
        else {
            DisplayUserMessage("CoVCL", "Debug", "Debug disabled", true, true, false, true, false);
        }
        return true;
    }

    vcl::CpdlcCommand cmd;
    if (vcl::ParseCpdlcCommand(sCommandLine, cmd)) {
        if (!Cpdlc) {
            DisplayUserMessage("CPDLC", "CoVCL", "CPDLC subsystem is not initialized.", true, true, false, true, false);
            return true;
        }
        switch (cmd.kind) {
        case vcl::CpdlcCommandKind::Key: {
            std::string err;
            if (!vcl::SaveLogonCode(DllPath + vcl::kLogonFileName, cmd.arg1, err)) {
                DisplayUserMessage("CPDLC", "CoVCL", ("Failed to save Hoppie logon code: " + err).c_str(), true, true, false, true, false);
                return true;
            }
            Cpdlc->SetLogonCode(cmd.arg1);
            DisplayUserMessage("CPDLC", "CoVCL", "Hoppie logon code saved.", true, true, false, true, false);
            return true;
        }
        case vcl::CpdlcCommandKind::Connect: {
            const vcl::Settings set = Cpdlc->GetSettings();
            std::string addr = cmd.arg1;
            std::string unitName = addr;
            if (addr.empty() && !set.station.empty()) {
                addr = set.station;
                unitName = set.station;
                const auto cfg = Cpdlc->GetCpdlcConfig();
                if (const vcl::Station* byAddr = cfg.ByAddress(addr))
                    unitName = byAddr->name;
            }
            if (addr.empty()) {
                CController me = ControllerMyself();
                if (!me.IsValid() || !me.IsController()) {
                    DisplayUserMessage("CPDLC", "CoVCL", "Connect as a controller first, or pass a station: .covcl cpdlc connect <STATION>", true, true, false, true, false);
                    return true;
                }
                vcl::Station st;
                if (Cpdlc->ResolveStation(me.GetPositionId(), me.GetCallsign(), st)) {
                    addr = st.address;
                    unitName = st.name;
                } else {
                    DisplayUserMessage("CPDLC", "CoVCL", ("No Hoppie station found for " + std::string(me.GetCallsign()) + ". Pass one explicitly: .covcl cpdlc connect <STATION>").c_str(), true, true, false, true, false);
                    return true;
                }
            }
            std::string err;
            if (!Cpdlc->Connect(addr, unitName, err)) {
                DisplayUserMessage("CPDLC", "CoVCL", ("Cannot connect to Hoppie: " + err).c_str(), true, true, false, true, false);
            } else {
                DisplayUserMessage("CPDLC", "CoVCL", ("Connecting to Hoppie as " + addr + "...").c_str(), true, true, false, true, false);
            }
            return true;
        }
        case vcl::CpdlcCommandKind::Disconnect:
            Cpdlc->Disconnect();
            DisplayUserMessage("CPDLC", "CoVCL", "Disconnected from Hoppie.", true, true, false, true, false);
            return true;
        case vcl::CpdlcCommandKind::Text:
            if (Cpdlc->ConnectionState() != vcl::ConnState::Connected) {
                DisplayUserMessage("CPDLC", "CoVCL", "Not connected to Hoppie. Use .covcl cpdlc connect first.", true, true, false, true, false);
                return true;
            }
            if (!Cpdlc->SendFreeText(cmd.arg1, cmd.arg2, "R")) {
                DisplayUserMessage("CPDLC", "CoVCL", "Failed to send CPDLC free text.", true, true, false, true, false);
            }
            return true;
        case vcl::CpdlcCommandKind::Window:
            ++CpdlcWindowToggleCounter;
            return true;
        case vcl::CpdlcCommandKind::Help:
        case vcl::CpdlcCommandKind::Invalid:
        default:
            DisplayUserMessage("CPDLC", "CoVCL", cmd.error.c_str(), true, true, false, true, false);
            return true;
        }
    }

    return false;
}

void CoVCLPlugIn::OnGetTagItem(CFlightPlan FlightPlan, CRadarTarget RadarTarget, int ItemCode, int TagData, char sItemString[16], int* pColorCode, COLORREF* pRGB, double* pFontSize)
{
    if (ItemCode == CoVCLTags::GS) {
        if (!RadarTarget.IsValid())
            return;

        int gs = roundUp(RadarTarget.GetPosition().GetReportedGS(), 10);
        string gs_s = padWithZeros(3, gs);
        strcpy_s(sItemString, 16, gs_s.substr(0, 2).c_str());
    }

    if (ItemCode == CoVCLTags::SCRATCHPAD_INDIC) {
        string txt = CoVCLCharacters::Pen;
        if (strlen(FlightPlan.GetControllerAssignedData().GetScratchPadString()) > 0)
            txt = FlightPlan.GetControllerAssignedData().GetScratchPadString();

        strcpy_s(sItemString, 16, txt.substr(0, 15).c_str());
    }

    if (ItemCode == CoVCLTags::CONFLICT_GROUP_DETAIL) {
        if (ConflictGroups.find(FlightPlan.GetCallsign()) != ConflictGroups.end()) {
            strcpy_s(sItemString, 16, ConflictGroups[FlightPlan.GetCallsign()].c_str());
            *pColorCode = TAG_COLOR_RGB_DEFINED;
            *pRGB = GetConflictGroupColor(this->CoVCLConfig, ConflictGroups[FlightPlan.GetCallsign()].c_str());
        }
        else {
            strcpy_s(sItemString, 16, CoVCLCharacters::Moon.c_str());
        }
    }

    if (ItemCode == CoVCLTags::CONFLICT_GROUP_TAGGED) {
        if (ConflictGroups.find(FlightPlan.GetCallsign()) != ConflictGroups.end()) {
            strcpy_s(sItemString, 16, ConflictGroups[FlightPlan.GetCallsign()].c_str());
            *pColorCode = TAG_COLOR_RGB_DEFINED;
            *pRGB = GetConflictGroupColor(this->CoVCLConfig, ConflictGroups[FlightPlan.GetCallsign()].c_str());
        }
        else {
            strcpy_s(sItemString, 16, "");
        }
    }

    if (ItemCode == CoVCLTags::DUMMY) {
        DetailedAircraft = RadarTarget.GetCallsign();

        strcpy_s(sItemString, 16, "");
    }


    if (ItemCode == CoVCLTags::ASSIGNED_SPEED) {
        string aspeed = "";
        if (FlightPlan.GetControllerAssignedData().GetAssignedMach() != 0) {
            aspeed = "m";

            aspeed += "." + to_string(FlightPlan.GetControllerAssignedData().GetAssignedMach());
            if (string(FlightPlan.GetControllerAssignedData().GetFlightStripAnnotation(CoVCLTags::ANNOTATION_SPEED_SIGN)) == string("+"))
                aspeed += "+";
            if (string(FlightPlan.GetControllerAssignedData().GetFlightStripAnnotation(CoVCLTags::ANNOTATION_SPEED_SIGN)) == string("-"))
                aspeed += "-";
        } else if (FlightPlan.GetControllerAssignedData().GetAssignedSpeed() != 0) {
            aspeed = "k";
            if (FlightPlan.GetControllerAssignedData().GetAssignedSpeed() % 10 == 1)
                aspeed += to_string((FlightPlan.GetControllerAssignedData().GetAssignedSpeed() - 1)/10) + "+";
            else if (FlightPlan.GetControllerAssignedData().GetAssignedSpeed() % 10 == 9)
                aspeed += to_string((FlightPlan.GetControllerAssignedData().GetAssignedSpeed() + 1)/10) + "-";
            else
                aspeed += to_string(FlightPlan.GetControllerAssignedData().GetAssignedSpeed()/10);
        }

        strcpy_s(sItemString, 16, aspeed.c_str());
    }

    if (ItemCode == CoVCLTags::DUMMY_TAGGED) {
        if (DetailedAircraft == RadarTarget.GetCallsign())
            DetailedAircraft = "";

        strcpy_s(sItemString, 16, "");
    }

    if (ItemCode == CoVCLTags::RFL) {
        string rfl = "RFL";
        if (FlightPlan.IsValid()) {
            if (FlightPlan.GetFinalAltitude() > 0) {
                rfl = padWithZeros(2, FlightPlan.GetFinalAltitude() / 1000);

                // VFRs can be cleared up to 500 feet interval so we have to display more
                if (FlightPlan.GetFlightPlanData().GetPlanType() == "V")
                    rfl = padWithZeros(3, FlightPlan.GetFinalAltitude() / 100);

                if (FlightPlan.GetFinalAltitude() <= GetTransitionAltitude())
                    rfl = "A" + rfl;
            }
        }

        strcpy_s(sItemString, 16, rfl.c_str());
    }

    if (ItemCode == CoVCLTags::CFL || ItemCode == CoVCLTags::CFL_DETAILED) {
        string cfl = "";
        if (ItemCode == CoVCLTags::CFL_DETAILED)
            cfl = "CFL";

        if (FlightPlan.IsValid()) {
            if (FlightPlan.GetClearedAltitude() > 0) {
                cfl = padWithZeros(2, FlightPlan.GetClearedAltitude() / 1000);

                // VFRs can be cleared up to 500 feet interval so we have to display more
                if (FlightPlan.GetFlightPlanData().GetPlanType() == "V")
                    cfl = padWithZeros(3, FlightPlan.GetClearedAltitude() / 100);

                if (FlightPlan.GetClearedAltitude() <= GetTransitionAltitude())
                    cfl = "A" + cfl;
            }

            if (FlightPlan.GetControllerAssignedData().GetClearedAltitude() == 1)
                cfl = CoVCLCharacters::ClearedAPPIndicator.c_str();;

            if (FlightPlan.GetControllerAssignedData().GetClearedAltitude() == 2)
                cfl = CoVCLCharacters::ClearedVisualIndicator.c_str();

            // If not detailed and reached alt, then nothing to show
            if (ItemCode == CoVCLTags::CFL && abs(RadarTarget.GetPosition().GetFlightLevel() - FlightPlan.GetClearedAltitude()) < 100)
                cfl = "";
        }

        strcpy_s(sItemString, 16, cfl.c_str());
    }

    if (ItemCode == CoVCLTags::VZ_INDICATOR) {
        if (!RadarTarget.IsValid())
            return;

        string tendency = "-";
        int delta_fl = RadarTarget.GetPosition().GetFlightLevel() -
            RadarTarget.GetPreviousPosition(RadarTarget.GetPosition()).GetFlightLevel();
        if (abs(delta_fl) >= 10)
            tendency = delta_fl < 0 ? "|" : "^";

        strcpy_s(sItemString, 16, tendency.c_str());
    }

    if (ItemCode == CoVCLTags::APP_INTENTION) {
        // Three types of codes:
        // 1. VFR
        // 2. Arrival (Assigned Runway with different colours)
        // 3. Departure (Abbreviated SID)
        
        if (FlightPlan.IsValid()) {

            if (FlightPlan.GetFlightPlanData().GetPlanType()[0] == 'V') {
                // We have a VFR flight
                *pColorCode = EuroScopePlugIn::TAG_COLOR_RGB_DEFINED;
                auto element_colour = toml::find<std::vector<int>>(CoVCLConfig, "colours", "intention_code_vfr");
                *pRGB = RGB(element_colour[0], element_colour[1], element_colour[2]);

                strcpy_s(sItemString, 16, "VFR");
            }
            else {

                // We have a departure
                if (FlightPlan.GetDistanceFromOrigin() <= 50) {
                    string abbr_sid = "";
                    if (strlen(FlightPlan.GetFlightPlanData().GetSidName()) > 0) {
                        abbr_sid = FlightPlan.GetFlightPlanData().GetSidName();
                        abbr_sid = abbr_sid.substr(0, 3);
                    }

                    *pColorCode = EuroScopePlugIn::TAG_COLOR_RGB_DEFINED;
                    auto element_colour = toml::find<std::vector<int>>(CoVCLConfig, "colours", "intention_code_departure");
                    *pRGB = RGB(element_colour[0], element_colour[1], element_colour[2]);

                    strcpy_s(sItemString, 16, abbr_sid.c_str());
                }
                else {
                    // We have an arrival
                    string arr_rwy = "";
                    if (strlen(FlightPlan.GetFlightPlanData().GetArrivalRwy()) > 0) {
                        arr_rwy = FlightPlan.GetFlightPlanData().GetArrivalRwy();
                        arr_rwy = arr_rwy.substr(0, 3);
                    }

                    *pColorCode = EuroScopePlugIn::TAG_COLOR_RGB_DEFINED;
                    auto element_colour = toml::find<std::vector<int>>(CoVCLConfig, "colours", "intention_code_arrival");
                    
                    // Per-airport arrival runway colours (VCL: VVTS and VVNB parallel runways), see [[arrival_runway_colour]] in config.toml
                    if (CoVCLConfig.contains("arrival_runway_colour")) {
                        for (const auto& rule : toml::find<toml::array>(CoVCLConfig, "arrival_runway_colour")) {
                            if (!startsWith(toml::find<string>(rule, "airport").c_str(), FlightPlan.GetFlightPlanData().GetDestination()))
                                continue;
                            bool match = false;
                            for (const auto& rwy : toml::find<vector<string>>(rule, "runways")) {
                                if (startsWith(rwy.c_str(), FlightPlan.GetFlightPlanData().GetArrivalRwy()))
                                    match = true;
                            }
                            if (match) {
                                element_colour = toml::find<std::vector<int>>(rule, "colour");
                                break;
                            }
                        }
                    }

                    *pRGB = RGB(element_colour[0], element_colour[1], element_colour[2]);

                    strcpy_s(sItemString, 16, arr_rwy.c_str());
                }
            }

        }

    }

    if (ItemCode == CoVCLTags::VZ) {
        if (!RadarTarget.IsValid())
            return;

        string VerticalRate = "00";
        CRadarTargetPositionData pos = RadarTarget.GetPosition();
        CRadarTargetPositionData oldpos = RadarTarget.GetPreviousPosition(pos);
        int mathVerticalRate = 0;
        if (pos.IsValid() && oldpos.IsValid()) {
            int deltaalt = pos.GetFlightLevel() - oldpos.GetFlightLevel();
            int deltaT = oldpos.GetReceivedTime() - pos.GetReceivedTime();

            if (deltaT > 0) {
                float vz = abs(deltaalt) * (60.0f / deltaT);
                mathVerticalRate = (int)vz;

                // If the rate is too much
                if ((int)abs(vz) >= 9999) {
                    VerticalRate = "++";
                    if (deltaalt < 0)
                        VerticalRate = "--";
                }
                else if (abs(vz) >= 100 && abs(deltaalt) >= 20) {
                    string rate = padWithZeros(2, (int)abs(vz / 100));
                    VerticalRate = "+" + rate;

                    if (deltaalt < 0)
                        VerticalRate = "-" + rate;
                }
            }
        }

        strcpy_s(sItemString, 16, VerticalRate.c_str());
    }
    
    if (ItemCode == CoVCLTags::COPXN_POINT_REDUCED) {
        if (!FlightPlan.IsValid())
            return;

        string copx = "";

        if (FlightPlan.GetTrackingControllerIsMe()) {
            if (strlen(FlightPlan.GetExitCoordinationPointName()) > 0) {
                copx = FlightPlan.GetExitCoordinationPointName();
                *pColorCode = GetCoordinationTagColour(FlightPlan.GetExitCoordinationNameState());
            }
        }
        else {
            if (strlen(FlightPlan.GetEntryCoordinationPointName()) > 0) {
                copx = FlightPlan.GetEntryCoordinationPointName();
                *pColorCode = GetCoordinationTagColour(FlightPlan.GetEntryCoordinationPointState());
            }
                
        }

        if (string(FlightPlan.GetControllerAssignedData().GetDirectToPointName()) == copx) {\
            // If direct to COPX has been given, no need to display it
            copx = "";
        }
        
        strcpy_s(sItemString, 16, copx.substr(0, 15).c_str());
    }

    if (ItemCode == CoVCLTags::COPXN_ALT_REDUCED || ItemCode == CoVCLTags::COPXN_ALT_FULL) {
        if (!FlightPlan.IsValid())
            return;

        string copx_alt = "";

        if (FlightPlan.GetTrackingControllerIsMe()) {
            if (FlightPlan.GetExitCoordinationAltitude() > 0) {
                copx_alt = string("x") + padWithZeros(2, FlightPlan.GetExitCoordinationAltitude() / 1000);
                *pColorCode = GetCoordinationTagColour(FlightPlan.GetExitCoordinationAltitudeState());
            }
        }
        else if (FlightPlan.GetEntryCoordinationAltitude() > 0) {
            copx_alt = string("e") + padWithZeros(2, FlightPlan.GetEntryCoordinationAltitude() / 1000);
            *pColorCode = GetCoordinationTagColour(FlightPlan.GetEntryCoordinationAltitudeState());
        }

        if (ItemCode == CoVCLTags::COPXN_ALT_FULL && copx_alt.size() == 0) {
            if (FlightPlan.GetTrackingControllerIsMe())
                copx_alt = "x...";
            else
                copx_alt = "e...";
        }


        strcpy_s(sItemString, 16, copx_alt.substr(0, 15).c_str());
    }

    if (ItemCode == CoVCLTags::STCA) {
        if (Stca->IsSTCA(RadarTarget.GetCallsign())) {

            *pColorCode = EuroScopePlugIn::TAG_COLOR_RGB_DEFINED;
            auto element_colour = toml::find<std::vector<int>>(CoVCLConfig, "colours", "sep_warning");
            if (Blink)
                element_colour = toml::find<std::vector<int>>(CoVCLConfig, "colours", "stca_warning");
            
            *pRGB = RGB(element_colour[0], element_colour[1], element_colour[2]);

            strcpy_s(sItemString, 16, "STCA");
        }
        else {
            strcpy_s(sItemString, 16, "");
        }
    }

    if (ItemCode == CoVCLTags::OCL_FLAG) {
        if (!FlightPlan.IsValid())
            return;
        string test = FlightPlan.GetFlightPlanData().GetRoute();
        const char* destination = FlightPlan.GetFlightPlanData().GetDestination();
        // if is OCL revelant
        if (StringContainsArray(test, Brest_Oceanic_Points)) {
            // Display OCL flag
            if (HasOCL(FlightPlan.GetCallsign())) {
                // Check if level change required

                int ocl_level = GetOCLLevel(FlightPlan.GetCallsign());

                int cfl = FlightPlan.GetControllerAssignedData().GetClearedAltitude();
                if (cfl == 0)
                    cfl = FlightPlan.GetControllerAssignedData().GetFinalAltitude();

                if (cfl != ocl_level && ocl_level != 0) {
                    *pColorCode = EuroScopePlugIn::TAG_COLOR_RGB_DEFINED;
                    auto element_colour = toml::find<std::vector<int>>(CoVCLConfig, "colours", "intention_code_departure");
                    *pRGB = RGB(element_colour[0], element_colour[1], element_colour[2]);

                    string item = "LCHG";
                    item += std::to_string(ocl_level / 1000);

                    strcpy_s(sItemString, 16, item.c_str());
                }
            }
            // If there is no OCL and exit of sector is within 45mins and the flight is headed to the Americas (ICAOs starting with KCPSTMN, and SPEM) we display an alert
            else if (startsWith("K", destination) || startsWith("C", destination) || 
            startsWith("P", destination) || startsWith("T", destination) || 
            startsWith("S", destination) || startsWith("M", destination) || 
            startsWith("N", destination) || startsWith("LFVP", destination) || startsWith("LFVM", destination)) {
                int minutes = 99;
                for (int i = FlightPlan.GetExtractedRoute().GetPointsCalculatedIndex(); i < FlightPlan.GetExtractedRoute().GetPointsNumber(); i++) {
                    if (StringContainsArray(FlightPlan.GetExtractedRoute().GetPointName(i), Brest_Oceanic_Points)) {
                        minutes = FlightPlan.GetExtractedRoute().GetPointDistanceInMinutes(i);
                        break;
                    }
                }

                if (minutes <= 30) {
                    *pColorCode = EuroScopePlugIn::TAG_COLOR_RGB_DEFINED;

                    auto element_colour = toml::find<std::vector<int>>(CoVCLConfig, "colours", "intention_code_departure");
                    if (minutes < 15)
                        element_colour = toml::find<std::vector<int>>(CoVCLConfig, "colours", "sep_warning");

                    *pRGB = RGB(element_colour[0], element_colour[1], element_colour[2]);
                    strcpy_s(sItemString, 16, "OCL");
                }
            }
        }
        else {
            strcpy_s(sItemString, 16, "");
        }
    }

    if (ItemCode == CoVCLTags::STAND) {
        if (!FlightPlan.IsValid())
            return;

        strcpy_s(sItemString, 16, "INOP");
    }

    if (ItemCode == CoVCLTags::CPDLC_STATUS || ItemCode == CoVCLTags::CPDLC_MESSAGE || ItemCode == CoVCLTags::CPDLC_INDICATOR) {
        if (!FlightPlan.IsValid() || !Cpdlc)
            return;
        vcl::Badge b;
        const long long now = static_cast<long long>(std::time(nullptr));
        if (!Cpdlc->GetBadge(FlightPlan.GetCallsign(), now, b)) {
            strcpy_s(sItemString, 16, "");
            return;
        }
        *pColorCode = EuroScopePlugIn::TAG_COLOR_RGB_DEFINED;
        *pRGB = (b.blink && Blink) ? RGB(255, 255, 255) : CpdlcToneColor(b.tone);
        if (ItemCode == CoVCLTags::CPDLC_STATUS) {
            strcpy_s(sItemString, 16, b.status.substr(0, 15).c_str());
        } else if (ItemCode == CoVCLTags::CPDLC_MESSAGE) {
            strcpy_s(sItemString, 16, b.message.substr(0, 15).c_str());
        } else {
            if (b.tone == vcl::Tone::Ended)
                strcpy_s(sItemString, 16, "");
            else
                strcpy_s(sItemString, 16, CoVCLCharacters::DatalinkIndicator.c_str());
        }
    }
}

void CoVCLPlugIn::OnTimer(int Counter)
{
    if (RawOCLData.valid() && RawOCLData.wait_for(std::chrono::milliseconds(0)) == std::future_status::ready) {
        string d = RawOCLData.get();

        try {
            SharedData::OCLData = nlohmann::json::parse(d);
        }
        catch (std::exception &exc) {

        }
    }

    
    Blink = !Blink;

    if (Cpdlc) {
        const long long now = static_cast<long long>(std::time(nullptr));
        const vcl::Settings set = Cpdlc->GetSettings();

        // Auto-connect if enabled in settings and logon code is present.
        if (set.autoConnect && Cpdlc->ConnectionState() == vcl::ConnState::Disconnected && Cpdlc->HasLogonCode() &&
            ControllerMyself().IsValid() && ControllerMyself().IsController()) {
            vcl::Station st;
            std::string addr = set.station;
            std::string unitName = addr;
            if (addr.empty() && Cpdlc->ResolveStation(ControllerMyself().GetPositionId(), ControllerMyself().GetCallsign(), st)) {
                addr = st.address;
                unitName = st.name;
            }
            if (!addr.empty()) {
                std::string ignoreErr;
                Cpdlc->Connect(addr, unitName, ignoreErr);
            }
        }

        // Feed live radar altitudes and tracking status into the CPDLC manager.
        std::vector<vcl::AircraftTrack> tracks;
        for (CRadarTarget rt = RadarTargetSelectFirst(); rt.IsValid(); rt = RadarTargetSelectNext(rt)) {
            vcl::AircraftTrack tr;
            tr.callsign = rt.GetCallsign();
            const CRadarTargetPositionData pos = rt.GetPosition();
            if (pos.IsValid()) {
                tr.hasAltitude = true;
                tr.pressureAltitudeFt = pos.GetPressureAltitude();
            }
            CFlightPlan fp = rt.GetCorrelatedFlightPlan();
            tr.trackedByMe = fp.IsValid() && fp.GetTrackingControllerIsMe();
            tracks.push_back(std::move(tr));
        }
        Cpdlc->Tick(now, tracks);

        // Apply WILCO'd clearances back to EuroScope flight plans.
        for (const auto& fx : Cpdlc->TakeEffects()) {
            CFlightPlan fp = FlightPlanSelect(fx.callsign.c_str());
            if (!fp.IsValid() || !fp.GetTrackingControllerIsMe())
                continue;
            CFlightPlanControllerAssignedData cad = fp.GetControllerAssignedData();
            switch (fx.kind) {
            case vcl::Kind::Level:
                if (set.setClearedLevel && fx.value > 0)
                    cad.SetClearedAltitude(fx.value);
                break;
            case vcl::Kind::Direct:
                if (set.setDirect && !fx.point.empty())
                    cad.SetDirectToPointName(fx.point.c_str());
                break;
            case vcl::Kind::Heading:
                if (set.setHeading && fx.value >= 1 && fx.value <= 360)
                    cad.SetAssignedHeading(fx.value);
                break;
            case vcl::Kind::Speed:
                if (set.setSpeed)
                    cad.SetAssignedSpeed(fx.value);
                break;
            case vcl::Kind::Mach:
                if (set.setSpeed && fx.value > 0)
                    cad.SetAssignedMach(fx.value);
                break;
            case vcl::Kind::Squawk:
                if (set.setSquawk && !fx.point.empty())
                    cad.SetSquawk(fx.point.c_str());
                break;
            default:
                break;
            }
        }

        // Show CPDLC notices in EuroScope chat.
        for (const auto& n : Cpdlc->TakeNotices()) {
            DisplayUserMessage("CPDLC", n.callsign.c_str(), n.text.c_str(), true, true,
                               n.attention && set.sound, n.attention, false);
        }
    }
    
    // STCA gets refreshed every 3 seconds
    if (Counter % 3 == 0 && !performanceMode)
        Stca->OnRefresh(this);

    // Every 30 seconds poll OCL data
    if (Counter % 30 == 0) {
        if (ControllerMyself().IsValid() && ControllerMyself().IsController()) {
            if (SharedData::OCLEnabled) {
                // Don't start a new OCL fetch if the previous one is still in-flight.
                if (RawOCLData.valid() &&
                    RawOCLData.wait_for(std::chrono::seconds(0)) != std::future_status::ready) {
                    DisplayUserMessage("Message", "CoVCL PlugIn", string("Skipping OCL data refresh, previous query still pending ").c_str(), false, false, false, false, false);
                    return;
                }
                RawOCLData = async(launch::async, &CoVCLPlugIn::LoadOCLData, this);
            }
        }
    }
}

void CoVCLPlugIn::OnFunctionCall(int FunctionId, const char* sItemString, POINT Pt, RECT Area)
{
    if (FunctionId == CoVCLTags::FUNCTION_CONFLICT_POPUP) {
        SetASELAircraft(FlightPlanSelect(sItemString));
        OpenPopupList(Area, "Conflict Group", 1);
        AddPopupListElement(CoVCLCharacters::Moon.c_str(), "", CoVCLTags::FUNCTION_HANDLE_CONFLICT_GROUP);
        AddPopupListElement(CoVCLCharacters::Star.c_str(), "", CoVCLTags::FUNCTION_HANDLE_CONFLICT_GROUP);
        AddPopupListElement(CoVCLCharacters::Losange.c_str(), "", CoVCLTags::FUNCTION_HANDLE_CONFLICT_GROUP);
        AddPopupListElement("Remove", "", CoVCLTags::FUNCTION_HANDLE_CONFLICT_GROUP, false, 2, false, true);
    }

    if (FunctionId == CoVCLTags::FUNCTION_HANDLE_CONFLICT_GROUP) {
        if (ConflictGroups.find(FlightPlanSelectASEL().GetCallsign()) != ConflictGroups.end() && strcmp(sItemString, "Remove") == 0)
            ConflictGroups.erase(FlightPlanSelectASEL().GetCallsign());
        else if (strcmp(sItemString, "Remove") != 0)
            ConflictGroups[FlightPlanSelectASEL().GetCallsign()] = sItemString;
    }

    if (FunctionId == CoVCLTags::FUNCTION_OCL_TP) {
        CFlightPlan fp = FlightPlanSelectASEL();
        auto t = fp.GetCallsign();
        if (!fp.IsValid())
            return;

        SharedData::OCL_Tooltip_timer = std::chrono::system_clock::now();

        if (HasOCL(fp.GetCallsign())) {
            SharedData::OCL_Tooltip_string = GetFullOCL(fp.GetCallsign());
            SharedData::OCL_Tooltip_pt = Pt;
        }
    }

    if (FunctionId == CoVCLTags::FUNCTION_CPDLC_MENU) {
        CFlightPlan fp = (sItemString && sItemString[0]) ? FlightPlanSelect(sItemString) : FlightPlanSelectASEL();
        if (!fp.IsValid())
            fp = FlightPlanSelectASEL();
        if (fp.IsValid()) {
            SetASELAircraft(fp);
            OpenCpdlcMenuForCallsign(fp.GetCallsign(), Pt, Area);
        }
        return;
    }

    if (FunctionId == CoVCLTags::FUNCTION_CPDLC_ACTION && Cpdlc && sItemString) {
        std::string cs = CpdlcPopupCallsign;
        if (cs.empty()) {
            CFlightPlan fp = FlightPlanSelectASEL();
            if (fp.IsValid())
                cs = fp.GetCallsign();
        }
        const std::string choice = sItemString;
        if (choice == "Toggle CPDLC Window") {
            ++CpdlcWindowToggleCounter;
            return;
        }
        if (cs.empty())
            return;

        if (choice == "Accept Logon") {
            Cpdlc->AcceptLogon(cs);
        } else if (choice == "Reject Logon") {
            Cpdlc->RejectLogon(cs);
        } else if (vcl::StartsWith(choice, "Accept: ")) {
            int alt = 0;
            CRadarTarget rt = RadarTargetSelect(cs.c_str());
            if (rt.IsValid() && rt.GetPosition().IsValid())
                alt = rt.GetPosition().GetPressureAltitude();
            Cpdlc->GrantPendingRequest(cs, alt);
        } else if (choice == "Standby") {
            Cpdlc->AnswerRequest(cs, "STANDBY");
        } else if (choice == "Unable") {
            Cpdlc->AnswerRequest(cs, "UNABLE");
        } else if (choice == "Unable Due Traffic") {
            Cpdlc->AnswerRequest(cs, "UNABLE DUE TRAFFIC");
        } else if (choice == "Transfer / Contact") {
            CFlightPlan fp = FlightPlanSelect(cs.c_str());
            if (fp.IsValid()) {
                const char* targetCs = fp.GetHandoffTargetControllerCallsign();
                if (!targetCs || !targetCs[0])
                    targetCs = fp.GetCoordinatedNextController();
                CController next = ControllerSelect(targetCs ? targetCs : "");
                if (next.IsValid() && next.GetPrimaryFrequency() > 100.0) {
                    vcl::Station st;
                    std::string nextSt;
                    std::string unit = next.GetCallsign();
                    if (Cpdlc->ResolveStation(next.GetPositionId(), next.GetCallsign(), st)) {
                        nextSt = st.address;
                        unit = st.name;
                    }
                    Cpdlc->StartTransfer(cs, nextSt, unit, FormatFrequency(next.GetPrimaryFrequency()));
                }
            }
        } else if (choice == "Monitor Next Freq") {
            CFlightPlan fp = FlightPlanSelect(cs.c_str());
            if (fp.IsValid()) {
                const char* targetCs = fp.GetHandoffTargetControllerCallsign();
                if (!targetCs || !targetCs[0])
                    targetCs = fp.GetCoordinatedNextController();
                CController next = ControllerSelect(targetCs ? targetCs : "");
                if (next.IsValid() && next.GetPrimaryFrequency() > 100.0) {
                    vcl::Station st;
                    std::string unit = next.GetCallsign();
                    if (Cpdlc->ResolveStation(next.GetPositionId(), next.GetCallsign(), st))
                        unit = st.name;
                    Cpdlc->Send(cs, vcl::MonitorUnit(unit, FormatFrequency(next.GetPrimaryFrequency())));
                }
            }
        } else if (choice == "Fly Present Heading") {
            Cpdlc->Send(cs, vcl::FlyPresentHeading());
        } else if (choice == "Resume Normal Speed") {
            Cpdlc->Send(cs, vcl::ResumeNormalSpeed());
        } else if (choice == "Squawk Assigned") {
            CFlightPlan fp = FlightPlanSelect(cs.c_str());
            if (fp.IsValid()) {
                const std::string sq = vcl::Trim(fp.GetControllerAssignedData().GetSquawk());
                if (!sq.empty())
                    Cpdlc->Send(cs, vcl::SquawkCode(sq));
            }
        } else if (choice == "Squawk Ident") {
            Cpdlc->Send(cs, vcl::SquawkIdent());
        } else if (choice == "Check Stuck Mic") {
            CController me = ControllerMyself();
            if (me.IsValid() && me.GetPrimaryFrequency() > 100.0)
                Cpdlc->Send(cs, vcl::CheckStuckMicrophone(FormatFrequency(me.GetPrimaryFrequency())));
        } else if (choice == "Free Text...") {
            OpenCpdlcFreeTextPopup(cs, Area);
        } else if (choice == "Logoff") {
            Cpdlc->SendLogoff(cs);
        }
        return;
    }

    if (FunctionId == CoVCLTags::FUNCTION_CPDLC_FREETEXT_EDIT && Cpdlc && sItemString) {
        if (!CpdlcEditGuard.Accept(CoVCLTags::FUNCTION_CPDLC_FREETEXT_EDIT))
            return;
        const std::string text = vcl::Trim(sItemString);
        if (!CpdlcPopupCallsign.empty() && !text.empty())
            Cpdlc->SendFreeText(CpdlcPopupCallsign, text, "R");
        return;
    }
}

void CoVCLPlugIn::OnFlightPlanControllerAssignedDataUpdate(CFlightPlan FlightPlan, int DataType)
{
    if (!Cpdlc || !FlightPlan.IsValid() || !FlightPlan.GetTrackingControllerIsMe())
        return;
    const std::string cs = FlightPlan.GetCallsign();
    const CFlightPlanControllerAssignedData cad = FlightPlan.GetControllerAssignedData();
    switch (DataType) {
    case EuroScopePlugIn::CTR_DATA_TYPE_TEMPORARY_ALTITUDE:
        Cpdlc->OnTagChange(cs, vcl::Kind::Level, cad.GetClearedAltitude(), "", true);
        break;
    case EuroScopePlugIn::CTR_DATA_TYPE_HEADING:
        Cpdlc->OnTagChange(cs, vcl::Kind::Heading, cad.GetAssignedHeading(), "", true);
        break;
    case EuroScopePlugIn::CTR_DATA_TYPE_SPEED:
        Cpdlc->OnTagChange(cs, vcl::Kind::Speed, cad.GetAssignedSpeed(), "", true);
        break;
    case EuroScopePlugIn::CTR_DATA_TYPE_MACH:
        Cpdlc->OnTagChange(cs, vcl::Kind::Mach, cad.GetAssignedMach(), "", true);
        break;
    case EuroScopePlugIn::CTR_DATA_TYPE_DIRECT_TO:
        Cpdlc->OnTagChange(cs, vcl::Kind::Direct, 0, cad.GetDirectToPointName(), true);
        break;
    default:
        break;
    }
}

void CoVCLPlugIn::OnFlightPlanFlightPlanDataUpdate(CFlightPlan FlightPlan)
{
    if (!Cpdlc || !FlightPlan.IsValid())
        return;
    const vcl::Settings set = Cpdlc->GetSettings();
    if (!set.autoTransfer)
        return;
    if (FlightPlan.GetState() == EuroScopePlugIn::FLIGHT_PLAN_STATE_TRANSFER_FROM_ME_INITIATED) {
        const char* targetCs = FlightPlan.GetHandoffTargetControllerCallsign();
        if (!targetCs || !targetCs[0])
            targetCs = FlightPlan.GetCoordinatedNextController();
        CController next = ControllerSelect(targetCs ? targetCs : "");
        if (next.IsValid() && next.GetPrimaryFrequency() > 100.0) {
            vcl::Station st;
            std::string nextStation;
            std::string unitName = next.GetCallsign();
            if (Cpdlc->ResolveStation(next.GetPositionId(), next.GetCallsign(), st)) {
                nextStation = st.address;
                unitName = st.name;
            }
            Cpdlc->StartTransfer(FlightPlan.GetCallsign(), nextStation, unitName,
                                 FormatFrequency(next.GetPrimaryFrequency()));
        }
    }
}

void CoVCLPlugIn::OnFlightPlanDisconnect(CFlightPlan FlightPlan)
{
    if (Cpdlc && FlightPlan.IsValid())
        Cpdlc->ForgetAircraft(FlightPlan.GetCallsign());
}

std::string CoVCLPlugIn::FormatFrequency(double freqMhz)
{
    char buf[16];
    std::snprintf(buf, sizeof buf, "%.3f", freqMhz);
    return buf;
}

void CoVCLPlugIn::OpenCpdlcMenuForCallsign(const std::string& callsign, POINT, RECT Area)
{
    if (!Cpdlc || callsign.empty())
        return;
    CpdlcPopupCallsign = vcl::Upper(callsign);
    OpenPopupList(Area, ("CPDLC " + CpdlcPopupCallsign).c_str(), 1);

    const vcl::AcState st = Cpdlc->GetAircraftState(CpdlcPopupCallsign);
    if (st == vcl::AcState::LogonRequested) {
        AddPopupListElement("Accept Logon", "", CoVCLTags::FUNCTION_CPDLC_ACTION);
        AddPopupListElement("Reject Logon", "", CoVCLTags::FUNCTION_CPDLC_ACTION);
    }

    std::string reqText;
    if (Cpdlc->GetPendingRequestText(CpdlcPopupCallsign, reqText)) {
        int alt = 0;
        CRadarTarget rt = RadarTargetSelect(CpdlcPopupCallsign.c_str());
        if (rt.IsValid() && rt.GetPosition().IsValid())
            alt = rt.GetPosition().GetPressureAltitude();
        const vcl::Settings set = Cpdlc->GetSettings();
        const vcl::Uplink g = vcl::Grant(vcl::ParseRequest(reqText), alt, set.transitionAltitudeFt);
        if (!g.text.empty()) {
            const std::string clean = vcl::Trim(vcl::ReplaceAll(g.text, "@", ""));
            AddPopupListElement(("Accept: " + clean).c_str(), "", CoVCLTags::FUNCTION_CPDLC_ACTION);
        }
        AddPopupListElement("Standby", "", CoVCLTags::FUNCTION_CPDLC_ACTION);
        AddPopupListElement("Unable", "", CoVCLTags::FUNCTION_CPDLC_ACTION);
        AddPopupListElement("Unable Due Traffic", "", CoVCLTags::FUNCTION_CPDLC_ACTION);
    }

    if (st == vcl::AcState::Connected) {
        CFlightPlan fp = FlightPlanSelect(CpdlcPopupCallsign.c_str());
        if (fp.IsValid()) {
            const char* targetCs = fp.GetHandoffTargetControllerCallsign();
            if (!targetCs || !targetCs[0])
                targetCs = fp.GetCoordinatedNextController();
            if (targetCs && targetCs[0] && ControllerSelect(targetCs).IsValid()) {
                AddPopupListElement("Transfer / Contact", "", CoVCLTags::FUNCTION_CPDLC_ACTION);
                AddPopupListElement("Monitor Next Freq", "", CoVCLTags::FUNCTION_CPDLC_ACTION);
            }
            if (fp.GetControllerAssignedData().GetSquawk()[0])
                AddPopupListElement("Squawk Assigned", "", CoVCLTags::FUNCTION_CPDLC_ACTION);
        }
        AddPopupListElement("Fly Present Heading", "", CoVCLTags::FUNCTION_CPDLC_ACTION);
        AddPopupListElement("Resume Normal Speed", "", CoVCLTags::FUNCTION_CPDLC_ACTION);
        AddPopupListElement("Squawk Ident", "", CoVCLTags::FUNCTION_CPDLC_ACTION);
        if (ControllerMyself().IsValid() && ControllerMyself().GetPrimaryFrequency() > 100.0)
            AddPopupListElement("Check Stuck Mic", "", CoVCLTags::FUNCTION_CPDLC_ACTION);
        AddPopupListElement("Free Text...", "", CoVCLTags::FUNCTION_CPDLC_ACTION);
        AddPopupListElement("Logoff", "", CoVCLTags::FUNCTION_CPDLC_ACTION);
    }

    AddPopupListElement("Toggle CPDLC Window", "", CoVCLTags::FUNCTION_CPDLC_ACTION);
}

void CoVCLPlugIn::ExecuteCpdlcWindowAction(const std::string& callsign, vcl::WindowButtonKind kind,
                                           const std::string& arg, RECT)
{
    if (!Cpdlc || callsign.empty())
        return;
    switch (kind) {
    case vcl::WindowButtonKind::AcceptLogon:
        Cpdlc->AcceptLogon(callsign);
        break;
    case vcl::WindowButtonKind::RejectLogon:
        Cpdlc->RejectLogon(callsign);
        break;
    case vcl::WindowButtonKind::AcceptRequest: {
        int alt = 0;
        CRadarTarget rt = RadarTargetSelect(callsign.c_str());
        if (rt.IsValid() && rt.GetPosition().IsValid())
            alt = rt.GetPosition().GetPressureAltitude();
        Cpdlc->GrantPendingRequest(callsign, alt);
        break;
    }
    case vcl::WindowButtonKind::AnswerRequest:
        Cpdlc->AnswerRequest(callsign, arg);
        break;
    default:
        break;
    }
}

void CoVCLPlugIn::OpenCpdlcFreeTextPopup(const std::string& callsign, RECT Area)
{
    if (!Cpdlc || callsign.empty())
        return;
    CpdlcPopupCallsign = vcl::Upper(callsign);
    CpdlcEditGuard.Opened(CoVCLTags::FUNCTION_CPDLC_FREETEXT_EDIT);
    OpenPopupEdit(Area, CoVCLTags::FUNCTION_CPDLC_FREETEXT_EDIT, "");
}

void CoVCLPlugIn::LoadCpdlcConfig()
{
    if (!Cpdlc)
        return;
    vcl::Settings set;
    vcl::CpdlcConfig cfg;
    std::string stationsFile;

    try {
        if (CoVCLConfig.is_table() && CoVCLConfig.contains("cpdlc")) {
            const auto& tbl = toml::find(CoVCLConfig, "cpdlc");
            if (tbl.contains("transition_altitude_ft"))
                set.transitionAltitudeFt = toml::find<int>(tbl, "transition_altitude_ft");
            if (tbl.contains("min_logon_level"))
                set.minLogonLevel = toml::find<int>(tbl, "min_logon_level");
            if (tbl.contains("logon_altitude_grace_seconds"))
                set.logonAltitudeGraceSeconds = toml::find<int>(tbl, "logon_altitude_grace_seconds");
            if (tbl.contains("auto_connect"))
                set.autoConnect = toml::find<bool>(tbl, "auto_connect");
            if (tbl.contains("auto_accept_logon"))
                set.autoAcceptLogon = toml::find<bool>(tbl, "auto_accept_logon");
            if (tbl.contains("auto_transfer"))
                set.autoTransfer = toml::find<bool>(tbl, "auto_transfer");
            if (tbl.contains("tag_uplink"))
                set.tagUplink = toml::find<bool>(tbl, "tag_uplink");
            if (tbl.contains("tag_uplink_delay"))
                set.tagUplinkDelay = toml::find<int>(tbl, "tag_uplink_delay");
            if (tbl.contains("poll_min"))
                set.pollMin = (std::max)(20, toml::find<int>(tbl, "poll_min"));
            if (tbl.contains("poll_max"))
                set.pollMax = (std::max)(set.pollMin, toml::find<int>(tbl, "poll_max"));
            if (tbl.contains("response_timeout"))
                set.responseTimeout = toml::find<int>(tbl, "response_timeout");
            if (tbl.contains("failed_logon_cooldown_seconds"))
                set.failedLogonCooldownSeconds = toml::find<int>(tbl, "failed_logon_cooldown_seconds");
            if (tbl.contains("message_window_rows"))
                set.messageWindowRows = (std::max)(1, (std::min)(50, toml::find<int>(tbl, "message_window_rows")));
            if (tbl.contains("default_station") && tbl.at("default_station").is_string())
                set.station = vcl::Upper(toml::find<std::string>(tbl, "default_station"));
            else if (tbl.contains("station") && tbl.at("station").is_string())
                set.station = vcl::Upper(toml::find<std::string>(tbl, "station"));
            if (tbl.contains("stations_file") && tbl.at("stations_file").is_string())
                stationsFile = toml::find<std::string>(tbl, "stations_file");
        }
    }
    catch (const std::exception&) {
    }

    // Load TopSkyCPDLC.txt if available beside the DLL or in sibling TopSky folder.
    std::vector<std::string> candidates;
    if (!stationsFile.empty())
        candidates.push_back(stationsFile);
    candidates.push_back(DllPath + "TopSkyCPDLC.txt");
    candidates.push_back(DllPath + "stations.txt");
    candidates.push_back(DllPath + "..\\TopSky\\TopSkyCPDLC.txt");

    for (const auto& path : candidates) {
        std::ifstream in(path, std::ios::binary);
        if (in.is_open()) {
            std::ostringstream ss;
            ss << in.rdbuf();
            vcl::ParseTopSkyCpdlc(ss.str(), cfg);
            if (!cfg.stations.empty())
                break;
        }
    }

    // Also append [[cpdlc.station]] entries from config.toml as fallback/supplement.
    try {
        if (CoVCLConfig.is_table() && CoVCLConfig.contains("cpdlc")) {
            const auto& tbl = toml::find(CoVCLConfig, "cpdlc");
            if (tbl.contains("station") && tbl.at("station").is_array()) {
                for (const auto& item : toml::find<toml::array>(tbl, "station")) {
                    if (item.contains("address") && item.contains("position")) {
                        const std::string addr = vcl::Upper(toml::find<std::string>(item, "address"));
                        const std::string name = item.contains("name") ? toml::find<std::string>(item, "name") : addr;
                        const std::string pos = vcl::Upper(toml::find<std::string>(item, "position"));
                        cfg.stations.push_back({addr, name, pos});
                    }
                }
            }
        }
    }
    catch (const std::exception&) {
    }

    Cpdlc->SetSettings(set);
    Cpdlc->SetCpdlcConfig(cfg);

    // Load personal Hoppie logon code from the local gitignored file beside CoVCL.dll (NEVER from config.toml).
    const std::string savedCode = vcl::LoadLogonCode(DllPath + vcl::kLogonFileName);
    if (!savedCode.empty())
        Cpdlc->SetLogonCode(savedCode);
}

void CoVCLPlugIn::LoadConfigFile(bool fromWeb)
{
    DisplayUserMessage("Message", "CoVCL PlugIn", "Reading config file...", false, false, false, false, false);

    try {
        if (fromWeb) {
            httplib::Client cli(CONFIG_ONLINE_URL_BASE);
            if (auto res = cli.Get(CONFIG_ONLINE_URL_PATH)) {
                if (res->status == 200) {
                    std::istringstream is(res->body, std::ios_base::binary | std::ios_base::in);

                    CoVCLConfig = toml::parse(is, "std::string");
                }
                else
                    fromWeb = false;
            }
            else 
                fromWeb = false;
                
            cli.stop();

            if (!fromWeb)
                DisplayUserMessage("Message", "CoVCL PlugIn", "Error loading web config, reverting to local file!", false, false, false, false, false);
                
        } 

        if (!fromWeb) {
            CoVCLConfig = toml::parse(DllPath + "CoVCL.toml");
        }
            
        CanLoadRadarScreen = true;
        LoadCpdlcConfig();
        DisplayUserMessage("Message", "CoVCL PlugIn", "Config file loaded!", false, false, false, false, false);
    }
    catch (const std::exception& exc) {
        CanLoadRadarScreen = false;
        LoadCpdlcConfig();
        DisplayUserMessage("Message", "CoVCL PlugIn", string("Error reading config file " + string(exc.what())).c_str(), false, false, false, false, false);
    }
}

string CoVCLPlugIn::LoadOCLData()
{
    try {
        httplib::Client cli("https://nattrak.vatsim.net");
        cli.set_connection_timeout(0, 500000);
		cli.set_read_timeout(0, 500000);
		cli.set_write_timeout(0, 500000);

        if (auto res = cli.Get("/api/plugins")) {
            if (res->status == 200) {
                cli.stop();
                return res->body;
            }
            else {
                cli.stop();
                DisplayUserMessage("Message", "CoVCL PlugIn", string("Error fetching OCL data, server returned HTTP code: " + to_string(res->status) + " body: " + res->body).c_str(), false, false, false, false, false);
                return "[]";
            }
        }

        cli.stop();
    }
    catch (const std::exception& exc) {
        DisplayUserMessage("Message", "CoVCL PlugIn", string("Error fetching OCL data: " + string(exc.what())).c_str(), false, false, false, false, false);
        return "[]";
    }

    return "[]";

    //return "[ { \"callsign\": \"BER1PE\", \"status\": \"CLEARED\", \"nat\": \"A\", \"fix\": \"MALOT\", \"level\": \"320\", \"mach\": \"0.89\", \"estimating_time\": \"1921\", \"clearance_issued\": \"2021-03-26 00:21:19\", \"extra_info\": \"CROSS MALOT NOT BEFORE 1925\" }, { \"callsign\":\"ADB3908\", \"status\":\"PENDING\", \"nat\":\"RR\", \"fix\":\"PORTI\", \"level\": \"350\", \"mach\": \"0.82\", \"estimating_time\":\"18:41\", \"clearance_issued\":null, \"extra_info\":null } ]";
}
