#pragma once
#include "EuroScopePlugIn.h"
#include "Constants.h"
#include <string>
#include <algorithm>
#include <thread>
#include <future>
#include <map>
#include <memory>
#include "STCA.h"
#include "nlohmann/json.hpp"
#include "cpdlc/CpdlcManager.h"
#include "cpdlc/MessageWindow.h"

#define MY_PLUGIN_NAME "CoVCL"
#define MY_PLUGIN_VERSION "@appveyor_build"
#define MY_PLUGIN_DEVELOPER "Pierre Ferran (CoFrance), adapted for VCLvACC"
#define MY_PLUGIN_COPYRIGHT "GPL v3"

using namespace EuroScopePlugIn;
using namespace Gdiplus;
using namespace std;

class CoVCLPlugIn :
    public CPlugIn
{
public:
    CoVCLPlugIn();
    ~CoVCLPlugIn();

    //---OnRadarScreenCreated------------------------------------------

    CRadarScreen* OnRadarScreenCreated(const char* sDisplayName, bool NeedRadarContent, bool GeoReferenced, bool CanBeSaved, bool CanBeCreated);

    //---OnCompileCommand-----------------------------------------------

    bool OnCompileCommand(const char* sCommandLine);

    void OnGetTagItem(CFlightPlan FlightPlan, CRadarTarget RadarTarget, int ItemCode, int TagData, char sItemString[16], int* pColorCode, COLORREF* pRGB, double* pFontSize);

    void OnTimer(int Counter);

    void OnFunctionCall(int FunctionId, const char* sItemString, POINT Pt, RECT Area);

    void OnFlightPlanControllerAssignedDataUpdate(CFlightPlan FlightPlan, int DataType);

    void OnFlightPlanFlightPlanDataUpdate(CFlightPlan FlightPlan);

    void OnFlightPlanDisconnect(CFlightPlan FlightPlan);

    toml::value CoVCLConfig;

    string DetailedAircraft;
    string DllPath;
    map<string, string> ConflictGroups;
    bool CanLoadRadarScreen = true;
    bool Blink = false;
    bool Debug = false;

    CSTCA *Stca = nullptr;
    std::unique_ptr<vcl::CpdlcManager> Cpdlc;
    vcl::EditPopupGuard CpdlcEditGuard;
    std::string CpdlcPopupCallsign;
    int CpdlcWindowToggleCounter = 0;

    void LoadConfigFile(bool fromWeb = true);
    void LoadCpdlcConfig();
    void OpenCpdlcMenuForCallsign(const std::string& callsign, POINT Pt, RECT Area);
    void ExecuteCpdlcWindowAction(const std::string& callsign, vcl::WindowButtonKind kind,
                                  const std::string& arg, RECT Area);
    void OpenCpdlcFreeTextPopup(const std::string& callsign, RECT Area);
    static std::string FormatFrequency(double freqMhz);

    string LoadOCLData();

    GdiplusStartupInput gdiplusStartupInput;
    ULONG_PTR gdiplusToken;

    std::future<string> RawOCLData;
    nlohmann::json OCLData;

    bool performanceMode = false;

    void Log(string s)
    {
        std::ofstream file;
        file.open("CoVCL_custom.log", std::ofstream::out | std::ofstream::app);
        file << s << endl;
        file.close();
    }

};

