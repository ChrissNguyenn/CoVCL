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
// RadarScreen renderer for CPDLC per-aircraft badges, pending downlink lines, and the draggable
// CPDLC message window.
#pragma once

#include "pch.h"
#include <algorithm>
#include <ctime>
#include <string>
#include <vector>

#include "Constants.h"
#include "CoVCLPlugIn.h"
#include "cpdlc/Badge.h"
#include "cpdlc/MessageWindow.h"
#include "cpdlc/Text.h"

inline COLORREF CpdlcToneColor(vcl::Tone tone)
{
    switch (tone) {
    case vcl::Tone::Request:  return RGB(114, 216, 250);
    case vcl::Tone::Standby:  return RGB(255, 196, 107);
    case vcl::Tone::Waiting:  return RGB(175, 185, 190);
    case vcl::Tone::Unable:   return RGB(255, 130, 50);
    case vcl::Tone::Error:    return RGB(255, 75, 75);
    case vcl::Tone::LoggedOn: return RGB(235, 240, 242);
    case vcl::Tone::Ended:    return RGB(130, 140, 145);
    default:                  return RGB(200, 200, 200);
    }
}

class CpdlcWindow {
public:
    static const int OBJ_CPDLC_BOX = 1401;
    static const int OBJ_CPDLC_DOWNLINK = 1402;
    static const int OBJ_CPDLC_WIN_TITLE = 1403;
    static const int OBJ_CPDLC_WIN_CLOSE = 1404;
    static const int OBJ_CPDLC_WIN_ROW = 1405;
    static const int OBJ_CPDLC_WIN_BTN = 1406;
    static const int OBJ_CPDLC_WIN_FREETEXT = 1407;

    bool Open = false;
    bool PosSet = false;
    int WindowX = 12;
    int WindowY = 48;

    ~CpdlcWindow()
    {
        if (font_) {
            DeleteObject(font_);
            font_ = nullptr;
        }
    }

    void DrawOverlays(HDC hDC, EuroScopePlugIn::CRadarScreen* radar, CoVCLPlugIn* plugin)
    {
        if (!plugin || !plugin->Cpdlc)
            return;
        const long long now = static_cast<long long>(std::time(nullptr));
        const auto boxes = plugin->Cpdlc->GetRadarBoxes(now);
        const auto downlinks = plugin->Cpdlc->GetRadarDownlinks();
        if (boxes.empty() && downlinks.empty())
            return;

        const vcl::Settings set = plugin->Cpdlc->GetSettings();
        EnsureFont(set.radarBoxFont, set.radarBoxFontSize);

        const HGDIOBJ oldFont = SelectObject(hDC, font_);
        const int oldMode = SetBkMode(hDC, TRANSPARENT);
        const COLORREF oldColor = GetTextColor(hDC);
        const RECT radarArea = radar->GetRadarArea();

        auto screenPos = [&](const std::string& callsign, POINT& pt) -> bool {
            EuroScopePlugIn::CRadarTarget rt = plugin->RadarTargetSelect(callsign.c_str());
            if (!rt.IsValid())
                rt = plugin->FlightPlanSelect(callsign.c_str()).GetCorrelatedRadarTarget();
            if (!rt.IsValid() || !rt.GetPosition().IsValid())
                return false;
            pt = radar->ConvertCoordFromPositionToPixel(rt.GetPosition().GetPosition());
            return pt.x >= radarArea.left && pt.x <= radarArea.right &&
                   pt.y >= radarArea.top && pt.y <= radarArea.bottom;
        };

        const COLORREF boxBg = RGB(41, 57, 59);
        for (const auto& item : boxes) {
            POINT pt {};
            if (!screenPos(item.callsign, pt))
                continue;
            const std::string& text = item.badge.status;
            SIZE sz {};
            GetTextExtentPoint32A(hDC, text.c_str(), static_cast<int>(text.size()), &sz);
            const int w = sz.cx + 6;
            const int h = sz.cy + 2;
            const int left = pt.x + set.radarBoxX - w / 2;
            const int top = pt.y + set.radarBoxY - h / 2;
            RECT r {left, top, left + w, top + h};
            const COLORREF tone = CpdlcToneColor(item.badge.tone);
            const bool filled = item.badge.blink && plugin->Blink;
            FillSolid(hDC, r, filled ? tone : boxBg);
            FrameSolid(hDC, r, tone);
            SetTextColor(hDC, filled ? boxBg : tone);
            DrawTextA(hDC, text.c_str(), -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
            const std::string tip = item.callsign + " CPDLC: " + item.badge.message;
            radar->AddScreenObject(OBJ_CPDLC_BOX, item.callsign.c_str(), r, false, tip.c_str());
        }

        if (!downlinks.empty()) {
            SetTextColor(hDC, CpdlcToneColor(vcl::Tone::Request));
            for (const auto& item : downlinks) {
                POINT pt {};
                if (!screenPos(item.callsign, pt))
                    continue;
                const std::string& text = item.downlink.text;
                SIZE sz {};
                GetTextExtentPoint32A(hDC, text.c_str(), static_cast<int>(text.size()), &sz);
                const int left = pt.x + set.downlinkX;
                const int top = pt.y + set.downlinkY;
                RECT r {left, top, left + sz.cx, top + sz.cy};
                DrawTextA(hDC, text.c_str(), -1, &r, DT_LEFT | DT_TOP | DT_SINGLELINE | DT_NOPREFIX);
                const std::string tip = item.callsign + ": " + item.downlink.fullText;
                radar->AddScreenObject(OBJ_CPDLC_DOWNLINK, item.callsign.c_str(), r, false, tip.c_str());
            }
        }

        SetTextColor(hDC, oldColor);
        SetBkMode(hDC, oldMode);
        SelectObject(hDC, oldFont);
    }

    void DrawWindow(HDC hDC, EuroScopePlugIn::CRadarScreen* radar, CoVCLPlugIn* plugin)
    {
        if (!Open || !plugin || !plugin->Cpdlc)
            return;

        const vcl::Settings set = plugin->Cpdlc->GetSettings();
        EnsureFont(set.radarBoxFont, set.radarBoxFontSize);

        const HGDIOBJ oldFont = SelectObject(hDC, font_);
        const int oldMode = SetBkMode(hDC, TRANSPARENT);
        const COLORREF oldColor = GetTextColor(hDC);
        const RECT radarArea = radar->GetRadarArea();

        rows_ = plugin->Cpdlc->GetWindowRows();
        const vcl::MessageRow* selected = nullptr;
        if (hasSelection_) {
            for (const auto& r : rows_) {
                if (r.seq == selectedSeq_ && r.callsign == selectedCallsign_) {
                    selected = &r;
                    break;
                }
            }
            if (!selected) {
                hasSelection_ = false;
                selectedCallsign_.clear();
                selectedSeq_ = 0;
            }
        }

        buttons_.clear();
        if (selected) {
            int curAlt = 0;
            EuroScopePlugIn::CRadarTarget rt = plugin->RadarTargetSelect(selected->callsign.c_str());
            if (rt.IsValid() && rt.GetPosition().IsValid())
                curAlt = rt.GetPosition().GetPressureAltitude();
            buttons_ = plugin->Cpdlc->GetWindowButtons(*selected, curAlt);
        }

        TEXTMETRICA tm {};
        GetTextMetricsA(hDC, &tm);
        const int textH = tm.tmHeight > 0 ? tm.tmHeight : 11;
        const int pad = 6;
        const int rowH = textH + 6;
        const int titleH = rowH + 4;
        const int hdrH = rowH;
        const int btnH = rowH + 2;
        const int btnGap = 5;
        const int colGap = 8;

        const int triH = (std::max)(5, (textH * 3 + 2) / 5);
        const int colTimeW = (std::max)(32, TextWidthA(hDC, "0000")) + colGap;
        const int colCsW = (std::max)(60, TextWidthA(hDC, "WXXXXXXX")) + colGap;
        const int colDirW = (std::max)(14, triH + 6) + colGap;
        const int colStatusW = (std::max)(64, TextWidthA(hDC, "NO ANSWER")) + 4;
        const int colMsgW = (std::max)(190, TextWidthA(hDC, "REQUEST CLIMB TO FL370 (tag)"));
        const int winW = pad + colTimeW + colCsW + colDirW + colMsgW + colStatusW + pad;
        const int innerW = winW - 2 * pad;

        struct BtnLayout { int x, y, w, h; };
        std::vector<BtnLayout> btnPos;
        int btnBlockH = 0;
        if (!buttons_.empty()) {
            int bx = 0, by = 0;
            for (const auto& b : buttons_) {
                const int bw = (std::min)(innerW, TextWidthA(hDC, b.label) + 14);
                if (bx > 0 && bx + bw > innerW) {
                    bx = 0;
                    by += btnH + btnGap;
                }
                btnPos.push_back({bx, by, bw, btnH});
                bx += bw + btnGap;
            }
            btnBlockH = by + btnH;
        }

        const int numDisplayRows = rows_.empty() ? 1 : static_cast<int>(rows_.size());
        int footerH = 0;
        if (selected) {
            footerH = 1 + pad + rowH;
            if (btnBlockH > 0)
                footerH += 4 + btnBlockH;
            footerH += 5 + btnH + pad;
        }
        const int winH = titleH + hdrH + 1 + numDisplayRows * rowH + footerH + 2;

        if (!PosSet) {
            WindowX = radarArea.left + 12;
            WindowY = radarArea.top + 48;
        }
        const int maxX = radarArea.right - 80 > radarArea.left ? radarArea.right - 80 : radarArea.left;
        const int maxY = radarArea.bottom - titleH > radarArea.top ? radarArea.bottom - titleH : radarArea.top;
        const int wx = (std::max)(static_cast<int>(radarArea.left), (std::min)(WindowX, maxX));
        const int wy = (std::max)(static_cast<int>(radarArea.top), (std::min)(WindowY, maxY));

        const COLORREF winBg = RGB(41, 57, 59);
        const COLORREF winFrame = RGB(90, 100, 102);
        const COLORREF winTitleBg = RGB(40, 40, 40);
        const COLORREF winHeaderText = RGB(165, 180, 182);
        const COLORREF winRowReqBg = RGB(35, 67, 88);
        const COLORREF winRowSelBg = RGB(55, 76, 82);
        const COLORREF winRowReqSelBg = RGB(42, 82, 108);
        const COLORREF winBtnBg = RGB(52, 70, 73);
        const COLORREF winInputBg = RGB(32, 45, 47);
        const COLORREF winWhite = RGB(255, 255, 255);

        const RECT winRect {wx, wy, wx + winW, wy + winH};
        FillSolid(hDC, winRect, winBg);

        const RECT titleRect {wx + 1, wy + 1, wx + winW - 1, wy + titleH};
        FillSolid(hDC, titleRect, winTitleBg);
        const int closeW = titleH;
        const RECT closeRect {wx + winW - 1 - closeW, wy + 1, wx + winW - 1, wy + titleH};
        const RECT titleDragRect {wx, wy, closeRect.left - 1, wy + titleH};
        RECT titleTextRect {wx + pad, wy + 1, closeRect.left - 4, wy + titleH};
        SetTextColor(hDC, winWhite);
        const std::string title = plugin->Cpdlc->GetWindowTitle();
        DrawTextA(hDC, title.c_str(), -1, &titleTextRect,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
        RECT closeTextRect = closeRect;
        DrawTextA(hDC, "X", -1, &closeTextRect, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        radar->AddScreenObject(OBJ_CPDLC_WIN_TITLE, "TITLE", titleDragRect, true, "Drag to move CPDLC window");
        radar->AddScreenObject(OBJ_CPDLC_WIN_CLOSE, "CLOSE", closeRect, false, "Close CPDLC window");

        auto drawCell = [&](int x, int w, int cy, int h, const std::string& s, UINT align) {
            RECT r {x, cy, x + w, cy + h};
            DrawTextA(hDC, s.c_str(), -1, &r, align | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
        };

        int y = wy + titleH;
        const int xTime = wx + pad;
        const int xCs = xTime + colTimeW;
        const int xDir = xCs + colCsW;
        const int xMsg = xDir + colDirW;
        const int xStatus = xMsg + colMsgW;
        SetTextColor(hDC, winHeaderText);
        drawCell(xTime, colTimeW - colGap, y, hdrH, "TIME", DT_LEFT);
        drawCell(xCs, colCsW - colGap, y, hdrH, "CALLSIGN", DT_LEFT);
        drawCell(xMsg, colMsgW - colGap, y, hdrH, "MESSAGE", DT_LEFT);
        drawCell(xStatus, colStatusW, y, hdrH, "STATUS", DT_LEFT);
        y += hdrH;
        FillSolid(hDC, {wx + 1, y, wx + winW - 1, y + 1}, winFrame);
        y += 1;

        if (rows_.empty()) {
            SetTextColor(hDC, winHeaderText);
            drawCell(wx + pad, innerW, y, rowH, "No CPDLC messages", DT_LEFT);
            y += rowH;
        } else {
            for (size_t i = 0; i < rows_.size(); ++i) {
                const vcl::MessageRow& r = rows_[i];
                const RECT rowRect {wx + 1, y, wx + winW - 1, y + rowH};
                const bool isSel = selected && r.seq == selected->seq && r.callsign == selected->callsign;
                const bool isReq = r.tone == vcl::Tone::Request;
                if (isSel)
                    FillSolid(hDC, rowRect, isReq ? winRowReqSelBg : winRowSelBg);
                else if (isReq)
                    FillSolid(hDC, rowRect, winRowReqBg);

                const COLORREF rowColor = CpdlcToneColor(r.tone);
                SetTextColor(hDC, rowColor);
                drawCell(xTime, colTimeW - colGap, y, rowH, r.time, DT_LEFT);
                drawCell(xCs, colCsW - colGap, y, rowH, r.callsign, DT_LEFT);
                DrawDirectionTriangle(hDC, xDir + (colDirW - colGap) / 2, y + rowH / 2, triH, r.uplink, rowColor);
                drawCell(xMsg, colMsgW - colGap, y, rowH, r.text, DT_LEFT);
                drawCell(xStatus, colStatusW, y, rowH, r.status, DT_LEFT);

                if (isSel)
                    FrameSolid(hDC, rowRect, winHeaderText);

                const std::string id = std::to_string(i);
                const std::string tip = r.callsign + (r.uplink ? " >> " : " << ") + r.fullText;
                radar->AddScreenObject(OBJ_CPDLC_WIN_ROW, id.c_str(), rowRect, false, tip.c_str());
                y += rowH;
            }
        }

        if (selected) {
            FillSolid(hDC, {wx + 1, y, wx + winW - 1, y + 1}, winFrame);
            y += 1 + pad;

            const std::string selLine = "SELECTED: " + selected->callsign + " - " +
                                        (selected->fromTag ? selected->fullText + " (tag)" : selected->fullText);
            SetTextColor(hDC, winWhite);
            drawCell(wx + pad, innerW, y, rowH, selLine, DT_LEFT);
            y += rowH;

            if (!buttons_.empty()) {
                y += 4;
                for (size_t i = 0; i < buttons_.size(); ++i) {
                    const BtnLayout& bl = btnPos[i];
                    const RECT br {wx + pad + bl.x, y + bl.y, wx + pad + bl.x + bl.w, y + bl.y + bl.h};
                    FillSolid(hDC, br, winBtnBg);
                    FrameSolid(hDC, br, winFrame);
                    SetTextColor(hDC, winWhite);
                    RECT tr = br;
                    DrawTextA(hDC, buttons_[i].label.c_str(), -1, &tr,
                              DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
                    const std::string id = std::to_string(i);
                    radar->AddScreenObject(OBJ_CPDLC_WIN_BTN, id.c_str(), br, false, buttons_[i].label.c_str());
                }
                y += btnBlockH;
            }

            y += 5;
            const RECT ftRect {wx + pad, y, wx + winW - pad, y + btnH};
            FillSolid(hDC, ftRect, winInputBg);
            FrameSolid(hDC, ftRect, winFrame);
            SetTextColor(hDC, winHeaderText);
            RECT ftText {ftRect.left + 6, ftRect.top, ftRect.right - 6, ftRect.bottom};
            const std::string ftLabel = "Free text to " + selected->callsign + "...";
            DrawTextA(hDC, ftLabel.c_str(), -1, &ftText,
                      DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
            radar->AddScreenObject(OBJ_CPDLC_WIN_FREETEXT, selected->callsign.c_str(), ftRect, false,
                                   ("Send free text to " + selected->callsign).c_str());
        }

        FrameSolid(hDC, winRect, winFrame);

        SetTextColor(hDC, oldColor);
        SetBkMode(hDC, oldMode);
        SelectObject(hDC, oldFont);
    }

    bool HandleMove(int ObjectType, RECT Area, const RECT& radarArea)
    {
        if (ObjectType != OBJ_CPDLC_WIN_TITLE)
            return false;
        const int maxX = radarArea.right - 80 > radarArea.left ? radarArea.right - 80 : radarArea.left;
        const int maxY = radarArea.bottom - 24 > radarArea.top ? radarArea.bottom - 24 : radarArea.top;
        WindowX = (std::max)(static_cast<int>(radarArea.left), (std::min)(static_cast<int>(Area.left), maxX));
        WindowY = (std::max)(static_cast<int>(radarArea.top), (std::min)(static_cast<int>(Area.top), maxY));
        PosSet = true;
        return true;
    }

    bool HandleClick(int ObjectType, const char* sObjectId, POINT Pt, RECT Area, int Button,
                     CoVCLPlugIn* plugin)
    {
        if (!plugin || !plugin->Cpdlc || !sObjectId)
            return false;

        if (ObjectType == OBJ_CPDLC_BOX || ObjectType == OBJ_CPDLC_DOWNLINK) {
            if (Button == EuroScopePlugIn::BUTTON_MIDDLE)
                return true;
            EuroScopePlugIn::CFlightPlan fp = plugin->FlightPlanSelect(sObjectId);
            if (fp.IsValid())
                plugin->SetASELAircraft(fp);
            plugin->OpenCpdlcMenuForCallsign(sObjectId, Pt, Area);
            return true;
        }

        if (ObjectType == OBJ_CPDLC_WIN_CLOSE) {
            if (Button == EuroScopePlugIn::BUTTON_LEFT)
                Open = false;
            return true;
        }

        if (ObjectType == OBJ_CPDLC_WIN_ROW) {
            if (Button != EuroScopePlugIn::BUTTON_LEFT)
                return true;
            int idx = -1;
            if (!vcl::ToInt(sObjectId, idx) || idx < 0 || static_cast<size_t>(idx) >= rows_.size())
                return true;
            const vcl::MessageRow& r = rows_[static_cast<size_t>(idx)];
            hasSelection_ = true;
            selectedCallsign_ = r.callsign;
            selectedSeq_ = r.seq;
            EuroScopePlugIn::CFlightPlan fp = plugin->FlightPlanSelect(r.callsign.c_str());
            if (fp.IsValid())
                plugin->SetASELAircraft(fp);
            return true;
        }

        if (ObjectType == OBJ_CPDLC_WIN_BTN) {
            if (Button != EuroScopePlugIn::BUTTON_LEFT)
                return true;
            int idx = -1;
            if (!hasSelection_ || !vcl::ToInt(sObjectId, idx) || idx < 0 ||
                static_cast<size_t>(idx) >= buttons_.size())
                return true;
            const vcl::WindowButton& btn = buttons_[static_cast<size_t>(idx)];
            plugin->ExecuteCpdlcWindowAction(selectedCallsign_, btn.kind, btn.arg, Area);
            return true;
        }

        if (ObjectType == OBJ_CPDLC_WIN_FREETEXT) {
            if (Button != EuroScopePlugIn::BUTTON_LEFT)
                return true;
            plugin->OpenCpdlcFreeTextPopup(sObjectId, Area);
            return true;
        }

        return false;
    }

private:
    void EnsureFont(const std::string& name, int size)
    {
        if (font_ && fontName_ == name && fontSize_ == size)
            return;
        if (font_) {
            DeleteObject(font_);
            font_ = nullptr;
        }
        fontName_ = name.empty() ? "Arial" : name;
        fontSize_ = size > 0 ? size : 11;
        font_ = CreateFontA(-fontSize_, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                            CLEARTYPE_QUALITY, VARIABLE_PITCH | FF_SWISS, fontName_.c_str());
    }

    static int TextWidthA(HDC hDC, const std::string& s)
    {
        SIZE sz {};
        if (!s.empty())
            GetTextExtentPoint32A(hDC, s.c_str(), static_cast<int>(s.size()), &sz);
        return sz.cx;
    }

    static void FillSolid(HDC hDC, const RECT& r, COLORREF c)
    {
        const HBRUSH b = CreateSolidBrush(c);
        FillRect(hDC, &r, b);
        DeleteObject(b);
    }

    static void FrameSolid(HDC hDC, const RECT& r, COLORREF c)
    {
        const HBRUSH b = CreateSolidBrush(c);
        FrameRect(hDC, &r, b);
        DeleteObject(b);
    }

    static void DrawDirectionTriangle(HDC hDC, int cx, int cy, int size, bool up, COLORREF c)
    {
        const int h = (std::max)(5, size);
        const int halfW = (std::max)(3, (h + 1) / 2);
        const int top = cy - h / 2;
        const int bot = top + h - 1;
        POINT pts[3];
        if (up) {
            pts[0] = {cx, top};
            pts[1] = {cx - halfW, bot};
            pts[2] = {cx + halfW, bot};
        } else {
            pts[0] = {cx - halfW, top};
            pts[1] = {cx + halfW, top};
            pts[2] = {cx, bot};
        }
        const HPEN pen = CreatePen(PS_SOLID, 1, c);
        const HBRUSH brush = CreateSolidBrush(c);
        const HGDIOBJ oldPen = SelectObject(hDC, pen);
        const HGDIOBJ oldBrush = SelectObject(hDC, brush);
        Polygon(hDC, pts, 3);
        SelectObject(hDC, oldBrush);
        SelectObject(hDC, oldPen);
        DeleteObject(brush);
        DeleteObject(pen);
    }

    HFONT font_ = nullptr;
    std::string fontName_;
    int fontSize_ = 0;

    std::vector<vcl::MessageRow> rows_;
    std::vector<vcl::WindowButton> buttons_;
    bool hasSelection_ = false;
    std::string selectedCallsign_;
    long long selectedSeq_ = 0;
};
