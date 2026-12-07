#define _CRT_SECURE_NO_WARNINGS
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <windowsx.h>
#include <commdlg.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "db_and_ipc.h"

static_assert(sizeof(void*) == 4, "statsEdps.exe MUST be compiled as 32-bit x86 (Win32) to match statsEdps.asi Shared Memory layout!");

// ============================================================================
// UI Geometry & Palette (matches our dark theme, 860 x 948 client area)
// ============================================================================
static constexpr int WIN_W   = 860;
static constexpr int WIN_H   = 948;
static constexpr float MPH_TO_KMH = 1.609344f;

namespace Col {
    static constexpr COLORREF BG          = RGB(30, 30, 30);
    static constexpr COLORREF PANEL_BG    = RGB(34, 34, 34);
    static constexpr COLORREF TAB_STRIP   = RGB(24, 24, 24);
    static constexpr COLORREF TAB_INACT   = RGB(28, 28, 28);
    static constexpr COLORREF HEADER_BG   = RGB(46, 46, 46);
    static constexpr COLORREF ROW_A       = RGB(34, 34, 34);
    static constexpr COLORREF ROW_B       = RGB(40, 40, 40);
    static constexpr COLORREF ROW_SEL     = RGB(44, 58, 74);
    static constexpr COLORREF GAP_BG      = RGB(22, 22, 22);
    static constexpr COLORREF GRID        = RGB(62, 62, 62);
    static constexpr COLORREF BORDER      = RGB(76, 76, 76);
    static constexpr COLORREF TEXT        = RGB(240, 240, 240);
    static constexpr COLORREF SYM         = RGB(215, 225, 240);
    static constexpr COLORREF NUM         = RGB(135, 215, 255);
    static constexpr COLORREF DIM         = RGB(155, 160, 170);
    static constexpr COLORREF TITLE       = RGB(230, 230, 230);
    static constexpr COLORREF BTN_BG      = RGB(50, 54, 60);
    static constexpr COLORREF BTN_HOVER   = RGB(64, 70, 78);
    static constexpr COLORREF TRACK_BLOCK = RGB(14, 14, 14);
    static constexpr COLORREF TRACK_AVAIL = RGB(72, 76, 84);
    static constexpr COLORREF TRACK_TICK  = RGB(38, 41, 46);
    static constexpr COLORREF TRACK_EDGE  = RGB(210, 216, 224);
    static constexpr COLORREF TRACK_ZERO  = RGB(185, 192, 204);
    static constexpr COLORREF CAP_BG      = RGB(58, 60, 64);
    static constexpr COLORREF CAP_ARROW   = RGB(225, 228, 232);
    static constexpr COLORREF LOCK_TRACK  = RGB(64, 66, 62);
    static constexpr COLORREF LOCK_CAP    = RGB(48, 50, 48);
    static constexpr COLORREF LOCK_ARROW  = RGB(118, 120, 114);
    static constexpr COLORREF LOCK_TEXT   = RGB(132, 134, 130);
    static constexpr COLORREF LOCK_THUMB  = RGB(172, 175, 178);
    static constexpr COLORREF SLIDER_POS  = RGB(75, 220, 115);
    static constexpr COLORREF SLIDER_NEG  = RGB(240, 95, 95);
    static constexpr COLORREF SLIDER_ACC  = RGB(245, 200, 65);
    static constexpr COLORREF SCULPT_VAL  = RGB(255, 220, 120);
}

struct HitRect {
    int id = 0;
    RECT rc{};
};

struct SliderHit {
    int sliderIdx = -1;
    uint32_t hash = 0;
    int capL1 = 0, capL2 = 0, tx1 = 0, tx2 = 0, capR1 = 0, capR2 = 0, y1 = 0, y2 = 0;
};

struct SculptZoneHit {
    int slotIdx = 0; // 0..13
    int zoneIdx = 0; // 0..9
    RECT rc{};
};

enum BtnId {
    BTN_MODE_TOGGLE = 1,
    BTN_TEMP_SNAP,
    BTN_TOPMOST,
    BTN_KMH,
    BTN_BP_RESCAN,
    BTN_BP_PREV,
    BTN_BP_NEXT,
    BTN_BP_AUTO,
    BTN_TAB_1,
    BTN_TAB_2,
    BTN_TAB_3,
    BTN_TAB_4,
    BTN_PART_PREV,
    BTN_PART_INSTALL,
    BTN_PART_NEXT,
    BTN_SAME_UP,
    BTN_SAME_DN,
    BTN_DIFF_UP,
    BTN_DIFF_DN,
    BTN_RESET_SLIDERS,
    // Tab 1: Presets & Revert + Autosculpt slot pills
    BTN_PRESET_COPY,
    BTN_PRESET_PASTE,
    BTN_PRESET_SAVE,
    BTN_PRESET_LOAD,
    BTN_SLIDERS_REVERT,
    BTN_SCULPT_TAB_0, // Обвес
    BTN_SCULPT_TAB_1, // Пер. бамп
    BTN_SCULPT_TAB_2, // Зад. бамп
    BTN_SCULPT_TAB_3, // Пороги
    BTN_SCULPT_TAB_4, // Капот
    BTN_SCULPT_TAB_5, // Спойлер
    // Tab 2: Sub-modes & part list scroll
    BTN_T2_MODE_MATCHES,
    BTN_T2_MODE_INSTALL,
    BTN_INST_LIST_UP,
    BTN_INST_LIST_DN,
    BTN_GARAGE_PREV,
    BTN_GARAGE_NEXT,
    BTN_GARAGE_AUTO,
    BTN_PREVIEW_CLEAR,
    BTN_SPLINE_PREV,
    BTN_SPLINE_NEXT,
    BTN_SPLINE_DIR,
    BTN_SPLINE_LAPS_DEC,
    BTN_SPLINE_LAPS_EDIT,
    BTN_SPLINE_LAPS_INC,
    BTN_SPLINE_TA_TOGGLE,
};

struct ModeMeta {
    const char* key;
    const char* name;
    const char* vSym;
    int vIdx; // 0-based index into curVals[21]
};

static ModeMeta GetModeMeta(uint32_t raw) {
    switch (raw) {
        case 0: return { "0", "ГРИП",     "V_grip",  7  };
        case 1: return { "1", "ДРИФТ",    "V_drift", 8  };
        case 2: return { "2", "ДРЭГ",     "V_drag",  9  };
        case 3: return { "3", "СКОРОСТЬ", "V_speed", 10 };
        default: return { "0", "РЕЖИМ",   "V",       7  };
    }
}

struct ParamRowDef {
    int valIdx; // -1 = dynamic mode rating, >=0 = index into curVals[21]
    const char* symMph;
    const char* titleMph;
    const char* fmt;
    bool isConst;
    int group;
    float minScale;
    bool invertCol;
    int altKind; // 0=none, 1=t160, 2=t100, 3=kmh
    const char* symKmh;
    const char* titleKmh;
};

static constexpr ParamRowDef PARAM_ROWS[17] = {
    {  0, "P1",      "Кривизна = 2.25",            "%.2f", true,  1, 0.1f,    false, 0, nullptr,  nullptr },
    {  1, "P2",      "Мощность + NOS",             "%.6f", false, 1, 1.0f,    false, 0, nullptr,  nullptr },
    {  2, "P3",      "Мощность без NOS",           "%.6f", false, 1, 1.0f,    false, 0, nullptr,  nullptr },
    {  3, "P4",      "Поперечный зацеп",           "%.6f", false, 1, 0.05f,   false, 0, nullptr,  nullptr },
    {  4, "P5",      "Продольный зацеп",           "%.6f", false, 1, 0.05f,   false, 0, nullptr,  nullptr },
    {  5, "P6",      "Прижим / масса",             "%.6f", false, 1, 0.0005f, false, 0, nullptr,  nullptr },
    {  6, "P7",      "Драг / масса",               "%.6f", false, 1, 0.0001f, false, 0, nullptr,  nullptr },
    { -1, "V_grip",  "Рейтинг режима (ГРИП)",      "%.6f", false, 2, 0.05f,   false, 0, nullptr,  nullptr },
    { 12, "m",       "Масса (кг)",                 "%.2f", false, 3, 50.0f,   true,  0, nullptr,  nullptr },
    { 13, "Tq",      "Пик момента (ft-lb)",        "%.2f", false, 3, 15.0f,   false, 0, nullptr,  nullptr },
    { 14, "RPM_tq",  "Обороты пика момента (RPM)", "%.1f", false, 3, 200.0f,  false, 0, nullptr,  nullptr },
    { 15, "HP",      "Мощность (HP)",              "%.2f", false, 3, 15.0f,   false, 0, nullptr,  nullptr },
    { 16, "m/HP",    "Масса / Мощность (кг/л.с.)", "%.2f", false, 3, 0.3f,    true,  0, nullptr,  nullptr },
    { 17, "t_0-100", "Разгон 0–100 mph (с)",       "%.3f", false, 4, 0.5f,    true,  1, "t_0-160","Разгон 0–160 км/ч (с)" },
    { 18, "t_0-60",  "Разгон 0–60 mph (с)",        "%.3f", false, 4, 0.25f,   true,  2, "t_0-100","Разгон 0–100 км/ч (с)" },
    { 19, "t_1/4",   "1/4 мили (с)",               "%.3f", false, 4, 0.5f,    true,  0, nullptr,  nullptr },
    { 20, "v_top",   "Макс. скорость (mph)",       "%.2f", false, 4, 10.0f,   false, 3, "v_top",  "Макс. скорость (км/ч)" },
};

// ============================================================================
// Application State
// ============================================================================
struct DetailRowView {
    int slotNum = 0;
    std::string key, name;
    uint32_t w1 = 0, w2 = 0, idx = 0, viewIdx = 0, mCount = 0;
    uint32_t mKey = 0, mLayout = 0, arr6B8 = 0, infoColl = 0, arr3EF = 0;
    std::string layoutStr, visAttrs;
    std::string stageName, brandName, fullLabel, brandHash, physHex, parName, physAttrs;
    bool isRawBrand = false, hasPhys = false, hasMeta3EF = false;
    uint32_t physCol = 0, cost = 0;
    uint32_t dws[14] = {};
    std::string strs;
    std::vector<MatchSamePhysRec> samePhys;
    std::vector<MatchDiffPhysRec> diffPhys;
};

struct AppState {
    HWND hwnd = nullptr;
    Databases dbs;
    GameBridge bridge;
    ShmSharedState shmCopy{};
    uint32_t lastFastSeq = 0;
    uint32_t lastCatSeq  = 0;

    bool useStockDB = true;
    bool stayOnTop  = false;
    bool useKmh     = false;
    bool hasTempInit = false;
    std::array<float, 21> tempInitVals{};

    std::string activeBaseHash, activeModeKey;
    uint32_t activeCustRecSeen = 0;
    std::string statusLine = "Статус: Готов к работе";
    std::string flashMsg;
    bool flashOk = true;
    uint32_t flashTick = 0;

    int activeTab = 1; // 1=Тюнинг, 2=Совпадения, 3=Расчеты, 4=Data Info
    int tab2SubMode = 0; // 0=Анализ совпадений, 1=Установка деталей
    int selectedDetailRow = 0; // 0..9
    int browseIdx = -1;        // -1 = installed idx
    int scrollSame = 0;
    int scrollDiff = 0;
    int scrollInstallList = 0;
    int selectedSplineIdx = 0;
    int lastSyncedSplineIdx = -1;
    int calcLaps = 1;
    bool calcTimeAttack = false;
    bool editingLaps = false;
    std::string lapsEditBuf;
    uint64_t lastDetailStateHash = 0;

    void syncSplineParams() {
        int nTr = static_cast<int>(dbs.splineDB.tracks.size());
        if (nTr <= 0) {
            lastSyncedSplineIdx = -1;
            editingLaps = false;
            lapsEditBuf.clear();
            return;
        }
        selectedSplineIdx = std::max(0, std::min(selectedSplineIdx, nTr - 1));
        const auto& tr = dbs.splineDB.tracks[selectedSplineIdx];
        calcLaps = std::max(1, tr.laps);
        calcTimeAttack = (tr.raceMode == 12);
        editingLaps = false;
        lapsEditBuf.clear();
        lastSyncedSplineIdx = selectedSplineIdx;
    }

    void commitLapsEdit() {
        if (!editingLaps) return;
        if (!lapsEditBuf.empty()) {
            int v = std::atoi(lapsEditBuf.c_str());
            if (v > 0) calcLaps = std::max(1, std::min(99, v));
        }
        editingLaps = false;
        lapsEditBuf.clear();
    }

    // Tab 1: Baseline sliders (for change highlight & revert) + active Autosculpt tab
    bool hasBaseSliders = false;
    std::array<float, NUM_SLIDERS> baseSliderVals{};
    int activeSculptTab = 0; // 0=Обвес, 1=Пер.бамп, 2=Зад.бамп, 3=Пороги, 4=Капот, 5=Спойлер

    DetailRowView detailRows[NUM_INSPECT_SLOTS];

    // Interactive state
    std::vector<HitRect>       buttons;
    std::vector<SliderHit>     sliderHits;
    std::vector<SculptZoneHit> sculptHits;
    int draggingSliderIdx = -1;
    int hoverBtnId = 0;

    // Cached GDI fonts & backbuffer
    HFONT fnt9  = nullptr, fnt9B = nullptr, fnt9I = nullptr;
    HFONT fnt8  = nullptr, fnt8B = nullptr, fnt8I = nullptr, fnt8BI = nullptr;
    HFONT fnt7  = nullptr, fnt7B = nullptr, fnt10 = nullptr, fnt10I = nullptr;
    HDC     memDC  = nullptr;
    HBITMAP memBmp = nullptr;
    int     bufW   = 0, bufH = 0;

    void initFonts() {
        auto mk = [](int px, int wt, BOOL it) -> HFONT {
            return CreateFontW(-px, 0, 0, 0, wt, it, FALSE, FALSE, DEFAULT_CHARSET,
                               OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                               DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
        };
        fnt10  = mk(14, FW_NORMAL, FALSE);
        fnt10I = mk(14, FW_NORMAL, TRUE);
        fnt9   = mk(12, FW_NORMAL, FALSE);
        fnt9B  = mk(12, FW_BOLD,   FALSE);
        fnt9I  = mk(12, FW_NORMAL, TRUE);
        fnt8   = mk(11, FW_NORMAL, FALSE);
        fnt8B  = mk(11, FW_BOLD,   FALSE);
        fnt8I  = mk(11, FW_NORMAL, TRUE);
        fnt8BI = mk(11, FW_BOLD,   TRUE);
        fnt7   = mk(10, FW_NORMAL, FALSE);
        fnt7B  = mk(10, FW_BOLD,   FALSE);
    }

    void freeGdi() {
        HFONT* fs[] = { &fnt9, &fnt9B, &fnt9I, &fnt8, &fnt8B, &fnt8I, &fnt8BI, &fnt7, &fnt7B, &fnt10, &fnt10I };
        for (HFONT* f : fs) { if (*f) { DeleteObject(*f); *f = nullptr; } }
        if (memBmp) { DeleteObject(memBmp); memBmp = nullptr; }
        if (memDC)  { DeleteDC(memDC); memDC = nullptr; }
    }

    static bool IsGenericBrandText(const std::string& s) {
        if (s.empty() || s == "—" || s == "-") return true;
        if (s.rfind("Конф.", 0) == 0 || s.rfind("Конф ", 0) == 0) return true;
        if (ProStreetMeta::isRawHex8(s)) return true;
        return false;
    }

    void enrichPartDisplayFromDb(const ProfileSlotData* dbSlot, int k,
                                 std::string& ioStage, std::string& ioBrand,
                                 std::string& ioBrandHash, bool& ioRawBrand,
                                 std::string* ioPhys = nullptr) const {
        if (!dbSlot) return;
        auto iti = dbSlot->items.find(k);
        if (iti == dbSlot->items.end()) return;
        const ProfilePartItem& di = iti->second;

        if ((ioStage.empty() || ioStage == "—") && !di.stage.empty()) {
            ioStage = di.stage;
        }
        if (ioBrandHash.empty() && !di.brandHash.empty()) {
            ioBrandHash = di.brandHash;
        }
        if (IsGenericBrandText(ioBrand)) {
            std::string cand = di.brand;
            if (IsGenericBrandText(cand) && !di.brandHash.empty()) {
                auto itB = dbs.profBrandNames.find(di.brandHash);
                if (itB != dbs.profBrandNames.end() && !itB->second.empty()) cand = itB->second;
            }
            if (!cand.empty() && !IsGenericBrandText(cand)) {
                ioBrand = cand;
                ioRawBrand = false;
            } else if (!di.brand.empty() && (ioBrand.empty() || ioBrand == "—" || ioBrand.rfind("Конф.", 0) == 0)) {
                ioBrand = di.brand;
                ioRawBrand = ProStreetMeta::isRawHex8(ioBrand);
            }
        }
        if (ioPhys && (*ioPhys == "—" || ioPhys->empty()) && !di.phys.empty()) {
            *ioPhys = di.phys;
        }
    }

    void rebuildDetailRows() {
        std::string baseH = shmCopy.baseHash;
        std::string canonH = ProStreetMeta::canonicalCarHash(baseH);
        const ProfileCarEntry* dbCar = dbs.getProfileCar(baseH);

        for (int i = 0; i < NUM_INSPECT_SLOTS; ++i) {
            DetailRowView& rv = detailRows[i];
            rv = DetailRowView{};
            rv.slotNum = static_cast<int>(INSPECT_SLOT_DEFS[i].slot);
            rv.key     = INSPECT_SLOT_DEFS[i].key;
            rv.name    = INSPECT_SLOT_DEFS[i].nameUtf8;

            const ShmInspectSlotCatalog& sc = shmCopy.inspectSlots[i];
            bool hasLiveCat = (std::strcmp(shmCopy.catalogCarHash, canonH.c_str()) == 0) && (sc.meta.w1 != 0);

            rv.w1       = hasLiveCat ? sc.meta.w1 : 0;
            rv.w2       = shmCopy.inspectW2[i];
            rv.idx      = shmCopy.inspectIdx[i];
            rv.mKey     = sc.meta.mKey;
            rv.mLayout  = sc.meta.mLayout;
            rv.arr6B8   = sc.meta.arr6B8;
            rv.infoColl = sc.meta.infoColl;
            rv.arr3EF   = sc.meta.arr3EF;
            rv.layoutStr = sc.meta.layoutStr[0] ? sc.meta.layoutStr : "—";
            rv.visAttrs  = sc.meta.visAttrs;

            if (hasLiveCat && sc.meta.mCount > 0) {
                rv.mCount = sc.meta.mCount;
                uint32_t vIdx = rv.idx;
                if (activeTab == 2 && i == selectedDetailRow && browseIdx >= 0) {
                    vIdx = static_cast<uint32_t>(std::min<int>(browseIdx, (int)rv.mCount - 1));
                }
                if (vIdx >= rv.mCount) vIdx = 0;
                rv.viewIdx = vIdx;

                const ShmPartItem& pi = sc.items[vIdx];
                rv.hasPhys    = (pi.hasPhys != 0);
                rv.hasMeta3EF = (pi.hasMeta3EF != 0);
                rv.physCol    = pi.physCol;
                rv.cost       = pi.cost;
                rv.physAttrs  = pi.physAttrs;
                rv.strs       = pi.strs;
                std::memcpy(rv.dws, pi.dws, sizeof(rv.dws));

                if (rv.hasPhys) {
                    rv.physHex = ProStreetMeta::toHex8(pi.physKey);
                    const char* pn = getParKeyName(pi.parKey);
                    rv.parName = pn ? pn : ProStreetMeta::toHex8(pi.parKey);
                }

                uint32_t effW2 = (vIdx == rv.idx) ? rv.w2 : vIdx;
                auto dec = ProStreetMeta::decodeStageAndBrand(
                    rv.slotNum, effW2, rv.mCount,
                    rv.hasMeta3EF, pi.exactStage, pi.cfgInStage, pi.brandHash, &dbs.profBrandNames
                );
                rv.stageName  = dec.stageName;
                rv.brandName  = dec.brandName;
                rv.fullLabel  = dec.fullLabel;
                rv.brandHash  = dec.brandHash;
                rv.isRawBrand = dec.isRawBrand;

                if (dbCar) {
                    auto its = dbCar->slots.find(rv.key);
                    if (its != dbCar->slots.end()) {
                        enrichPartDisplayFromDb(&its->second, (int)vIdx, rv.stageName, rv.brandName, rv.brandHash, rv.isRawBrand);
                        rv.fullLabel = rv.stageName + " — " + rv.brandName;
                    }
                }

                if (rv.hasPhys) {
                    dbs.findMatches(baseH, rv.key, rv.physHex, rv.stageName, rv.brandHash, rv.samePhys, rv.diffPhys);
                }
            } else if (dbCar) {
                auto its = dbCar->slots.find(rv.key);
                if (its != dbCar->slots.end()) {
                    rv.mCount = static_cast<uint32_t>(its->second.mCount);
                    uint32_t vIdx = rv.idx;
                    if (activeTab == 2 && i == selectedDetailRow && browseIdx >= 0 && rv.mCount > 0) {
                        vIdx = static_cast<uint32_t>(std::min<int>(browseIdx, (int)rv.mCount - 1));
                    }
                    rv.viewIdx = vIdx;
                    auto iti = its->second.items.find((int)vIdx);
                    if (iti != its->second.items.end()) {
                        rv.stageName  = iti->second.stage;
                        rv.brandName  = iti->second.brand;
                        rv.fullLabel  = iti->second.label;
                        rv.brandHash  = iti->second.brandHash;
                        rv.isRawBrand = ProStreetMeta::isRawHex8(rv.brandName);
                        rv.physHex    = iti->second.phys;
                        rv.hasPhys    = !rv.physHex.empty();
                        rv.parName    = "—";
                        if (rv.hasPhys) {
                            dbs.findMatches(baseH, rv.key, rv.physHex, rv.stageName, rv.brandHash, rv.samePhys, rv.diffPhys);
                        }
                    }
                }
            }
        }
    }
};

static AppState g_app;

// ============================================================================
// GDI Drawing Helpers
// ============================================================================
static inline int TextWidth(HDC hdc, const std::wstring& ws) {
    SIZE sz{};
    if (!ws.empty()) GetTextExtentPoint32W(hdc, ws.c_str(), (int)ws.size(), &sz);
    return sz.cx;
}

static inline int TextHeight(HDC hdc) {
    TEXTMETRICW tm{};
    GetTextMetricsW(hdc, &tm);
    return tm.tmHeight;
}

static void FillRectCol(HDC hdc, int x1, int y1, int x2, int y2, COLORREF col) {
    RECT r = { x1, y1, x2, y2 };
    HBRUSH br = CreateSolidBrush(col);
    FillRect(hdc, &r, br);
    DeleteObject(br);
}

static void DrawLine(HDC hdc, int x1, int y1, int x2, int y2, COLORREF col) {
    HPEN pen = CreatePen(PS_SOLID, 1, col);
    HGDIOBJ old = SelectObject(hdc, pen);
    MoveToEx(hdc, x1, y1, nullptr);
    LineTo(hdc, x2, y2);
    SelectObject(hdc, old);
    DeleteObject(pen);
}

static void DrawBox(HDC hdc, int x1, int y1, int x2, int y2, COLORREF fill, COLORREF border) {
    FillRectCol(hdc, x1, y1, x2, y2, fill);
    DrawLine(hdc, x1, y1, x2, y1, border);
    DrawLine(hdc, x1, y2 - 1, x2, y2 - 1, border);
    DrawLine(hdc, x1, y1, x1, y2, border);
    DrawLine(hdc, x2 - 1, y1, x2 - 1, y2, border);
}

static void DrawTextUtf8(HDC hdc, int x, int y, const std::string& utf8, HFONT fnt, COLORREF col) {
    SelectObject(hdc, fnt);
    SetTextColor(hdc, col);
    SetBkMode(hdc, TRANSPARENT);
    std::wstring ws = Utf8ToWide(utf8);
    TextOutW(hdc, x, y, ws.c_str(), (int)ws.size());
}

static void DrawCenteredUtf8(HDC hdc, int x1, int x2, int y, const std::string& utf8, HFONT fnt, COLORREF col) {
    SelectObject(hdc, fnt);
    SetTextColor(hdc, col);
    SetBkMode(hdc, TRANSPARENT);
    std::wstring ws = Utf8ToWide(utf8);
    int w = TextWidth(hdc, ws);
    TextOutW(hdc, x1 + ((x2 - x1) - w) / 2, y, ws.c_str(), (int)ws.size());
}

static void DrawClippedUtf8(HDC hdc, int x1, int y1, int x2, int y2, const std::string& utf8, HFONT fnt, COLORREF col, UINT fmt = DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS) {
    SelectObject(hdc, fnt);
    SetTextColor(hdc, col);
    SetBkMode(hdc, TRANSPARENT);
    std::wstring ws = Utf8ToWide(utf8);
    RECT r = { x1, y1, x2, y2 };
    DrawTextW(hdc, ws.c_str(), (int)ws.size(), &r, fmt);
}

static void DrawButton(HDC hdc, int id, int x1, int y1, int x2, int y2, const std::string& label, COLORREF border = Col::BORDER, COLORREF txtCol = Col::TEXT, HFONT fnt = nullptr) {
    bool hov = (g_app.hoverBtnId == id);
    DrawBox(hdc, x1, y1, x2, y2, hov ? Col::BTN_HOVER : Col::BTN_BG, border);
    HFONT useF = fnt ? fnt : g_app.fnt8B;
    SelectObject(hdc, useF);
    int ty = y1 + ((y2 - y1) - TextHeight(hdc)) / 2;
    DrawCenteredUtf8(hdc, x1, x2, ty, label, useF, txtCol);
    g_app.buttons.push_back({ id, { x1, y1, x2, y2 } });
}

static void DrawCheckBox(HDC hdc, int id, int x, int y, const std::string& label, bool checked) {
    DrawBox(hdc, x, y + 1, x + 14, y + 15, Col::BG, checked ? Col::NUM : Col::BORDER);
    if (checked) {
        FillRectCol(hdc, x + 3, y + 4, x + 11, y + 12, Col::NUM);
    }
    DrawTextUtf8(hdc, x + 19, y, label, g_app.fnt8, Col::TEXT);
    int w = 22 + TextWidth(hdc, Utf8ToWide(label));
    g_app.buttons.push_back({ id, { x, y, x + w, y + 16 } });
}

static void DrawTriangleArrow(HDC hdc, int cx, int cy, int dir, COLORREF col) {
    HPEN pen = CreatePen(PS_SOLID, 1, col);
    HGDIOBJ old = SelectObject(hdc, pen);
    for (int dy = -3; dy <= 3; ++dy) {
        int span = 3 - std::abs(dy);
        if (dir < 0) { MoveToEx(hdc, cx + 1 - span, cy + dy, nullptr); LineTo(hdc, cx + 2, cy + dy); }
        else         { MoveToEx(hdc, cx - 1, cy + dy, nullptr);        LineTo(hdc, cx + span, cy + dy); }
    }
    SelectObject(hdc, old);
    DeleteObject(pen);
}

static void DrawStageBrandText(HDC hdc, int x, int y, const std::string& pre, const std::string& brand, const std::string& suf, bool italicBrand, bool bold, COLORREF col, int maxX) {
    if (!italicBrand || brand.empty()) {
        DrawClippedUtf8(hdc, x, y, maxX, y + 16, pre + brand + suf, bold ? g_app.fnt8B : g_app.fnt8, col);
        return;
    }
    int cx = x;
    HFONT fBase = bold ? g_app.fnt8B : g_app.fnt8;
    HFONT fItal = bold ? g_app.fnt8BI : g_app.fnt8I;
    auto put = [&](const std::string& s, HFONT f) {
        if (s.empty() || cx >= maxX) return;
        DrawClippedUtf8(hdc, cx, y, maxX, y + 16, s, f, col, DT_LEFT | DT_TOP | DT_SINGLELINE | DT_END_ELLIPSIS);
        SelectObject(hdc, f);
        cx += TextWidth(hdc, Utf8ToWide(s));
    };
    put(pre, fBase);
    put(brand, fItal);
    put(suf, fBase);
}

// ============================================================================
// Math Formatting Helpers (Table & Formulas Tab)
// ============================================================================
static float CalcAltMetric(int altKind, const float* v) {
    if (!v) return 0.0f;
    if (altKind == 1) { // t160
        float t100 = v[17], t60 = v[18];
        if (t100 <= 0.0f) return 0.0f;
        return (t60 > 0.0f && t100 > t60) ? (t100 - 0.014515f * (t100 - t60)) : (t100 * (160.0f / 160.9344f));
    }
    if (altKind == 2) { // t100
        float t100 = v[17], t60 = v[18];
        if (t60 <= 0.0f) return 0.0f;
        return (t100 > t60) ? (t60 + 0.053428f * (t100 - t60)) : (t60 * (100.0f / 96.56064f));
    }
    if (altKind == 3) return v[20] * MPH_TO_KMH;
    return 0.0f;
}

static std::string FmtFloat(float v, const char* fmt) {
    if (!std::isfinite(v)) return "0";
    char buf[48];
    std::snprintf(buf, sizeof(buf), fmt, v);
    return buf;
}

static std::string FmtDiff(float d, const char* fmt) {
    if (!std::isfinite(d)) return "-";
    char buf[48];
    std::snprintf(buf, sizeof(buf), fmt, std::fabs(d));
    bool allZero = true;
    for (const char* p = buf; *p; ++p) {
        if (*p >= '1' && *p <= '9') { allZero = false; break; }
    }
    if (allZero) return "-";
    return (d > 0.0f ? "+" : "-") + std::string(buf);
}

static COLORREF DiffColor(float vDiff, float vInit, float minScale, bool invert) {
    if (!std::isfinite(vDiff)) return RGB(210, 210, 210);
    float ad = std::fabs(vDiff);
    if (ad < 1e-7f) return RGB(200, 200, 200);
    float baseScale = std::max(std::fabs(vInit) * 0.25f, minScale);
    float ratio = std::min(1.0f, ad / baseScale);
    float t = std::pow(ratio, 0.72f);
    bool good = invert ? (vDiff < 0.0f) : (vDiff > 0.0f);
    int tr = good ? 55 : 255, tg = good ? 235 : 72, tb = good ? 95 : 72;
    return RGB((int)(245 + (tr - 245) * t + 0.5f), (int)(245 + (tg - 245) * t + 0.5f), (int)(245 + (tb - 245) * t + 0.5f));
}

// Formula token renderer (supports fractions, subscripts, italics)
struct FTok {
    enum Kind { TXT, BOLD, NUM, DIM, VAR, SUB, FRAC };
    Kind kind;
    std::string a, b;
    std::vector<FTok> num, den;
    static FTok T(std::string s) { return { TXT,  std::move(s), "", {}, {} }; }
    static FTok B(std::string s) { return { BOLD, std::move(s), "", {}, {} }; }
    static FTok N(std::string s) { return { NUM,  std::move(s), "", {}, {} }; }
    static FTok D(std::string s) { return { DIM,  std::move(s), "", {}, {} }; }
    static FTok V(std::string m, std::string sub = "") { return { VAR, std::move(m), std::move(sub), {}, {} }; }
    static FTok S(std::string m, std::string sub = "") { return { SUB, std::move(m), std::move(sub), {}, {} }; }
    static FTok F(std::vector<FTok> n, std::vector<FTok> d) { return { FRAC, "", "", std::move(n), std::move(d) }; }
};

static int MeasureFormula(HDC hdc, const std::vector<FTok>& toks, bool big) {
    int total = 0;
    HFONT fN = big ? g_app.fnt10 : g_app.fnt9;
    HFONT fB = g_app.fnt9B;
    HFONT fI = big ? g_app.fnt10I : g_app.fnt9I;
    for (const auto& tk : toks) {
        if (tk.kind == FTok::TXT || tk.kind == FTok::DIM) { SelectObject(hdc, fN); total += TextWidth(hdc, Utf8ToWide(tk.a)); }
        else if (tk.kind == FTok::BOLD || tk.kind == FTok::NUM) { SelectObject(hdc, fB); total += TextWidth(hdc, Utf8ToWide(tk.a)); }
        else if (tk.kind == FTok::VAR || tk.kind == FTok::SUB) {
            SelectObject(hdc, tk.kind == FTok::VAR ? fI : fN);
            total += TextWidth(hdc, Utf8ToWide(tk.a)) + (tk.kind == FTok::VAR ? 1 : 0);
            if (!tk.b.empty()) { SelectObject(hdc, g_app.fnt7); total += TextWidth(hdc, Utf8ToWide(tk.b)) + 1; }
        } else if (tk.kind == FTok::FRAC) {
            int wn = MeasureFormula(hdc, tk.num, big);
            int wd = MeasureFormula(hdc, tk.den, big);
            total += std::max(wn, wd) + 16;
        }
    }
    return total;
}

static int DrawFormula(HDC hdc, int x, int yMid, const std::vector<FTok>& toks, bool big = false) {
    HFONT fN = big ? g_app.fnt10 : g_app.fnt9;
    HFONT fB = g_app.fnt9B;
    HFONT fI = big ? g_app.fnt10I : g_app.fnt9I;
    SelectObject(hdc, fN); int hMain = TextHeight(hdc);
    SelectObject(hdc, g_app.fnt7); int hSub = TextHeight(hdc);
    int yMain = yMid - hMain / 2;
    int ySub  = yMain + hMain - hSub + 2;

    for (const auto& tk : toks) {
        if (tk.kind == FTok::TXT)       { DrawTextUtf8(hdc, x, yMain, tk.a, fN, Col::TEXT);  x += TextWidth(hdc, Utf8ToWide(tk.a)); }
        else if (tk.kind == FTok::DIM)  { DrawTextUtf8(hdc, x, yMain, tk.a, fN, Col::DIM);   x += TextWidth(hdc, Utf8ToWide(tk.a)); }
        else if (tk.kind == FTok::BOLD) { DrawTextUtf8(hdc, x, yMain, tk.a, fB, Col::TITLE); x += TextWidth(hdc, Utf8ToWide(tk.a)); }
        else if (tk.kind == FTok::NUM)  { DrawTextUtf8(hdc, x, yMain, tk.a, fB, Col::NUM);   x += TextWidth(hdc, Utf8ToWide(tk.a)); }
        else if (tk.kind == FTok::VAR || tk.kind == FTok::SUB) {
            HFONT f = (tk.kind == FTok::VAR) ? fI : fN;
            DrawTextUtf8(hdc, x, yMain, tk.a, f, Col::TEXT);
            x += TextWidth(hdc, Utf8ToWide(tk.a)) + (tk.kind == FTok::VAR ? 1 : 0);
            if (!tk.b.empty()) {
                DrawTextUtf8(hdc, x, ySub, tk.b, g_app.fnt7, Col::TEXT);
                x += TextWidth(hdc, Utf8ToWide(tk.b)) + 1;
            }
        } else if (tk.kind == FTok::FRAC) {
            int wn = MeasureFormula(hdc, tk.num, big);
            int wd = MeasureFormula(hdc, tk.den, big);
            int wf = std::max(wn, wd) + 12;
            int xBar1 = x + 2, xBar2 = xBar1 + wf;
            int dy = hMain / 2 + 3;
            int e1 = DrawFormula(hdc, xBar1 + (wf - wn) / 2, yMid - dy, tk.num, big);
            int e2 = DrawFormula(hdc, xBar1 + (wf - wd) / 2, yMid + dy + 1, tk.den, big);
            int xEnd = std::max({ xBar2, e1 + 4, e2 + 4 });
            DrawLine(hdc, xBar1, yMid, xEnd, yMid, Col::TEXT);
            x = xEnd + 4;
        }
    }
    return x;
}

static void DrawLeftBrace(HDC hdc, int x, int yTop, int yBot) {
    int yMid = (yTop + yBot) / 2;
    DrawLine(hdc, x + 6, yTop, x + 3, yTop + 3, Col::TEXT);
    DrawLine(hdc, x + 3, yTop + 3, x + 3, yMid - 3, Col::TEXT);
    DrawLine(hdc, x + 3, yMid - 3, x, yMid, Col::TEXT);
    DrawLine(hdc, x, yMid, x + 3, yMid + 3, Col::TEXT);
    DrawLine(hdc, x + 3, yMid + 3, x + 3, yBot - 3, Col::TEXT);
    DrawLine(hdc, x + 3, yBot - 3, x + 6, yBot, Col::TEXT);
}

// ============================================================================
// Paint Sections: Top Panel, Parameter Table, 4 Bottom Tabs
// ============================================================================
static std::string GetCtxLabel(uint32_t ctx, uint32_t rdAct) {
    switch (ctx) {
        case CTX_CARLOT:       return "Автосалон";
        case CTX_SHOP:         return "Стайлинг / Магазин [Игрок]";
        case CTX_TUNING_UI:    return rdAct ? "Race Day: Тюнинг [Игрок]" : "Тюнинг [Игрок]";
        case CTX_RACEDAY_PLAY: return "Race Day [Игрок]";
        case CTX_RACEDAY_HUB:  return "Race Day: Хаб [Игрок]";
        default:               return "Гараж [Игрок]";
    }
}

static void PaintTopPanel(HDC hdc) {
    DrawBox(hdc, 8, 6, WIN_W - 8, 92, Col::PANEL_BG, Col::BORDER);

    bool conn   = g_app.bridge.isConnected();
    bool hasCar = conn && g_app.shmCopy.baseHash[0] != '\0';
    std::string baseH = hasCar ? g_app.shmCopy.baseHash : "";
    auto mm = GetModeMeta(g_app.shmCopy.carMode);

    std::string carDisp = "Открой Гараж, Тюнинг или Магазин в игре...";
    if (hasCar) {
        auto itS = g_app.dbs.stockDB.find(baseH);
        const ProfileCarEntry* pe = g_app.dbs.getProfileCar(baseH);
        if (itS != g_app.dbs.stockDB.end())          carDisp = itS->second.name;
        else if (pe && !pe->name.empty())            carDisp = pe->name;
        else if (g_app.shmCopy.vltRawCarName[0])     carDisp = g_app.shmCopy.vltRawCarName;
        else                                         carDisp = "Неизвестная модель [" + baseH + "]";
    }

    // Row 1: Car name (left) + compact Garage/Hub car switcher + clean connection pill (right)
    DrawTextUtf8(hdc, 18, 13, "Автомобиль:", g_app.fnt8, Col::DIM);
    bool hasGarage = conn && (g_app.shmCopy.garageCarCount > 0);
    int nameRightX = hasGarage ? (WIN_W - 356) : (WIN_W - 220);
    DrawClippedUtf8(hdc, 96, 12, nameRightX, 29, carDisp, g_app.fnt9B, hasCar ? Col::NUM : Col::TEXT);

    if (hasGarage) {
        int gx = WIN_W - 350;
        bool isLocked = (g_app.shmCopy.manualGarageLock != 0);
        int curG = g_app.shmCopy.selectedGarageIdx;
        char gLbl[32];
        if (curG >= 0 && curG < (int)g_app.shmCopy.garageCarCount) {
            std::snprintf(gLbl, sizeof(gLbl), "%s %d/%u", isLocked ? "★" : "Авто", curG + 1, g_app.shmCopy.garageCarCount);
        } else {
            std::snprintf(gLbl, sizeof(gLbl), "Авто (%u)", g_app.shmCopy.garageCarCount);
        }
        DrawButton(hdc, BTN_GARAGE_PREV, gx,      10, gx + 24,  28, "◄", Col::BORDER, Col::TEXT, g_app.fnt7B);
        DrawButton(hdc, BTN_GARAGE_AUTO, gx + 27, 10, gx + 103, 28, gLbl, isLocked ? Col::SLIDER_ACC : Col::BORDER, isLocked ? Col::SLIDER_ACC : Col::TEXT, g_app.fnt7B);
        DrawButton(hdc, BTN_GARAGE_NEXT, gx + 106, 10, gx + 130, 28, "►", Col::BORDER, Col::TEXT, g_app.fnt7B);
    }

    std::string connLbl = conn ? "● Подключено к игре" : "● Ожидание nfs.exe";
    DrawClippedUtf8(hdc, WIN_W - 210, 13, WIN_W - 16, 29, connLbl, g_app.fnt8B, conn ? Col::SLIDER_POS : Col::SLIDER_ACC);

    // Row 2: Mode + Context (left) + Status (right)
    std::string modeLine = hasCar
        ? ("Режим: " + std::string(mm.name) + "   |   " + GetCtxLabel(g_app.shmCopy.ctxMode, g_app.shmCopy.raceDayActive))
        : g_app.bridge.getStatus();
    DrawClippedUtf8(hdc, 18, 33, 470, 49, modeLine, g_app.fnt8, conn ? Col::TEXT : Col::SLIDER_ACC);

    uint32_t flashAge = GetTickCount() - g_app.flashTick;
    if (!g_app.flashMsg.empty() && flashAge < 4000u) {
        DrawClippedUtf8(hdc, 480, 33, WIN_W - 16, 49, g_app.flashMsg, g_app.fnt8B, g_app.flashOk ? Col::SLIDER_POS : Col::SLIDER_NEG);
    } else {
        DrawClippedUtf8(hdc, 480, 33, WIN_W - 16, 49, g_app.statusLine, g_app.fnt7, Col::DIM);
    }

    // Row 3: Comparison mode & window toggles
    DrawLine(hdc, 14, 54, WIN_W - 14, 54, Col::GRID);
    DrawButton(hdc, BTN_MODE_TOGGLE, 18, 60, 244, 84,
               g_app.useStockDB ? "Сравнение: База СТОКА" : "Сравнение: Временный снимок",
               g_app.useStockDB ? Col::NUM : Col::SLIDER_ACC);
    DrawButton(hdc, BTN_TEMP_SNAP, 252, 60, 444, 84, "Зафиксировать снимок");
    DrawCheckBox(hdc, BTN_TOPMOST, 482, 64, "Поверх всех окон", g_app.stayOnTop);
    DrawCheckBox(hdc, BTN_KMH,     650, 64, "Разгон в км/ч",    g_app.useKmh);
}

static void PaintParamTable(HDC hdc) {
    int x0 = 8, y0 = 98, W = WIN_W - 16, H = 351;
    DrawBox(hdc, x0, y0, x0 + W, y0 + H, Col::BG, Col::BORDER);

    bool hasCur   = g_app.bridge.isConnected() && g_app.shmCopy.hasValidSnap != 0;
    bool isPrev   = hasCur && (g_app.shmCopy.previewActive != 0);
    const int colW[5] = { 78, 270, 165, 165, W - (78 + 270 + 165 + 165) };
    char prevHdr[48];
    std::snprintf(prevHdr, sizeof(prevHdr), "Предпросмотр (#%u)", (unsigned)g_app.shmCopy.previewTargetIdx);
    const char* colT[5] = {
        "Обозн.", "Название параметра",
        isPrev ? "Текущее авто" : "Изначально (СТОК)",
        isPrev ? prevHdr : "Текущее",
        isPrev ? "Δ Предпросмотра" : "Разница (Δ)"
    };
    int xP[6] = { x0 };
    for (int i = 0; i < 5; ++i) xP[i + 1] = xP[i] + colW[i];

    int hdrH = 22, rowH = 18, gapH = 7;
    FillRectCol(hdc, x0 + 1, y0 + 1, x0 + W - 1, y0 + hdrH, Col::HEADER_BG);
    DrawLine(hdc, x0, y0 + hdrH - 1, x0 + W, y0 + hdrH - 1, Col::BORDER);
    for (int i = 0; i < 5; ++i) {
        COLORREF hCol = (isPrev && i >= 3) ? Col::SLIDER_ACC : Col::TITLE;
        DrawTextUtf8(hdc, xP[i] + 6, y0 + 4, colT[i], g_app.fnt9B, hCol);
        if (i > 0) DrawLine(hdc, xP[i], y0, xP[i], y0 + hdrH, Col::BORDER);
    }

    const float* curV = hasCur ? (isPrev ? g_app.shmCopy.previewVals : g_app.shmCopy.curVals) : nullptr;
    auto mm = GetModeMeta(g_app.shmCopy.carMode);

    const float* initV = nullptr;
    bool exactStockMode = false;
    if (hasCur) {
        if (isPrev) {
            initV = g_app.shmCopy.curVals;
        } else {
            if (g_app.useStockDB) {
                auto* sv = g_app.dbs.getStockValsForMode(g_app.shmCopy.baseHash, mm.key, exactStockMode);
                if (sv) initV = sv->data();
            }
            if (!initV && g_app.hasTempInit) initV = g_app.tempInitVals.data();
            if (!initV) initV = curV;
        }
    }

    int y = y0 + hdrH;
    int prevGrp = PARAM_ROWS[0].group;
    int rowInGrp = 0;

    for (int idx = 0; idx < 17; ++idx) {
        const ParamRowDef& r = PARAM_ROWS[idx];
        if (r.group != prevGrp) {
            FillRectCol(hdc, x0 + 1, y, x0 + W - 1, y + gapH, Col::GAP_BG);
            DrawLine(hdc, x0, y, x0 + W, y, Col::BORDER);
            DrawLine(hdc, x0, y + gapH - 1, x0 + W, y + gapH - 1, Col::BORDER);
            y += gapH;
            prevGrp = r.group;
            rowInGrp = 0;
        }
        COLORREF bg = (rowInGrp++ % 2 == 0) ? Col::ROW_A : Col::ROW_B;
        FillRectCol(hdc, x0 + 1, y, x0 + W - 1, y + rowH, bg);
        DrawLine(hdc, x0, y + rowH - 1, x0 + W, y + rowH - 1, Col::GRID);
        for (int i = 1; i < 5; ++i) DrawLine(hdc, xP[i], y, xP[i], y + rowH, Col::GRID);

        std::string sym, title;
        int valIdx = r.valIdx;
        if (valIdx < 0) {
            valIdx = mm.vIdx;
            sym = mm.vSym;
            title = std::string("Рейтинг режима (") + mm.name + ")";
        } else if (r.altKind != 0 && g_app.useKmh) {
            sym   = r.symKmh ? r.symKmh : r.symMph;
            title = r.titleKmh ? r.titleKmh : r.titleMph;
        } else {
            sym   = r.symMph;
            title = r.titleMph;
        }

        int yT = y + 2;
        DrawTextUtf8(hdc, xP[0] + 6, yT, sym, g_app.fnt9B, Col::SYM);
        DrawTextUtf8(hdc, xP[1] + 6, yT, title, r.isConst ? g_app.fnt9B : g_app.fnt9, Col::TEXT);

        if (!r.isConst && curV && initV) {
            float vI = (r.altKind != 0 && g_app.useKmh) ? CalcAltMetric(r.altKind, initV) : initV[valIdx];
            float vC = (r.altKind != 0 && g_app.useKmh) ? CalcAltMetric(r.altKind, curV)  : curV[valIdx];
            float vD = vC - vI;
            float sc = (r.altKind == 3 && g_app.useKmh) ? (r.minScale * MPH_TO_KMH) : r.minScale;
            std::string sDiff = FmtDiff(vD, r.fmt);
            bool hasDiff = (sDiff != "-");
            COLORREF dCol = hasDiff ? DiffColor(vD, vI, sc, r.invertCol) : Col::DIM;

            DrawTextUtf8(hdc, xP[2] + 6, yT, FmtFloat(vI, r.fmt), g_app.fnt9, Col::TEXT);
            DrawTextUtf8(hdc, xP[3] + 6, yT, FmtFloat(vC, r.fmt), g_app.fnt9, Col::TEXT);
            DrawTextUtf8(hdc, xP[4] + 6, yT, sDiff, hasDiff ? g_app.fnt9B : g_app.fnt9, dCol);
        } else if (!r.isConst) {
            DrawTextUtf8(hdc, xP[2] + 6, yT, "0", g_app.fnt9, Col::DIM);
            DrawTextUtf8(hdc, xP[3] + 6, yT, "0", g_app.fnt9, Col::DIM);
            DrawTextUtf8(hdc, xP[4] + 6, yT, "-", g_app.fnt9, Col::DIM);
        }
        y += rowH;
    }
}

static void DrawSliderRow(HDC hdc, int x, int y, int rowH, int sIdx) {
    const SliderDef& def = SLIDER_DEFS[sIdx];
    const ShmSlider& st  = g_app.shmCopy.sliders[sIdx];
    bool locked = (st.locked != 0) || (st.hasValue == 0);
    bool editable = (!locked && st.editable != 0);

    int tx1 = x + 166, tw = 156, tx2 = tx1 + tw;
    int capL1 = tx2 + 6, capL2 = capL1 + 13;
    int valX1 = capL2 + 1, valX2 = valX1 + 38;
    int capR1 = valX2 + 1, capR2 = capR1 + 13;
    int yMid = y + rowH / 2;
    int ty1 = yMid - 5, ty2 = yMid + 5;
    int tMid = tx1 + tw / 2;
    int yT = y + (rowH - 12) / 2;

    bool isModified = (!locked && st.hasValue && g_app.hasBaseSliders &&
                       std::fabs(st.value - g_app.baseSliderVals[sIdx]) > 0.015f);
    if (isModified) {
        FillRectCol(hdc, x - 7, yMid - 2, x - 3, yMid + 2, Col::SLIDER_ACC);
    }
    DrawTextUtf8(hdc, x, yT, def.nameUtf8, isModified ? g_app.fnt8B : g_app.fnt8,
                 locked ? Col::LOCK_TEXT : (isModified ? Col::SLIDER_ACC : Col::TEXT));

    float valF = (st.hasValue && std::isfinite(st.value)) ? st.value : 0.0f;
    float ticks = std::max(-10.0f, std::min(10.0f, valF * 10.0f));
    int halfRounded = (int)std::lround(ticks * 2.0f);
    float snapped = (std::fabs(ticks - halfRounded * 0.5f) < 0.06f) ? (halfRounded * 0.5f) : ticks;
    int px = tMid + (int)std::lround((snapped / 10.0f) * (tw / 2.0f - 2.0f));
    px = std::max(tx1 + 3, std::min(tx2 - 4, px));

    char valStr[16] = "0";
    if (st.hasValue) {
        if (snapped > 0.02f) {
            if (std::fabs(snapped - std::round(snapped)) < 0.02f)
                std::snprintf(valStr, sizeof(valStr), "+%d", (int)std::lround(snapped));
            else
                std::snprintf(valStr, sizeof(valStr), "+%.1f", snapped);
        } else if (snapped < -0.02f) {
            if (std::fabs(snapped - std::round(snapped)) < 0.02f)
                std::snprintf(valStr, sizeof(valStr), "%d", (int)std::lround(snapped));
            else
                std::snprintf(valStr, sizeof(valStr), "%.1f", snapped);
        }
    }

    if (locked) {
        DrawBox(hdc, tx1, ty1, tx2, ty2, Col::LOCK_TRACK, Col::GRID);
        FillRectCol(hdc, px - 2, ty1 - 1, px + 3, ty2 + 1, Col::LOCK_THUMB);
        DrawBox(hdc, capL1, ty1, capL2, ty2, Col::LOCK_CAP, Col::GRID);
        DrawTriangleArrow(hdc, capL1 + 6, yMid, -1, Col::LOCK_ARROW);
        DrawCenteredUtf8(hdc, valX1, valX2, yT, valStr, g_app.fnt8, Col::LOCK_TEXT);
        DrawBox(hdc, capR1, ty1, capR2, ty2, Col::LOCK_CAP, Col::GRID);
        DrawTriangleArrow(hdc, capR1 + 5, yMid, 1, Col::LOCK_ARROW);
        return;
    }

    bool isDrag = (g_app.draggingSliderIdx == sIdx);
    COLORREF bCol = isDrag ? Col::SLIDER_ACC : (editable ? Col::BORDER : Col::GRID);
    DrawBox(hdc, tx1, ty1, tx2, ty2, Col::TRACK_BLOCK, bCol);

    float cMin = std::max(-1.0f, std::min(1.0f, st.minBound));
    float cMax = std::max(cMin, std::min(1.0f, st.maxBound));
    int xMin = tx1 + 1 + (int)std::lround(((cMin + 1.0f) * 0.5f) * (tw - 2));
    int xMax = tx1 + 1 + (int)std::lround(((cMax + 1.0f) * 0.5f) * (tw - 2));
    if (xMax > xMin) FillRectCol(hdc, xMin, ty1 + 1, xMax, ty2 - 1, Col::TRACK_AVAIL);

    COLORREF valCol = Col::TEXT;
    if (snapped > 0.02f) {
        FillRectCol(hdc, tMid + 1, ty1 + 1, px, ty2 - 1, Col::SLIDER_POS);
        valCol = Col::SLIDER_POS;
    } else if (snapped < -0.02f) {
        FillRectCol(hdc, px, ty1 + 1, tMid, ty2 - 1, Col::SLIDER_NEG);
        valCol = Col::SLIDER_NEG;
    }

    for (int step = -8; step <= 8; step += 2) {
        if (step == 0) continue;
        int sx = tMid + (int)std::lround((step / 10.0f) * (tw / 2.0f - 1.0f));
        if (sx > xMin && sx < xMax) DrawLine(hdc, sx, ty1 + 1, sx, ty2 - 1, Col::TRACK_TICK);
    }
    if (cMin > -0.99f) DrawLine(hdc, xMin, ty1 + 1, xMin, ty2 - 1, Col::TRACK_EDGE);
    if (cMax <  0.99f) DrawLine(hdc, xMax - 1, ty1 + 1, xMax - 1, ty2 - 1, Col::TRACK_EDGE);
    DrawLine(hdc, tMid, ty1 - 1, tMid, ty2 + 1, Col::TRACK_ZERO);
    FillRectCol(hdc, px - 2, ty1 - 1, px + 3, ty2 + 1, isDrag ? Col::SLIDER_ACC : Col::TEXT);

    DrawBox(hdc, capL1, ty1, capL2, ty2, Col::CAP_BG, bCol);
    DrawTriangleArrow(hdc, capL1 + 6, yMid, -1, Col::CAP_ARROW);
    DrawCenteredUtf8(hdc, valX1, valX2, yT, valStr, g_app.fnt8B, valCol);
    DrawBox(hdc, capR1, ty1, capR2, ty2, Col::CAP_BG, bCol);
    DrawTriangleArrow(hdc, capR1 + 5, yMid, 1, Col::CAP_ARROW);

    if (editable) {
        g_app.sliderHits.push_back({ sIdx, def.hash, capL1, capL2, tx1, tx2, capR1, capR2, y, y + rowH });
    }
}

static std::string FormatSculptSlot(int slotIdx, bool compact) {
    if (g_app.shmCopy.autosculptBasePtr == 0) return "";
    std::string out;
    for (int z = 0; z < 10; ++z) {
        int pct = (int)std::floor(g_app.shmCopy.autosculptZones[slotIdx][z] * 100.0f + 0.5f);
        if (pct != 0) {
            if (!out.empty()) out += compact ? " " : "   ";
            char b[24];
            std::snprintf(b, sizeof(b), compact ? "Z%d:%d%%" : "Z%d: %d%%", z + 1, pct);
            out += b;
        }
    }
    return out;
}

static void PaintTabTuning(HDC hdc, int x0, int y0, int W, int H) {
    int xMid = x0 + W / 2;
    int sepY = y0 + H - 36;
    DrawLine(hdc, xMid, y0 + 6, xMid, sepY - 6, Col::GRID);

    // Left: Suspension (0..14) — spacious 24px rows
    DrawCenteredUtf8(hdc, x0 + 8, xMid - 6, y0 + 6, "ПОДВЕСКА", g_app.fnt8B, Col::NUM);
    int yL = y0 + 26;
    for (int i = 0; i < 15; ++i) {
        DrawSliderRow(hdc, x0 + 16, yL, 24, i);
        yL += 24;
    }

    // Right: Engine (15..19), Drivetrain (20..26), Brakes (27..29) — spacious 21px rows
    int xR = xMid + 14, yR = y0 + 6;
    DrawCenteredUtf8(hdc, xR, x0 + W - 12, yR, "ДВИГАТЕЛЬ", g_app.fnt8B, Col::NUM); yR += 18;
    for (int i = 15; i < 20; ++i) { DrawSliderRow(hdc, xR, yR, 21, i); yR += 21; }
    yR += 8;
    DrawCenteredUtf8(hdc, xR, x0 + W - 12, yR, "ТРАНСМИССИЯ", g_app.fnt8B, Col::NUM); yR += 18;
    for (int i = 20; i < 27; ++i) { DrawSliderRow(hdc, xR, yR, 21, i); yR += 21; }
    yR += 8;
    DrawCenteredUtf8(hdc, xR, x0 + W - 12, yR, "ТОРМОЗА", g_app.fnt8B, Col::NUM); yR += 18;
    for (int i = 27; i < 30; ++i) { DrawSliderRow(hdc, xR, yR, 21, i); yR += 21; }

    // Clean footer: controls hint + Revert & Reset
    DrawLine(hdc, x0 + 10, sepY, x0 + W - 10, sepY, Col::BORDER);
    DrawClippedUtf8(hdc, x0 + 14, sepY + 10, x0 + W - 210, y0 + H - 4,
                    "Шаг: ±0.5 (с Shift: ±1.0)  ·  Колесо мыши по ползунку  ·  ПКМ = сброс в 0",
                    g_app.fnt8, Col::DIM);
    DrawButton(hdc, BTN_SLIDERS_REVERT, x0 + W - 196, sepY + 6, x0 + W - 110, y0 + H - 6, "Откат", Col::SLIDER_ACC, Col::SLIDER_ACC, g_app.fnt8B);
    DrawButton(hdc, BTN_RESET_SLIDERS,  x0 + W - 104, sepY + 6, x0 + W - 12,  y0 + H - 6, "Сброс в 0", Col::SLIDER_NEG, Col::TEXT, g_app.fnt8B);
}

static void PaintTabEdit(HDC hdc, int x0, int y0, int W, int H) {
    // Верх: [Слева: 10 слотов Перфоманс / Визуал] | [Справа: Каталог вариантов]
    int leftX1 = x0 + 12, leftX2 = x0 + 308;
    int rightX1 = leftX2 + 8, rightX2 = x0 + W - 12;
    int topY = y0 + 6, topBotY = y0 + 266;

    // 1. Левая панель: 10 слотов (Перфоманс 0..6 и Визуал/Аэро 7..9)
    DrawBox(hdc, leftX1, topY, leftX2, topBotY, Col::BG, Col::BORDER);
    DrawBox(hdc, leftX1, topY, leftX2, topY + 18, Col::ROW_B, Col::BORDER);
    DrawTextUtf8(hdc, leftX1 + 8, topY + 3, "ПЕРФОМАНС", g_app.fnt7B, Col::SLIDER_POS);

    int ySlot = topY + 20;
    for (int r = 0; r < NUM_INSPECT_SLOTS; ++r) {
        if (r == 7) {
            DrawBox(hdc, leftX1, ySlot + 1, leftX2, ySlot + 19, Col::ROW_B, Col::BORDER);
            DrawTextUtf8(hdc, leftX1 + 8, ySlot + 4, "ВИЗУАЛ / АЭРО", g_app.fnt7B, Col::SLIDER_ACC);
            ySlot += 21;
        }
        const DetailRowView& it = g_app.detailRows[r];
        bool isSel = (r == g_app.selectedDetailRow);
        DrawBox(hdc, leftX1 + 2, ySlot, leftX2 - 2, ySlot + 20,
                isSel ? Col::ROW_SEL : ((r % 2 == 0) ? Col::ROW_A : Col::ROW_B),
                isSel ? Col::NUM : Col::GRID);
        DrawTextUtf8(hdc, leftX1 + 8, ySlot + 3, it.name, isSel ? g_app.fnt8B : g_app.fnt8, Col::TEXT);
        std::string stTxt = it.stageName + " (" + std::to_string(it.idx) + "/" + std::to_string(it.mCount) + ")";
        DrawClippedUtf8(hdc, leftX1 + 118, ySlot + 3, leftX2 - 6, ySlot + 18, stTxt,
                        it.idx > 0 ? g_app.fnt8B : g_app.fnt8, it.idx > 0 ? Col::SCULPT_VAL : Col::DIM);
        ySlot += 22;
    }

    // 2. Правая панель: кликабельный каталог вариантов выбранного слота
    const DetailRowView& sel = g_app.detailRows[g_app.selectedDetailRow];
    const ShmInspectSlotCatalog& sc = g_app.shmCopy.inspectSlots[g_app.selectedDetailRow];
    std::string canonH = ProStreetMeta::canonicalCarHash(g_app.shmCopy.baseHash);
    bool hasLiveCat = (std::strcmp(g_app.shmCopy.catalogCarHash, canonH.c_str()) == 0) && (sc.meta.w1 != 0) && (sc.meta.mCount > 0);
    int totalItems = (int)sel.mCount;
    int selectedTarget = (g_app.browseIdx >= 0 && g_app.browseIdx < totalItems) ? g_app.browseIdx : (int)sel.idx;

    DrawBox(hdc, rightX1, topY, rightX2, topBotY, Col::BG, Col::BORDER);
    DrawBox(hdc, rightX1, topY, rightX2, topY + 20, Col::ROW_B, Col::BORDER);
    char rHdr[128];
    std::snprintf(rHdr, sizeof(rHdr), "Каталог: %s (%d шт.) — кликни для выбора и совпадений", sel.name.c_str(), totalItems);
    DrawClippedUtf8(hdc, rightX1 + 8, topY + 3, rightX2 - 60, topY + 18, rHdr, g_app.fnt8B, Col::NUM);

    const int visRows = 11;
    g_app.scrollInstallList = std::max(0, std::min(g_app.scrollInstallList, std::max(0, totalItems - visRows)));
    if (totalItems > visRows) {
        DrawButton(hdc, BTN_INST_LIST_UP, rightX2 - 54, topY + 1, rightX2 - 30, topY + 19, "▲", Col::BORDER, g_app.scrollInstallList > 0 ? Col::TEXT : Col::DIM, g_app.fnt7B);
        DrawButton(hdc, BTN_INST_LIST_DN, rightX2 - 27, topY + 1, rightX2 - 4,  topY + 19, "▼", Col::BORDER, (g_app.scrollInstallList + visRows < totalItems) ? Col::TEXT : Col::DIM, g_app.fnt7B);
    }

    int yItem = topY + 23;
    if (totalItems == 0) {
        DrawTextUtf8(hdc, rightX1 + 10, yItem + 8, "Нет данных каталога для этого слота", g_app.fnt8, Col::DIM);
    } else {
        const ProfileCarEntry* dbCar = g_app.dbs.getProfileCar(g_app.shmCopy.baseHash);
        const ProfileSlotData* dbSlot = nullptr;
        if (dbCar) {
            auto its = dbCar->slots.find(sel.key);
            if (its != dbCar->slots.end()) dbSlot = &its->second;
        }
        for (int k = g_app.scrollInstallList; k < std::min(totalItems, g_app.scrollInstallList + visRows); ++k) {
            bool isInstalled = ((uint32_t)k == sel.idx);
            bool isChosen    = (k == selectedTarget);
            COLORREF bg = isChosen ? Col::ROW_SEL : ((k % 2 == 0) ? Col::ROW_A : Col::ROW_B);
            COLORREF bd = isChosen ? Col::SLIDER_ACC : (isInstalled ? Col::SLIDER_POS : Col::GRID);
            DrawBox(hdc, rightX1 + 3, yItem, rightX2 - 3, yItem + 20, bg, bd);

            std::string stN = "—", brN = "—", phN = "—";
            bool rawBr = false;
            if (hasLiveCat && k < MAX_PART_ITEMS) {
                const ShmPartItem& pi = sc.items[k];
                auto dec = ProStreetMeta::decodeStageAndBrand(
                    sel.slotNum, (uint32_t)k, sel.mCount,
                    pi.hasMeta3EF != 0, pi.exactStage, pi.cfgInStage, pi.brandHash, &g_app.dbs.profBrandNames
                );
                stN = dec.stageName; brN = dec.brandName; rawBr = dec.isRawBrand;
                if (pi.hasPhys) phN = ProStreetMeta::toHex8(pi.physKey);
                std::string tmpBh = dec.brandHash;
                g_app.enrichPartDisplayFromDb(dbSlot, k, stN, brN, tmpBh, rawBr, &phN);
            } else if (dbSlot) {
                auto iti = dbSlot->items.find(k);
                if (iti != dbSlot->items.end()) {
                    stN = iti->second.stage; brN = iti->second.brand;
                    rawBr = ProStreetMeta::isRawHex8(brN);
                    if (!iti->second.phys.empty()) phN = iti->second.phys;
                }
            }

            char idxStr[16]; std::snprintf(idxStr, sizeof(idxStr), "#%02d", k);
            DrawTextUtf8(hdc, rightX1 + 8, yItem + 3, idxStr, g_app.fnt8B, isChosen ? Col::SLIDER_ACC : Col::DIM);
            if (isInstalled) {
                DrawTextUtf8(hdc, rightX1 + 36, yItem + 3, "[УСТ]", g_app.fnt7B, Col::SLIDER_POS);
            }
            DrawStageBrandText(hdc, rightX1 + 76, yItem + 3, stN + " — ", brN, "", rawBr, isChosen || isInstalled,
                               isInstalled ? Col::SLIDER_POS : Col::TEXT, rightX2 - 92);
            DrawTextUtf8(hdc, rightX2 - 86, yItem + 3, phN, g_app.fnt8, (phN != "—") ? Col::NUM : Col::DIM);
            yItem += 21;
        }
    }

    // 3. Средняя полоса: выбранная деталь + кнопка [Установить]
    int yBar = topBotY + 5, barH = 26;
    DrawBox(hdc, x0 + 12, yBar, x0 + W - 12, yBar + barH, Col::HEADER_BG, Col::BORDER);
    bool inRace   = (g_app.shmCopy.ctxMode == CTX_RACEDAY_PLAY);
    bool canInst  = (g_app.bridge.isConnected() && g_app.shmCopy.activeBpAddr != 0 && !inRace && totalItems > 0 && selectedTarget >= 0 && selectedTarget < totalItems);
    bool isChanged = (selectedTarget != (int)sel.idx);

    char preH[128], sufH[128];
    std::snprintf(preH, sizeof(preH), "%s: %s — ", sel.name.c_str(), sel.stageName.c_str());
    std::snprintf(sufH, sizeof(sufH), "  |  phys=%s  |  brand=%s",
                  sel.hasPhys ? sel.physHex.c_str() : "—",
                  !sel.brandHash.empty() ? sel.brandHash.c_str() : "—");
    bool isPrevOn = (g_app.shmCopy.previewActive != 0);
    int textRightX = isPrevOn ? (x0 + W - 310) : (x0 + W - 216);
    DrawStageBrandText(hdc, x0 + 18, yBar + 6, preH, sel.brandName, sufH, sel.isRawBrand, true, Col::NUM, textRightX);

    if (isPrevOn) {
        DrawButton(hdc, BTN_PREVIEW_CLEAR, x0 + W - 304, yBar + 2, x0 + W - 214, yBar + barH - 2,
                   "× Предпросмотр", Col::SLIDER_ACC, Col::SLIDER_ACC, g_app.fnt7B);
    }
    DrawButton(hdc, BTN_PART_INSTALL, x0 + W - 208, yBar + 2, x0 + W - 15, yBar + barH - 2,
               inRace ? "Недоступно в заезде" : (isChanged ? "Установить выбранную деталь" : "Переустановить текущую"),
               canInst ? (isChanged ? Col::SLIDER_POS : Col::NUM) : Col::DIM,
               canInst ? Col::TEXT : Col::DIM, g_app.fnt8B);

    // 4. Нижняя часть: два прокручиваемых списка совпадений для выбранной детали
    int yBox = yBar + barH + 5, yEnd = y0 + H - 6, mid = x0 + W / 2;
    const int pageRows = std::max(6, (yEnd - (yBox + 24)) / 16);

    // Слева: совпадает phys key
    DrawBox(hdc, x0 + 12, yBox, mid - 4, yEnd, Col::BG, Col::BORDER);
    DrawBox(hdc, x0 + 12, yBox, mid - 4, yBox + 20, Col::ROW_B, Col::BORDER);
    int nSame = (int)sel.samePhys.size();
    g_app.scrollSame = std::max(0, std::min(g_app.scrollSame, std::max(0, nSame - pageRows)));
    char hSame[96];
    if (nSame > pageRows)
        std::snprintf(hSame, sizeof(hSame), "Совпадает phys key (%d авто) [%d–%d]", nSame, g_app.scrollSame + 1, std::min(nSame, g_app.scrollSame + pageRows));
    else
        std::snprintf(hSame, sizeof(hSame), "Совпадает phys key (%d авто)", nSame);
    DrawTextUtf8(hdc, x0 + 18, yBox + 3, hSame, g_app.fnt8B, Col::SLIDER_POS);
    if (nSame > pageRows) {
        DrawButton(hdc, BTN_SAME_UP, mid - 54, yBox + 1, mid - 32, yBox + 19, "▲", Col::BORDER, g_app.scrollSame > 0 ? Col::TEXT : Col::DIM, g_app.fnt7B);
        DrawButton(hdc, BTN_SAME_DN, mid - 29, yBox + 1, mid - 7,  yBox + 19, "▼", Col::BORDER, (g_app.scrollSame + pageRows < nSame) ? Col::TEXT : Col::DIM, g_app.fnt7B);
    }
    int yL = yBox + 24;
    if (nSame == 0) {
        DrawTextUtf8(hdc, x0 + 18, yL, "У других авто такой же phys key не найден", g_app.fnt8, Col::DIM);
    } else {
        for (int i = g_app.scrollSame; i < std::min(nSame, g_app.scrollSame + pageRows); ++i) {
            const auto& m = sel.samePhys[i];
            std::string pre = std::to_string(i + 1) + ". " + m.carName + " — " + m.stage + " — ";
            std::string suf = (m.cnt > 1) ? (" (" + std::to_string(m.cnt) + "x)") : "";
            DrawStageBrandText(hdc, x0 + 18, yL, pre, m.brand, suf, m.isRawBrand, false, Col::TEXT, mid - 10);
            yL += 16;
        }
    }

    // Справа: только brandHash, ≠ phys
    DrawBox(hdc, mid + 4, yBox, x0 + W - 12, yEnd, Col::BG, Col::BORDER);
    DrawBox(hdc, mid + 4, yBox, x0 + W - 12, yBox + 20, Col::ROW_B, Col::BORDER);
    int nDiff = (int)sel.diffPhys.size();
    g_app.scrollDiff = std::max(0, std::min(g_app.scrollDiff, std::max(0, nDiff - pageRows)));
    char hDiff[96];
    if (nDiff > pageRows)
        std::snprintf(hDiff, sizeof(hDiff), "Только brandHash, ≠ phys (%d) [%d–%d]", nDiff, g_app.scrollDiff + 1, std::min(nDiff, g_app.scrollDiff + pageRows));
    else
        std::snprintf(hDiff, sizeof(hDiff), "Только brandHash, ≠ phys (%d авто)", nDiff);
    DrawTextUtf8(hdc, mid + 10, yBox + 3, hDiff, g_app.fnt8B, Col::SLIDER_ACC);
    if (nDiff > pageRows) {
        DrawButton(hdc, BTN_DIFF_UP, x0 + W - 62, yBox + 1, x0 + W - 40, yBox + 19, "▲", Col::BORDER, g_app.scrollDiff > 0 ? Col::TEXT : Col::DIM, g_app.fnt7B);
        DrawButton(hdc, BTN_DIFF_DN, x0 + W - 37, yBox + 1, x0 + W - 16, yBox + 19, "▼", Col::BORDER, (g_app.scrollDiff + pageRows < nDiff) ? Col::TEXT : Col::DIM, g_app.fnt7B);
    }
    int yR = yBox + 24;
    if (nDiff == 0) {
        DrawTextUtf8(hdc, mid + 10, yR, "Расхождений (тот же этап+бренд, другой phys) нет", g_app.fnt8, Col::DIM);
    } else {
        for (int i = g_app.scrollDiff; i < std::min(nDiff, g_app.scrollDiff + pageRows); ++i) {
            const auto& m = sel.diffPhys[i];
            std::string ln = std::to_string(i + 1) + ". " + m.carName + "  [phys=" + m.phys + "]";
            DrawClippedUtf8(hdc, mid + 10, yR, x0 + W - 16, yR + 16, ln, g_app.fnt8, Col::SCULPT_VAL);
            yR += 16;
        }
    }
}

static void PaintTabFormulas(HDC hdc, int x0, int y0, int W, int H) {
    bool has    = g_app.bridge.isConnected() && g_app.shmCopy.hasValidSnap != 0;
    bool isPrev = has && (g_app.shmCopy.previewActive != 0);
    const float* c = g_app.shmCopy.curVals;
    const float* p = g_app.shmCopy.previewVals;
    uint32_t rawMode = g_app.shmCopy.carMode;
    auto mm = GetModeMeta(rawMode);

    auto fmtTime = [](float sec) -> std::string {
        if (sec <= 0.0f) return "—";
        int mins = static_cast<int>(sec) / 60;
        float rem = sec - mins * 60.0f;
        char b[48];
        if (mins > 0) std::snprintf(b, sizeof(b), "%d:%05.2f  (%.2f с)", mins, rem, sec);
        else          std::snprintf(b, sizeof(b), "%.2f с", sec);
        return b;
    };

    // 1. Верхняя полоса выбора трассы из базы сплайнов
    int barY = y0 + 6, barH = 28;
    DrawBox(hdc, x0 + 12, barY, x0 + W - 12, barY + barH, Col::HEADER_BG, Col::BORDER);
    const auto& tracks = g_app.dbs.splineDB.tracks;
    int nTr = static_cast<int>(tracks.size());
    if (nTr > 0) {
        g_app.selectedSplineIdx = std::max(0, std::min(g_app.selectedSplineIdx, nTr - 1));
        if (g_app.lastSyncedSplineIdx != g_app.selectedSplineIdx) {
            g_app.syncSplineParams();
        }
    }

    DrawTextUtf8(hdc, x0 + 18, barY + 7, "Трасса (сплайн):", g_app.fnt8B, Col::DIM);
    DrawButton(hdc, BTN_SPLINE_PREV, x0 + 124, barY + 3, x0 + 148, barY + barH - 3, "◄", Col::BORDER, nTr > 1 ? Col::TEXT : Col::DIM, g_app.fnt7B);
    DrawButton(hdc, BTN_SPLINE_NEXT, x0 + 151, barY + 3, x0 + 175, barY + barH - 3, "►", Col::BORDER, nTr > 1 ? Col::TEXT : Col::DIM, g_app.fnt7B);

    bool trIsGrip = (nTr > 0) && tracks[g_app.selectedSplineIdx].isGripLike();
    int  effLaps  = trIsGrip ? std::max(1, g_app.calcLaps) : ((nTr > 0) ? tracks[g_app.selectedSplineIdx].laps : 1);
    int  effMode  = trIsGrip ? (g_app.calcTimeAttack ? 12 : 6) : -1;

    bool hasRB = has && (g_app.shmCopy.hasRatingBounds != 0);
    float rVMin = g_app.shmCopy.ratingVMin;
    float rVMax = g_app.shmCopy.ratingVMax;
    float rVCur = (has && g_app.shmCopy.ratingVCur > 0.0f) ? g_app.shmCopy.ratingVCur : -1.0f;
    std::string bhStr(g_app.shmCopy.baseHash);
    bool isCcx = (bhStr == "B549BBCC" || bhStr == "b549bbcc");

    SplineSimResult simCur, simPrev;
    if (has && nTr > 0) {
        const auto& tr = tracks[g_app.selectedSplineIdx];
        simCur = tr.simulate(c, rawMode, trIsGrip ? effLaps : 0, effMode, hasRB, rVMin, rVMax, isCcx, rVCur);
        if (isPrev) simPrev = tr.simulate(p, rawMode, trIsGrip ? effLaps : 0, effMode, hasRB, rVMin, rVMax, isCcx, -1.0f);
    }

    char trTitle[256];
    if (nTr > 0) {
        const auto& tr = tracks[g_app.selectedSplineIdx];
        float oneLapKm = (tr.laps > 0) ? (tr.distEngineM / (1000.0f * static_cast<float>(tr.laps))) : (tr.distEngineM / 1000.0f);
        float shownKm  = trIsGrip ? (oneLapKm * static_cast<float>(effLaps)) : (tr.distEngineM / 1000.0f);
        const std::string& shownName = !tr.displayName.empty() ? tr.displayName : tr.trackName;
        std::snprintf(trTitle, sizeof(trTitle), "%s  [%s | %d кр. | %.2f км]  (%d/%d)",
                      shownName.c_str(), tr.modeLabel(trIsGrip && g_app.calcTimeAttack), effLaps, shownKm,
                      g_app.selectedSplineIdx + 1, nTr);
    } else {
        std::snprintf(trTitle, sizeof(trTitle), "База сплайнов пуста — положи db_*.txt в папку splines\\");
    }
    DrawClippedUtf8(hdc, x0 + 184, barY + 5, x0 + W - 172, barY + barH - 4, trTitle, g_app.fnt9B, nTr > 0 ? Col::NUM : Col::SLIDER_ACC);
    DrawButton(hdc, BTN_SPLINE_DIR, x0 + W - 166, barY + 3, x0 + W - 16, barY + barH - 3, "Папка splines...", Col::BORDER, Col::TEXT, g_app.fnt8B);

    // 2. Две основные карточки: Слева — Рекомендуемое время по сплайну, Справа — Физические инварианты P1..P7
    int cardY = barY + barH + 8;
    int cardEndY = y0 + H - 40;
    int midX = x0 + (W * 54) / 100;

    // --- ЛЕВАЯ КАРТОЧКА: Рекомендуемое время T_rec ---
    DrawBox(hdc, x0 + 12, cardY, midX - 5, cardEndY, Col::BG, Col::BORDER);
    DrawBox(hdc, x0 + 12, cardY, midX - 5, cardY + 22, Col::ROW_B, Col::BORDER);
    DrawTextUtf8(hdc, x0 + 20, cardY + 4, "РЕКОМЕНДУЕМОЕ ВРЕМЯ ПО СПЛАЙНУ ТРАССЫ", g_app.fnt8B, Col::SLIDER_POS);

    int yL = cardY + 28;
    if (nTr > 0 && trIsGrip) {
        // Панель параметров Грипа: ввод числа кругов + чекбокс Time Attack
        DrawBox(hdc, x0 + 18, yL, midX - 11, yL + 26, Col::ROW_B, Col::BORDER);
        DrawTextUtf8(hdc, x0 + 26, yL + 6, "Круги:", g_app.fnt8B, Col::DIM);
        DrawButton(hdc, BTN_SPLINE_LAPS_DEC, x0 + 74, yL + 3, x0 + 96, yL + 23, "−", Col::BORDER, g_app.calcLaps > 1 ? Col::TEXT : Col::DIM, g_app.fnt8B);
        std::string lapTxt = g_app.editingLaps ? (g_app.lapsEditBuf + "|") : std::to_string(g_app.calcLaps);
        DrawButton(hdc, BTN_SPLINE_LAPS_EDIT, x0 + 99, yL + 3, x0 + 143, yL + 23, lapTxt.c_str(),
                   g_app.editingLaps ? Col::NUM : Col::BORDER,
                   g_app.editingLaps ? Col::NUM : Col::TEXT, g_app.fnt9B);
        DrawButton(hdc, BTN_SPLINE_LAPS_INC, x0 + 146, yL + 3, x0 + 168, yL + 23, "+", Col::BORDER, g_app.calcLaps < 99 ? Col::TEXT : Col::DIM, g_app.fnt8B);

        const char* taLbl = g_app.calcTimeAttack ? "[✓] Time Attack" : "[  ] Time Attack";
        DrawButton(hdc, BTN_SPLINE_TA_TOGGLE, x0 + 184, yL + 3, x0 + 314, yL + 23, taLbl,
                   g_app.calcTimeAttack ? Col::SLIDER_POS : Col::BORDER,
                   g_app.calcTimeAttack ? Col::SLIDER_POS : Col::DIM, g_app.fnt8B);
        if (g_app.editingLaps) {
            DrawTextUtf8(hdc, x0 + 322, yL + 6, "Enter", g_app.fnt7B, Col::NUM);
        }
        yL += 32;
    }
    if (nTr == 0) {
        DrawTextUtf8(hdc, x0 + 22, yL,      "Файлы сплайнов (*.txt) не найдены.", g_app.fnt9B, Col::TEXT);
        DrawTextUtf8(hdc, x0 + 22, yL + 22, "1. Создай папку splines рядом с statsEdps.exe и скопируй туда", g_app.fnt8, Col::DIM);
        DrawTextUtf8(hdc, x0 + 22, yL + 38, "   файлы db_*.txt / GRIP_cfg*.txt / SPEED_cfg*.txt.", g_app.fnt8, Col::DIM);
        DrawTextUtf8(hdc, x0 + 22, yL + 58, "2. Либо нажми кнопку [Папка splines...] сверху и укажи папку.", g_app.fnt8, Col::DIM);
    } else if (!has || !simCur.valid) {
        DrawTextUtf8(hdc, x0 + 22, yL, "Подключи игру и выбери автомобиль — расчёт появится мгновенно.", g_app.fnt8, Col::DIM);
    } else {
        auto kvRow = [&](int y, const char* lbl, const std::string& val, COLORREF vCol, bool bold = false) {
            DrawTextUtf8(hdc, x0 + 22, y, lbl, bold ? g_app.fnt9B : g_app.fnt8, Col::DIM);
            DrawTextUtf8(hdc, x0 + 188, y, val, bold ? g_app.fnt9B : g_app.fnt8B, vCol);
        };

        DrawBox(hdc, x0 + 18, yL, midX - 11, yL + 32, Col::ROW_A, Col::SLIDER_POS);
        DrawTextUtf8(hdc, x0 + 26, yL + 8, "Текущее авто (T_rec):", g_app.fnt9B, Col::TEXT);
        DrawTextUtf8(hdc, x0 + 188, yL + 7, fmtTime(simCur.tRec), g_app.fnt10, Col::SLIDER_POS);
        yL += 40;

        kvRow(yL, "Базовое время (t_base):", fmtTime(simCur.tBase), Col::NUM); yL += 20;
        kvRow(yL, "1-й круг (с места):", fmtTime(simCur.tLap1), Col::TEXT); yL += 18;
        if (simCur.tFlying > 0.01f) {
            kvRow(yL, "Ходовой круг (flying):", fmtTime(simCur.tFlying), Col::TEXT); yL += 18;
        }
        char kBuf[160];
        if (hasRB) {
            std::snprintf(kBuf, sizeof(kBuf), "k_track = %.2f  |  k_car = %.2f (Ratio %.3f; V: %.3f..%.3f%s)",
                          simCur.kTrack, simCur.kCar, simCur.ratio, rVMin, rVMax, isCcx ? ", CCX -15" : "");
        } else {
            std::snprintf(kBuf, sizeof(kBuf), "k_track = %.2f  |  k_car = %.2f (Ratio %.3f%s)",
                          simCur.kTrack, simCur.kCar, simCur.ratio, isCcx ? ", CCX -15" : "");
        }
        DrawClippedUtf8(hdc, x0 + 22, yL + 2, midX - 12, yL + 20, kBuf, g_app.fnt8, Col::DIM);
        yL += 24;

        // Блок предпросмотра не установленной детали
        DrawLine(hdc, x0 + 18, yL, midX - 11, yL, Col::GRID);
        yL += 10;
        if (isPrev && simPrev.valid) {
            float dtRec  = simPrev.tRec  - simCur.tRec;
            float dtBase = simPrev.tBase - simCur.tBase;
            COLORREF dCol = (dtRec < -0.005f) ? Col::SLIDER_POS : ((dtRec > 0.005f) ? Col::SLIDER_NEG : Col::DIM);
            DrawBox(hdc, x0 + 18, yL, midX - 11, yL + 66, Col::ROW_SEL, Col::SLIDER_ACC);
            char pHdr[96];
            std::snprintf(pHdr, sizeof(pHdr), "Предпросмотр детали [%s #%u] (без установки):",
                          INSPECT_SLOT_DEFS[std::min<int>(g_app.shmCopy.previewSlotRow, NUM_INSPECT_SLOTS - 1)].nameUtf8,
                          (unsigned)g_app.shmCopy.previewTargetIdx);
            DrawTextUtf8(hdc, x0 + 26, yL + 5, pHdr, g_app.fnt8B, Col::SLIDER_ACC);
            char dRecBuf[96], dBaseBuf[96];
            std::snprintf(dRecBuf,  sizeof(dRecBuf),  "T_rec:  %s   (%+.2f с)", fmtTime(simPrev.tRec).c_str(), dtRec);
            std::snprintf(dBaseBuf, sizeof(dBaseBuf), "t_base: %s   (%+.2f с)", fmtTime(simPrev.tBase).c_str(), dtBase);
            DrawTextUtf8(hdc, x0 + 26, yL + 24, dRecBuf,  g_app.fnt9B, dCol);
            DrawTextUtf8(hdc, x0 + 26, yL + 44, dBaseBuf, g_app.fnt8,  Col::TEXT);
        } else {
            DrawTextUtf8(hdc, x0 + 22, yL + 4, "Предпросмотр детали: кликни по любой детали в «Редактировании»", g_app.fnt8, Col::DIM);
            DrawTextUtf8(hdc, x0 + 22, yL + 20, "чтобы увидеть ΔT_rec здесь ещё ДО установки детали в игру.", g_app.fnt8, Col::DIM);
        }
    }

    // --- ПРАВАЯ КАРТОЧКА: Физические инварианты P1..P7 и V_top ---
    DrawBox(hdc, midX + 5, cardY, x0 + W - 12, cardEndY, Col::BG, Col::BORDER);
    DrawBox(hdc, midX + 5, cardY, x0 + W - 12, cardY + 22, Col::ROW_B, Col::BORDER);
    DrawTextUtf8(hdc, midX + 13, cardY + 4, "ФИЗИЧЕСКИЕ ИНВАРИАНТЫ ДВИЖКА (P1–P7)", g_app.fnt8B, Col::NUM);

    int yR = cardY + 30;
    auto invRow = [&](const char* name, float curVal, float prevVal, const char* fmt, const char* unit) {
        DrawTextUtf8(hdc, midX + 14, yR, name, g_app.fnt8, Col::DIM);
        if (!has) {
            DrawTextUtf8(hdc, midX + 178, yR, "—", g_app.fnt8, Col::DIM);
        } else {
            char b1[48];
            std::snprintf(b1, sizeof(b1), fmt, curVal);
            std::string s1 = std::string(b1) + unit;
            DrawTextUtf8(hdc, midX + 178, yR, s1, g_app.fnt8B, Col::TEXT);
            if (isPrev) {
                float d = prevVal - curVal;
                if (std::fabs(d) > 1e-6f) {
                    char bd[48];
                    std::snprintf(bd, sizeof(bd), "(%+.4f)", d);
                    DrawTextUtf8(hdc, midX + 286, yR, bd, g_app.fnt8B, d > 0 ? Col::SLIDER_POS : Col::SLIDER_NEG);
                }
            }
        }
        yR += 21;
    };

    float vTopCur  = (has && c[6] > 1e-7f) ? (std::cbrt(std::max(0.0f, c[2]) / c[6]) * 3.6f) : 0.0f;
    float vTopPrev = (isPrev && p[6] > 1e-7f) ? (std::cbrt(std::max(0.0f, p[2]) / p[6]) * 3.6f) : 0.0f;
    float boostCur  = (has && c[2] > 1e-6f) ? ((c[1] / c[2]) - 1.0f) : 0.0f;
    float boostPrev = (isPrev && p[2] > 1e-6f) ? ((p[1] / p[2]) - 1.0f) : 0.0f;

    invRow("P2 (мощн./масса +NOS):", has ? c[1] : 0.0f, isPrev ? p[1] : 0.0f, "%.3f", " Вт/кг");
    invRow("P3 (баз. мощн./масса):", has ? c[2] : 0.0f, isPrev ? p[2] : 0.0f, "%.3f", " Вт/кг");
    invRow("P4 (попер. сцепление):", has ? c[3] : 0.0f, isPrev ? p[3] : 0.0f, "%.4f", "");
    invRow("P5 (прод. сцепление):",  has ? c[4] : 0.0f, isPrev ? p[4] : 0.0f, "%.4f", "");
    invRow("P6 (прижим / масса):",   has ? c[5] : 0.0f, isPrev ? p[5] : 0.0f, "%.6f", "");
    invRow("P7 (драг / масса):",     has ? c[6] : 0.0f, isPrev ? p[6] : 0.0f, "%.6f", "");
    invRow("Рейтинг авто (V):",      has ? c[mm.vIdx] : 0.0f, isPrev ? p[mm.vIdx] : 0.0f, "%.4f", "");
    invRow("TORQUE_BOOST (NOS):",    boostCur, boostPrev, "%.3f", "");
    invRow("Расч. V_top (P3/P7):",   vTopCur, vTopPrev, "%.1f", " км/ч");

    // 3. Нижняя строка: формула итогового расчёта
    int fY = cardEndY + 10;
    DrawFormula(hdc, x0 + 14, fY, {
        FTok::B("Формула:  "),
        FTok::V("T", "rec"), FTok::T(" = "), FTok::V("t", "base"), FTok::T(" − ("),
        FTok::V("k", "track"), FTok::T(" · "), FTok::V("k", "car"), FTok::T(") / "), FTok::N("100"),
        FTok::D("    |    Модель: 1D QSS (круг трения, P1=2.25, P3..P7)")
    });
}
static void PaintBottomPanel(HDC hdc) {
    int x0 = 8, y0 = 455, W = WIN_W - 16, H = WIN_H - y0 - 8;
    int tabH = 26;

    FillRectCol(hdc, x0, y0, x0 + W, y0 + tabH, Col::TAB_STRIP);
    FillRectCol(hdc, x0, y0 + tabH, x0 + W, y0 + H, Col::PANEL_BG);
    DrawLine(hdc, x0, y0 + tabH, x0 + W, y0 + tabH, Col::BORDER);

    struct TabDef { int id; int btnId; const char* title; int x1, x2; };
    TabDef tabs[3] = {
        { 1, BTN_TAB_1, "Тюнинг",          x0 + 6,   x0 + 140 },
        { 2, BTN_TAB_2, "Редактирование",  x0 + 144, x0 + 306 },
        { 3, BTN_TAB_3, "Расчеты",         x0 + 310, x0 + 444 },
    };

    for (const auto& t : tabs) {
        bool act = (g_app.activeTab == t.id);
        int ty = y0 + (act ? 2 : 5);
        FillRectCol(hdc, t.x1, ty, t.x2, y0 + tabH + (act ? 1 : 0), act ? Col::PANEL_BG : Col::TAB_INACT);
        DrawLine(hdc, t.x1, ty, t.x1, y0 + tabH, Col::BORDER);
        DrawLine(hdc, t.x1, ty, t.x2, ty, Col::BORDER);
        DrawLine(hdc, t.x2, ty, t.x2, y0 + tabH, Col::BORDER);
        if (act) {
            DrawLine(hdc, t.x1 + 1, ty + 1, t.x2 - 1, ty + 1, Col::NUM);
            DrawLine(hdc, t.x1 + 1, ty + 2, t.x2 - 1, ty + 2, Col::NUM);
            DrawLine(hdc, t.x1 + 1, y0 + tabH, t.x2 - 1, y0 + tabH, Col::PANEL_BG);
        }
        DrawCenteredUtf8(hdc, t.x1, t.x2, ty + ((y0 + tabH - ty) - 13) / 2, t.title, act ? g_app.fnt9B : g_app.fnt9, act ? Col::TEXT : Col::DIM);
        g_app.buttons.push_back({ t.btnId, { t.x1, y0, t.x2, y0 + tabH } });
    }

    int bodyY = y0 + tabH, bodyH = H - tabH;
    if (g_app.activeTab == 1)      PaintTabTuning(hdc, x0, bodyY, W, bodyH);
    else if (g_app.activeTab == 2) PaintTabEdit(hdc, x0, bodyY, W, bodyH);
    else                           PaintTabFormulas(hdc, x0, bodyY, W, bodyH);

    DrawLine(hdc, x0, y0 + tabH, x0, y0 + H, Col::BORDER);
    DrawLine(hdc, x0 + W - 1, y0 + tabH, x0 + W - 1, y0 + H, Col::BORDER);
    DrawLine(hdc, x0, y0 + H - 1, x0 + W, y0 + H - 1, Col::BORDER);
}

static void RenderAll(HDC hdc, int W, int H) {
    g_app.buttons.clear();
    g_app.sliderHits.clear();
    g_app.sculptHits.clear();
    FillRectCol(hdc, 0, 0, W, H, Col::BG);
    PaintTopPanel(hdc);
    PaintParamTable(hdc);
    PaintBottomPanel(hdc);
}

// ============================================================================
// Actions & Input Handling
// ============================================================================
// halfTicks in [-20..+20], шаг = 0.5 тика (0.05f в нормализованном [-1.0..+1.0])
static void SendSliderHalfTicks(int sIdx, int halfTicks) {
    if (sIdx < 0 || sIdx >= NUM_SLIDERS) return;
    ShmSlider& st = g_app.shmCopy.sliders[sIdx];
    if (st.locked) return;
    int minH = (int)std::ceil(st.minBound * 20.0f - 1e-4f);
    int maxH = (int)std::floor(st.maxBound * 20.0f + 1e-4f);
    halfTicks = std::max(-20, std::min(20, std::max(minH, std::min(maxH, halfTicks))));
    float nv = halfTicks * 0.05f;
    st.value = nv; // instant visual feedback
    g_app.bridge.sendCommand(CMD_SET_SLIDER, SLIDER_DEFS[sIdx].hash, 0, nv, false);
    InvalidateRect(g_app.hwnd, nullptr, FALSE);
}

static void ApplySliderDragAtX(int x) {
    for (const auto& r : g_app.sliderHits) {
        if (r.sliderIdx == g_app.draggingSliderIdx) {
            int w = r.tx2 - r.tx1;
            if (w <= 0) return;
            float frac = std::max(0.0f, std::min(1.0f, float(x - r.tx1) / float(w)));
            bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
            int halfTicks = shift
                ? ((int)std::floor(frac * 20.0f - 10.0f + 0.5f) * 2)
                : (int)std::floor(frac * 40.0f - 20.0f + 0.5f);
            SendSliderHalfTicks(r.sliderIdx, halfTicks);
            return;
        }
    }
}

static void SendAutosculptZone(int slotIdx, int zoneIdx, float newVal, bool deferRecalc = false) {
    if (slotIdx < 0 || slotIdx >= AUTOSCULPT_READ_SLOTS || zoneIdx < 0 || zoneIdx >= 10) return;
    newVal = std::max(0.0f, std::min(1.0f, newVal));
    g_app.shmCopy.autosculptZones[slotIdx][zoneIdx] = newVal;
    uint32_t p2 = static_cast<uint32_t>(zoneIdx) | (deferRecalc ? (1u << 8) : 0u);
    g_app.bridge.sendCommand(CMD_SET_AUTOSCULPT, static_cast<uint32_t>(slotIdx), p2, newVal, false);
    InvalidateRect(g_app.hwnd, nullptr, FALSE);
}

static std::string BuildTuningPresetText() {
    std::string out = "[statsEdps_Tuning]\r\n";
    out += "car=" + std::string(g_app.shmCopy.baseHash) + "\r\n";
    out += "mode=" + std::to_string(g_app.shmCopy.carMode) + "\r\n";
    for (int i = 0; i < NUM_SLIDERS; ++i) {
        char line[96];
        std::snprintf(line, sizeof(line), "S_%08X=%.4f\r\n", SLIDER_DEFS[i].hash, g_app.shmCopy.sliders[i].value);
        out += line;
    }
    if (g_app.shmCopy.autosculptBasePtr != 0) {
        for (int s = 0; s < AUTOSCULPT_READ_SLOTS; ++s) {
            for (int z = 0; z < 10; ++z) {
                float v = g_app.shmCopy.autosculptZones[s][z];
                if (std::fabs(v) > 0.005f) {
                    char line[64];
                    std::snprintf(line, sizeof(line), "AS_%d_%d=%.4f\r\n", s, z, v);
                    out += line;
                }
            }
        }
    }
    return out;
}

static bool ApplyTuningPresetText(const std::string& text, std::string& outMsg) {
    if (!g_app.bridge.isConnected()) { outMsg = "Нет подключения к игре"; return false; }
    std::vector<std::pair<uint32_t, float>> slOps;
    struct AsOp { int s, z; float v; };
    std::vector<AsOp> asOps;

    size_t pos = 0;
    while (pos < text.size()) {
        size_t end = text.find('\n', pos);
        if (end == std::string::npos) end = text.size();
        std::string ln = text.substr(pos, end - pos);
        pos = end + 1;
        while (!ln.empty() && (ln.back() == '\r' || ln.back() == ' ' || ln.back() == '\t')) ln.pop_back();
        if (ln.empty() || ln[0] == '[' || ln[0] == '#' || ln[0] == ';') continue;
        size_t eq = ln.find('=');
        if (eq == std::string::npos) continue;
        std::string k = ln.substr(0, eq), v = ln.substr(eq + 1);
        if (k.size() == 10 && k[0] == 'S' && k[1] == '_') {
            uint32_t h = static_cast<uint32_t>(std::strtoul(k.c_str() + 2, nullptr, 16));
            float fv = std::max(-1.0f, std::min(1.0f, std::strtof(v.c_str(), nullptr)));
            int idx = findSliderIndexByHash(h);
            if (idx >= 0 && g_app.shmCopy.sliders[idx].locked == 0) slOps.emplace_back(h, fv);
        } else if (k.rfind("AS_", 0) == 0) {
            int s = -1, z = -1;
            if (std::sscanf(k.c_str(), "AS_%d_%d", &s, &z) == 2 &&
                s >= 0 && s < AUTOSCULPT_READ_SLOTS && z >= 0 && z < 10) {
                float fv = std::max(0.0f, std::min(1.0f, std::strtof(v.c_str(), nullptr)));
                asOps.push_back({ s, z, fv });
            }
        }
    }
    if (slOps.empty() && asOps.empty()) {
        outMsg = "В пресете не найдено ни одного доступного параметра";
        return false;
    }
    for (size_t i = 0; i < slOps.size(); ++i) {
        bool defer = (i + 1 < slOps.size()) || !asOps.empty();
        g_app.bridge.sendCommand(CMD_SET_SLIDER, slOps[i].first, defer ? 1u : 0u, slOps[i].second, true);
    }
    for (size_t i = 0; i < asOps.size(); ++i) {
        bool defer = (i + 1 < asOps.size());
        uint32_t p2 = static_cast<uint32_t>(asOps[i].z) | (defer ? (1u << 8) : 0u);
        g_app.bridge.sendCommand(CMD_SET_AUTOSCULPT, static_cast<uint32_t>(asOps[i].s), p2, asOps[i].v, true);
    }
    char buf[96];
    std::snprintf(buf, sizeof(buf), "Пресет применён: ползунков %u, Autosculpt %u", (unsigned)slOps.size(), (unsigned)asOps.size());
    outMsg = buf;
    return true;
}

static bool CopyTextToClipboard(HWND hwnd, const std::string& utf8) {
    if (!OpenClipboard(hwnd)) return false;
    EmptyClipboard();
    HGLOBAL hMem = GlobalAlloc(GMEM_MOVEABLE, utf8.size() + 1);
    if (hMem) {
        void* p = GlobalLock(hMem);
        if (p) { std::memcpy(p, utf8.c_str(), utf8.size() + 1); GlobalUnlock(hMem); }
        SetClipboardData(CF_TEXT, hMem);
    }
    CloseClipboard();
    return hMem != nullptr;
}

static std::string ReadTextFromClipboard(HWND hwnd) {
    std::string out;
    if (!OpenClipboard(hwnd)) return out;
    HANDLE hData = GetClipboardData(CF_TEXT);
    if (hData) {
        const char* p = reinterpret_cast<const char*>(GlobalLock(hData));
        if (p) { out = p; GlobalUnlock(hData); }
    }
    CloseClipboard();
    return out;
}

static void HandleButtonClick(int id) {
    switch (id) {
        case BTN_MODE_TOGGLE:
            g_app.useStockDB = !g_app.useStockDB;
            if (!g_app.useStockDB && g_app.shmCopy.hasValidSnap) {
                std::memcpy(g_app.tempInitVals.data(), g_app.shmCopy.curVals, sizeof(float) * 21);
                g_app.hasTempInit = true;
            }
            g_app.statusLine = g_app.useStockDB ? "Статус: Включено сравнение с базой СТОКА." : "Статус: Включено сравнение с временным снимком.";
            break;
        case BTN_TEMP_SNAP:
            g_app.useStockDB = false;
            if (g_app.shmCopy.hasValidSnap) {
                std::memcpy(g_app.tempInitVals.data(), g_app.shmCopy.curVals, sizeof(float) * 21);
                g_app.hasTempInit = true;
            }
            g_app.statusLine = "Статус: Текущие значения зафиксированы как временный эталон.";
            break;
        case BTN_TOPMOST:
            g_app.stayOnTop = !g_app.stayOnTop;
            SetWindowPos(g_app.hwnd, g_app.stayOnTop ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
            break;
        case BTN_KMH:
            g_app.useKmh = !g_app.useKmh;
            break;
        case BTN_BP_RESCAN: {
            std::string msg; bool ok = false;
            if (g_app.bridge.sendCommand(CMD_RESCAN_BP, 0, 0, 0.0f, true, &msg, &ok)) {
                g_app.statusLine = "Статус: " + msg;
            }
            break;
        }
        case BTN_BP_PREV:
        case BTN_BP_NEXT:
        case BTN_BP_AUTO: {
            uint32_t mode = (id == BTN_BP_NEXT) ? 1u : ((id == BTN_BP_PREV) ? 2u : 0u);
            std::string msg; bool ok = false;
            if (g_app.bridge.sendCommand(CMD_CYCLE_BP, mode, 0, 0.0f, true, &msg, &ok)) {
                g_app.statusLine = "Статус: " + msg;
            }
            break;
        }
        case BTN_TAB_1: case BTN_TAB_2: case BTN_TAB_3: case BTN_TAB_4:
            g_app.activeTab = (id - BTN_TAB_1) + 1;
            if (g_app.activeTab == 4) g_app.browseIdx = -1;
            g_app.rebuildDetailRows();
            break;
        case BTN_PART_PREV: {
            const auto& sel = g_app.detailRows[g_app.selectedDetailRow];
            if (sel.mCount > 0) {
                int curI = (g_app.browseIdx >= 0) ? g_app.browseIdx : (int)sel.idx;
                g_app.browseIdx = std::max(0, curI - 1);
                g_app.scrollSame = g_app.scrollDiff = 0;
                g_app.rebuildDetailRows();
            }
            break;
        }
        case BTN_PART_NEXT: {
            const auto& sel = g_app.detailRows[g_app.selectedDetailRow];
            if (sel.mCount > 0) {
                int curI = (g_app.browseIdx >= 0) ? g_app.browseIdx : (int)sel.idx;
                g_app.browseIdx = std::min((int)sel.mCount - 1, curI + 1);
                g_app.scrollSame = g_app.scrollDiff = 0;
                g_app.rebuildDetailRows();
            }
            break;
        }
        case BTN_PART_INSTALL: {
            const auto& sel = g_app.detailRows[g_app.selectedDetailRow];
            uint32_t targetIdx = (g_app.browseIdx >= 0) ? (uint32_t)g_app.browseIdx : sel.idx;
            std::string msg; bool ok = false;
            if (g_app.bridge.sendCommand(CMD_INSTALL_PART, (uint32_t)g_app.selectedDetailRow, targetIdx, 0.0f, true, &msg, &ok)) {
                g_app.flashOk = ok;
                g_app.flashMsg = (ok ? "✓ " : "✗ ") + msg;
                g_app.flashTick = GetTickCount();
                g_app.statusLine = "Статус: " + g_app.flashMsg;
                if (ok) g_app.browseIdx = -1;
            }
            break;
        }
        case BTN_SAME_UP: g_app.scrollSame = std::max(0, g_app.scrollSame - 4); break;
        case BTN_SAME_DN: g_app.scrollSame += 4; break;
        case BTN_DIFF_UP: g_app.scrollDiff = std::max(0, g_app.scrollDiff - 4); break;
        case BTN_DIFF_DN: g_app.scrollDiff += 4; break;
        case BTN_RESET_SLIDERS: {
            std::string msg; bool ok = false;
            if (g_app.bridge.sendCommand(CMD_RESET_SLIDERS, 0, 0, 0.0f, true, &msg, &ok)) {
                g_app.flashOk = ok; g_app.flashMsg = msg; g_app.flashTick = GetTickCount();
                g_app.statusLine = "Статус: " + msg;
            }
            break;
        }
        case BTN_SLIDERS_REVERT: {
            if (!g_app.hasBaseSliders) {
                g_app.flashOk = false; g_app.flashMsg = "Нет базового снимка ползунков"; g_app.flashTick = GetTickCount();
                break;
            }
            std::vector<std::pair<uint32_t, float>> rev;
            for (int i = 0; i < NUM_SLIDERS; ++i) {
                if (g_app.shmCopy.sliders[i].locked == 0 && g_app.shmCopy.sliders[i].editable != 0) {
                    if (std::fabs(g_app.shmCopy.sliders[i].value - g_app.baseSliderVals[i]) > 0.005f) {
                        rev.emplace_back(SLIDER_DEFS[i].hash, g_app.baseSliderVals[i]);
                    }
                }
            }
            for (size_t i = 0; i < rev.size(); ++i) {
                bool defer = (i + 1 < rev.size());
                g_app.bridge.sendCommand(CMD_SET_SLIDER, rev[i].first, defer ? 1u : 0u, rev[i].second, true);
            }
            g_app.flashOk = true;
            g_app.flashMsg = rev.empty() ? "Ползунки уже совпадают с базовыми" : ("Откат выполнен (" + std::to_string(rev.size()) + " шт.)");
            g_app.flashTick = GetTickCount();
            break;
        }
        case BTN_PRESET_COPY: {
            std::string txt = BuildTuningPresetText();
            bool ok = CopyTextToClipboard(g_app.hwnd, txt);
            g_app.flashOk = ok;
            g_app.flashMsg = ok ? "✓ Пресет скопирован в буфер обмена" : "✗ Не удалось открыть буфер обмена";
            g_app.flashTick = GetTickCount();
            break;
        }
        case BTN_PRESET_PASTE: {
            std::string txt = ReadTextFromClipboard(g_app.hwnd);
            std::string msg;
            bool ok = ApplyTuningPresetText(txt, msg);
            g_app.flashOk = ok;
            g_app.flashMsg = (ok ? "✓ " : "✗ ") + msg;
            g_app.flashTick = GetTickCount();
            break;
        }
        case BTN_PRESET_SAVE: {
            wchar_t fBuf[MAX_PATH] = L"tuning_preset.ini";
            OPENFILENAMEW ofn{}; ofn.lStructSize = sizeof(ofn);
            ofn.hwndOwner = g_app.hwnd;
            ofn.lpstrFilter = L"Tuning Preset (*.ini;*.txt)\0*.ini;*.txt\0All Files\0*.*\0";
            ofn.lpstrFile = fBuf; ofn.nMaxFile = MAX_PATH;
            ofn.lpstrDefExt = L"ini";
            ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST;
            if (GetSaveFileNameW(&ofn)) {
                std::ofstream ofs(fBuf, std::ios::binary);
                std::string txt = BuildTuningPresetText();
                if (ofs) { ofs.write(txt.data(), txt.size()); ofs.close(); }
                g_app.flashOk = (bool)ofs;
                g_app.flashMsg = ofs ? "✓ Пресет сохранён в файл" : "✗ Ошибка записи файла";
                g_app.flashTick = GetTickCount();
            }
            break;
        }
        case BTN_PRESET_LOAD: {
            wchar_t fBuf[MAX_PATH] = {};
            OPENFILENAMEW ofn{}; ofn.lStructSize = sizeof(ofn);
            ofn.hwndOwner = g_app.hwnd;
            ofn.lpstrFilter = L"Tuning Preset (*.ini;*.txt)\0*.ini;*.txt\0All Files\0*.*\0";
            ofn.lpstrFile = fBuf; ofn.nMaxFile = MAX_PATH;
            ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
            if (GetOpenFileNameW(&ofn)) {
                std::ifstream ifs(fBuf, std::ios::binary);
                std::string txt((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
                std::string msg;
                bool ok = ApplyTuningPresetText(txt, msg);
                g_app.flashOk = ok;
                g_app.flashMsg = (ok ? "✓ " : "✗ ") + msg;
                g_app.flashTick = GetTickCount();
            }
            break;
        }
        case BTN_SCULPT_TAB_0: case BTN_SCULPT_TAB_1: case BTN_SCULPT_TAB_2:
        case BTN_SCULPT_TAB_3: case BTN_SCULPT_TAB_4: case BTN_SCULPT_TAB_5:
            g_app.activeSculptTab = id - BTN_SCULPT_TAB_0;
            break;
        case BTN_T2_MODE_MATCHES:
            g_app.tab2SubMode = 0;
            g_app.scrollSame = g_app.scrollDiff = 0;
            break;
        case BTN_T2_MODE_INSTALL:
            g_app.tab2SubMode = 1;
            g_app.scrollInstallList = 0;
            break;
        case BTN_INST_LIST_UP:
            g_app.scrollInstallList = std::max(0, g_app.scrollInstallList - 5);
            break;
        case BTN_INST_LIST_DN:
            g_app.scrollInstallList += 5;
            break;
        case BTN_GARAGE_PREV:
        case BTN_GARAGE_NEXT: {
            uint32_t cnt = g_app.shmCopy.garageCarCount;
            if (cnt > 0) {
                int curG = g_app.shmCopy.selectedGarageIdx;
                if (curG < 0 || curG >= (int)cnt) curG = 0;
                uint32_t nextG = (id == BTN_GARAGE_NEXT)
                    ? static_cast<uint32_t>((curG + 1) % (int)cnt)
                    : static_cast<uint32_t>((curG - 1 + (int)cnt) % (int)cnt);
                std::string msg; bool ok = false;
                if (g_app.bridge.sendCommand(CMD_SELECT_GARAGE_CAR, nextG, 0u, 0.0f, true, &msg, &ok)) {
                    g_app.flashOk = ok;
                    g_app.flashMsg = (ok ? "✓ " : "✗ ") + msg;
                    g_app.flashTick = GetTickCount();
                    g_app.statusLine = "Статус: " + g_app.flashMsg;
                    g_app.browseIdx = -1;
                    g_app.hasBaseSliders = false;
                }
            }
            break;
        }
        case BTN_GARAGE_AUTO: {
            std::string msg; bool ok = false;
            if (g_app.bridge.sendCommand(CMD_SELECT_GARAGE_CAR, 0u, 1u, 0.0f, true, &msg, &ok)) {
                g_app.flashOk = ok;
                g_app.flashMsg = (ok ? "✓ " : "✗ ") + msg;
                g_app.flashTick = GetTickCount();
                g_app.statusLine = "Статус: " + g_app.flashMsg;
                g_app.browseIdx = -1;
                g_app.hasBaseSliders = false;
            }
            break;
        }
        case BTN_PREVIEW_CLEAR: {
            std::string msg; bool ok = false;
            g_app.bridge.sendCommand(CMD_PREVIEW_PART, 0u, 0xFFFFFFFFu, 0.0f, true, &msg, &ok);
            g_app.browseIdx = -1;
            g_app.rebuildDetailRows();
            break;
        }
        case BTN_SPLINE_PREV:
        case BTN_SPLINE_NEXT: {
            int nTr = static_cast<int>(g_app.dbs.splineDB.tracks.size());
            if (nTr > 1) {
                g_app.selectedSplineIdx = (id == BTN_SPLINE_NEXT)
                    ? ((g_app.selectedSplineIdx + 1) % nTr)
                    : ((g_app.selectedSplineIdx - 1 + nTr) % nTr);
                g_app.syncSplineParams();
            }
            break;
        }
        case BTN_SPLINE_LAPS_DEC: {
            g_app.commitLapsEdit();
            g_app.calcLaps = std::max(1, g_app.calcLaps - 1);
            break;
        }
        case BTN_SPLINE_LAPS_INC: {
            g_app.commitLapsEdit();
            g_app.calcLaps = std::min(99, g_app.calcLaps + 1);
            break;
        }
        case BTN_SPLINE_LAPS_EDIT: {
            g_app.editingLaps = true;
            g_app.lapsEditBuf.clear();
            break;
        }
        case BTN_SPLINE_TA_TOGGLE: {
            g_app.commitLapsEdit();
            g_app.calcTimeAttack = !g_app.calcTimeAttack;
            break;
        }
        case BTN_SPLINE_DIR: {
            BROWSEINFOW bi{};
            bi.hwndOwner = g_app.hwnd;
            bi.lpszTitle = L"Выбери папку с файлами базы сплайнов (db_*.txt)";
            bi.ulFlags   = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
            LPITEMIDLIST pidl = SHBrowseForFolderW(&bi);
            if (pidl) {
                wchar_t pathBuf[MAX_PATH] = {};
                if (SHGetPathFromIDListW(pidl, pathBuf)) {
                    g_app.dbs.splinesDir = WideToUtf8(pathBuf);
                    int loaded = g_app.dbs.splineDB.loadFromDir(g_app.dbs.splinesDir);
                    g_app.dbs.saveConfig();
                    g_app.selectedSplineIdx = 0;
                    g_app.syncSplineParams();
                    g_app.flashOk = (loaded > 0);
                    g_app.flashMsg = (loaded > 0)
                        ? ("✓ Загружено трасс из сплайнов: " + std::to_string(loaded))
                        : "✗ В выбранной папке не найдено файлов сплайнов (*.txt)";
                    g_app.flashTick = GetTickCount();
                    g_app.statusLine = "Статус: " + g_app.flashMsg;
                }
                CoTaskMemFree(pidl);
            }
            break;
        }
    }
    InvalidateRect(g_app.hwnd, nullptr, FALSE);
}

// ============================================================================
// Win32 Window Procedure & Main Loop
// ============================================================================
static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_CREATE:
            SetTimer(hwnd, 1, 16, nullptr);
            return 0;

        case WM_TIMER: {
            g_app.bridge.tickConnect(g_app.dbs);
            // Fallthrough logic shared via WM_USER+1 wakeup
            SendMessageW(hwnd, WM_USER + 1, 0, 0);
            return 0;
        }
        case WM_USER + 1: {
            bool fastChg = false, catChg = false;
            g_app.bridge.readFastSnapshot(g_app.shmCopy, g_app.lastFastSeq, fastChg);
            g_app.bridge.readCatalogSnapshot(g_app.shmCopy, g_app.lastCatSeq, catChg);

            bool dirty = fastChg || catChg;
            if (fastChg && g_app.shmCopy.baseHash[0] != '\0') {
                std::string bh = g_app.shmCopy.baseHash;
                std::string mk = GetModeMeta(g_app.shmCopy.carMode).key;
                if (bh != g_app.activeBaseHash || mk != g_app.activeModeKey ||
                    (g_app.shmCopy.activeCustRecAddr != 0 && g_app.shmCopy.activeCustRecAddr != g_app.activeCustRecSeen)) {
                    bool carChg = (bh != g_app.activeBaseHash) ||
                                  (g_app.shmCopy.activeCustRecAddr != 0 && g_app.shmCopy.activeCustRecAddr != g_app.activeCustRecSeen);
                    g_app.activeBaseHash = bh;
                    g_app.activeModeKey  = mk;
                    if (g_app.shmCopy.activeCustRecAddr != 0) g_app.activeCustRecSeen = g_app.shmCopy.activeCustRecAddr;
                    g_app.browseIdx = -1;
                    g_app.scrollSame = g_app.scrollDiff = g_app.scrollInstallList = 0;
                    g_app.hasBaseSliders = false;
                    if (carChg && g_app.shmCopy.hasValidSnap) {
                        std::memcpy(g_app.tempInitVals.data(), g_app.shmCopy.curVals, sizeof(float) * 21);
                        g_app.hasTempInit = true;
                    }
                    bool exactM = false;
                    if (g_app.dbs.getStockValsForMode(bh, mk, exactM)) {
                        auto mm = GetModeMeta(g_app.shmCopy.carMode);
                        g_app.statusLine = exactM
                            ? (std::string("Статус: Найдена в базе! Загружен точный сток для режима ") + mm.name + ".")
                            : (std::string("Статус: Модель найдена в базе (загружен базовый сток для ") + mm.name + ").");
                    } else {
                        g_app.statusLine = "Статус: Модели нет в базе стока (используется временный снимок).";
                    }
                }
            }
            if (!g_app.hasBaseSliders && g_app.shmCopy.sliderSource != SLIDER_SRC_NONE) {
                bool anyVal = false;
                for (int i = 0; i < NUM_SLIDERS; ++i) {
                    g_app.baseSliderVals[i] = g_app.shmCopy.sliders[i].value;
                    if (g_app.shmCopy.sliders[i].hasValue) anyVal = true;
                }
                if (anyVal) g_app.hasBaseSliders = true;
            }
            if (dirty) {
                uint64_t dh = 1469598103934665603ULL;
                auto mx = [&](uint32_t v) { dh = (dh ^ v) * 1099511628211ULL; };
                mx(g_app.lastCatSeq); mx(g_app.shmCopy.activeBpAddr);
                mx((uint32_t)g_app.activeTab); mx((uint32_t)g_app.selectedDetailRow); mx((uint32_t)(g_app.browseIdx + 2));
                for (int i = 0; i < NUM_INSPECT_SLOTS; ++i) {
                    mx(g_app.shmCopy.inspectW1[i]); mx(g_app.shmCopy.inspectW2[i]);
                }
                if (catChg || dh != g_app.lastDetailStateHash) {
                    g_app.lastDetailStateHash = dh;
                    g_app.rebuildDetailRows();
                }
                InvalidateRect(hwnd, nullptr, FALSE);
                UpdateWindow(hwnd);
            } else if (!g_app.flashMsg.empty() && (GetTickCount() - g_app.flashTick) >= 4000u) {
                g_app.flashMsg.clear();
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }

        case WM_MOUSEMOVE: {
            int x = GET_X_LPARAM(lParam), y = GET_Y_LPARAM(lParam);
            if (g_app.draggingSliderIdx >= 0) {
                ApplySliderDragAtX(x);
                return 0;
            }
            int newHover = 0;
            POINT pt = { x, y };
            for (const auto& b : g_app.buttons) {
                if (PtInRect(&b.rc, pt)) { newHover = b.id; break; }
            }
            if (newHover != g_app.hoverBtnId) {
                g_app.hoverBtnId = newHover;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }

        case WM_LBUTTONDOWN:
        case WM_RBUTTONDOWN: {
            int x = GET_X_LPARAM(lParam), y = GET_Y_LPARAM(lParam);
            bool isRight = (msg == WM_RBUTTONDOWN);
            POINT pt = { x, y };

            // Check buttons (LMB only)
            if (!isRight) {
                for (const auto& b : g_app.buttons) {
                    if (PtInRect(&b.rc, pt)) {
                        if (g_app.editingLaps && b.id != BTN_SPLINE_LAPS_EDIT) {
                            g_app.commitLapsEdit();
                        }
                        HandleButtonClick(b.id);
                        return 0;
                    }
                }
            }
            if (g_app.editingLaps) {
                g_app.commitLapsEdit();
                InvalidateRect(hwnd, nullptr, FALSE);
            }

            // Tab 1 sliders & Autosculpt zone tiles
            if (g_app.activeTab == 1) {
                bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
                int stepH = shift ? 2 : 1; // 1 = 0.5 шага, 2 = 1.0 шага
                for (const auto& r : g_app.sliderHits) {
                    if (y >= r.y1 && y <= r.y2) {
                        if (!isRight && x >= r.capL1 && x <= r.capL2) {
                            float v = g_app.shmCopy.sliders[r.sliderIdx].value;
                            int curH = (int)std::lround(v * 20.0f);
                            SendSliderHalfTicks(r.sliderIdx, curH - stepH);
                            return 0;
                        }
                        if (!isRight && x >= r.capR1 && x <= r.capR2) {
                            float v = g_app.shmCopy.sliders[r.sliderIdx].value;
                            int curH = (int)std::lround(v * 20.0f);
                            SendSliderHalfTicks(r.sliderIdx, curH + stepH);
                            return 0;
                        }
                        if (x >= r.tx1 && x <= r.tx2) {
                            if (isRight) {
                                SendSliderHalfTicks(r.sliderIdx, 0);
                            } else {
                                g_app.draggingSliderIdx = r.sliderIdx;
                                SetCapture(hwnd);
                                ApplySliderDragAtX(x);
                            }
                            return 0;
                        }
                    }
                }
                for (const auto& z : g_app.sculptHits) {
                    if (PtInRect(&z.rc, pt)) {
                        if (isRight) {
                            SendAutosculptZone(z.slotIdx, z.zoneIdx, 0.0f);
                        } else {
                            float cur = g_app.shmCopy.autosculptZones[z.slotIdx][z.zoneIdx];
                            float step = shift ? 0.10f : 0.05f;
                            float nv = cur + step;
                            if (nv > 1.001f) nv = 0.0f;
                            SendAutosculptZone(z.slotIdx, z.zoneIdx, nv);
                        }
                        return 0;
                    }
                }
            }

            // Tab 2 (Редактирование): слева 10 слотов (Перфоманс / Визуал), справа каталог (11 строк)
            if (!isRight && g_app.activeTab == 2) {
                int bodyY = 455 + 26;
                int topY = bodyY + 6;
                // Левая панель слотов (x: 20..316)
                if (x >= 20 && x <= 316) {
                    int ySlot = topY + 20;
                    for (int r = 0; r < NUM_INSPECT_SLOTS; ++r) {
                        if (r == 7) ySlot += 21;
                        if (y >= ySlot && y < ySlot + 20) {
                            g_app.selectedDetailRow = r;
                            g_app.browseIdx = -1;
                            g_app.scrollInstallList = 0;
                            g_app.scrollSame = g_app.scrollDiff = 0;
                            if (g_app.shmCopy.previewActive != 0) {
                                g_app.bridge.sendCommand(CMD_PREVIEW_PART, 0u, 0xFFFFFFFFu, 0.0f, false);
                            }
                            g_app.rebuildDetailRows();
                            InvalidateRect(hwnd, nullptr, FALSE);
                            return 0;
                        }
                        ySlot += 22;
                    }
                }
                // Правая панель каталога (x: 324..WIN_W-20)
                if (x >= 324 && x <= WIN_W - 20) {
                    int yItem = topY + 23;
                    const DetailRowView& sel = g_app.detailRows[g_app.selectedDetailRow];
                    int totalItems = (int)sel.mCount;
                    for (int k = g_app.scrollInstallList; k < std::min(totalItems, g_app.scrollInstallList + 11); ++k) {
                        if (y >= yItem && y < yItem + 20) {
                            g_app.browseIdx = k;
                            g_app.scrollSame = g_app.scrollDiff = 0;
                            if (g_app.bridge.isConnected() && g_app.shmCopy.activeBpAddr != 0) {
                                if ((uint32_t)k != sel.idx) {
                                    std::string pmsg; bool pok = false;
                                    if (g_app.bridge.sendCommand(CMD_PREVIEW_PART, (uint32_t)g_app.selectedDetailRow, (uint32_t)k, 0.0f, true, &pmsg, &pok)) {
                                        g_app.flashOk = pok;
                                        g_app.flashMsg = (pok ? "✓ " : "✗ ") + pmsg;
                                        g_app.flashTick = GetTickCount();
                                        g_app.statusLine = "Статус: " + g_app.flashMsg;
                                    }
                                } else if (g_app.shmCopy.previewActive != 0) {
                                    g_app.bridge.sendCommand(CMD_PREVIEW_PART, 0u, 0xFFFFFFFFu, 0.0f, false);
                                }
                            }
                            g_app.rebuildDetailRows();
                            InvalidateRect(hwnd, nullptr, FALSE);
                            return 0;
                        }
                        yItem += 21;
                    }
                }
            }
            return 0;
        }

        case WM_LBUTTONUP:
            if (g_app.draggingSliderIdx >= 0) {
                g_app.draggingSliderIdx = -1;
                ReleaseCapture();
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;

        case WM_MOUSEWHEEL: {
            POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
            ScreenToClient(hwnd, &pt);
            int delta = GET_WHEEL_DELTA_WPARAM(wParam);
            bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
            if (g_app.activeTab == 1) {
                int dHalf = (delta > 0 ? 1 : -1) * (shift ? 2 : 1);
                for (const auto& r : g_app.sliderHits) {
                    if (pt.y >= r.y1 && pt.y <= r.y2 && pt.x >= r.tx1 - 166 && pt.x <= r.capR2 + 6) {
                        float v = g_app.shmCopy.sliders[r.sliderIdx].value;
                        int curH = (int)std::lround(v * 20.0f);
                        SendSliderHalfTicks(r.sliderIdx, curH + dHalf);
                        return 0;
                    }
                }
                for (const auto& z : g_app.sculptHits) {
                    if (PtInRect(&z.rc, pt)) {
                        float cur = g_app.shmCopy.autosculptZones[z.slotIdx][z.zoneIdx];
                        float step = (delta > 0 ? 1.0f : -1.0f) * (shift ? 0.10f : 0.05f);
                        SendAutosculptZone(z.slotIdx, z.zoneIdx, cur + step);
                        return 0;
                    }
                }
            } else if (g_app.activeTab == 2) {
                int step = (delta > 0) ? -2 : 2;
                int bodyY = 455 + 26;
                if (pt.y >= bodyY + 6 && pt.y <= bodyY + 266 && pt.x >= 324) {
                    g_app.scrollInstallList = std::max(0, g_app.scrollInstallList + step);
                    InvalidateRect(hwnd, nullptr, FALSE);
                } else if (pt.y >= bodyY + 302) {
                    if (pt.x < WIN_W / 2) g_app.scrollSame = std::max(0, g_app.scrollSame + step);
                    else                  g_app.scrollDiff = std::max(0, g_app.scrollDiff + step);
                    InvalidateRect(hwnd, nullptr, FALSE);
                }
            }
            return 0;
        }

        case WM_ERASEBKGND:
            return 1; // double-buffered, zero flicker!

        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            RECT rc; GetClientRect(hwnd, &rc);
            int W = rc.right - rc.left, H = rc.bottom - rc.top;
            if (W > 0 && H > 0) {
                if (!g_app.memDC || W != g_app.bufW || H != g_app.bufH) {
                    if (g_app.memBmp) DeleteObject(g_app.memBmp);
                    if (g_app.memDC)  DeleteDC(g_app.memDC);
                    g_app.memDC  = CreateCompatibleDC(hdc);
                    g_app.memBmp = CreateCompatibleBitmap(hdc, W, H);
                    SelectObject(g_app.memDC, g_app.memBmp);
                    g_app.bufW = W; g_app.bufH = H;
                }
                RenderAll(g_app.memDC, W, H);
                BitBlt(hdc, 0, 0, W, H, g_app.memDC, 0, 0, SRCCOPY);
            }
            EndPaint(hwnd, &ps);
            return 0;
        }

        case WM_CHAR: {
            if (g_app.editingLaps && g_app.activeTab == 3) {
                wchar_t ch = static_cast<wchar_t>(wParam);
                if (ch >= L'0' && ch <= L'9') {
                    if (g_app.lapsEditBuf.size() < 2) {
                        g_app.lapsEditBuf.push_back(static_cast<char>(ch));
                        int v = std::atoi(g_app.lapsEditBuf.c_str());
                        if (v > 0) g_app.calcLaps = std::max(1, std::min(99, v));
                        InvalidateRect(hwnd, nullptr, FALSE);
                    }
                } else if (ch == L'\b') {
                    if (!g_app.lapsEditBuf.empty()) {
                        g_app.lapsEditBuf.pop_back();
                        int v = g_app.lapsEditBuf.empty() ? 0 : std::atoi(g_app.lapsEditBuf.c_str());
                        if (v > 0) g_app.calcLaps = std::max(1, std::min(99, v));
                        InvalidateRect(hwnd, nullptr, FALSE);
                    }
                } else if (ch == L'\r') {
                    g_app.commitLapsEdit();
                    InvalidateRect(hwnd, nullptr, FALSE);
                } else if (ch == 27) { // ESC
                    g_app.editingLaps = false;
                    g_app.lapsEditBuf.clear();
                    InvalidateRect(hwnd, nullptr, FALSE);
                }
                return 0;
            }
            break;
        }

        case WM_KEYDOWN: {
            if (g_app.editingLaps && g_app.activeTab == 3) {
                if (wParam == VK_RETURN) {
                    g_app.commitLapsEdit();
                    InvalidateRect(hwnd, nullptr, FALSE);
                    return 0;
                } else if (wParam == VK_ESCAPE) {
                    g_app.editingLaps = false;
                    g_app.lapsEditBuf.clear();
                    InvalidateRect(hwnd, nullptr, FALSE);
                    return 0;
                }
            }
            break;
        }

        case WM_DESTROY:
            KillTimer(hwnd, 1);
            g_app.bridge.shutdownAndUnload();
            g_app.freeGdi();
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

int WINAPI WinMain(HINSTANCE hInst, HINSTANCE, LPSTR, int nCmdShow) {
    // Повышаем точность системного таймера Windows (4 мс) без лишних зависимостей линковки (winmm.dll)
    using TimePeriodFn = UINT(WINAPI*)(UINT);
    HMODULE hWinmm = LoadLibraryA("winmm.dll");
    TimePeriodFn pTimeBegin = hWinmm ? reinterpret_cast<TimePeriodFn>(GetProcAddress(hWinmm, "timeBeginPeriod")) : nullptr;
    TimePeriodFn pTimeEnd   = hWinmm ? reinterpret_cast<TimePeriodFn>(GetProcAddress(hWinmm, "timeEndPeriod")) : nullptr;
    if (pTimeBegin) pTimeBegin(4);

    g_app.initFonts();
    g_app.dbs.initPaths();
    g_app.rebuildDetailRows();

    WNDCLASSEXW wc = {};
    wc.cbSize        = sizeof(wc);
    wc.style         = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc   = WndProc;
    wc.hInstance     = hInst;
    wc.hCursor       = LoadCursor(nullptr, IDC_ARROW);
    wc.lpszClassName = L"statsEdpsMainWnd";
    RegisterClassExW(&wc);

    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    RECT wr = { 0, 0, WIN_W, WIN_H };
    AdjustWindowRect(&wr, style, FALSE);

    int ww = wr.right - wr.left, wh = wr.bottom - wr.top;
    int sx = (GetSystemMetrics(SM_CXSCREEN) - ww) / 2;
    int sy = std::max(10, (GetSystemMetrics(SM_CYSCREEN) - wh) / 2);

    std::wstring wndTitle = Utf8ToWide(APP_FULL_TITLE);
    g_app.hwnd = CreateWindowExW(
        0, wc.lpszClassName,
        wndTitle.c_str(),
        style, sx, sy, ww, wh, nullptr, nullptr, hInst, nullptr
    );
    if (!g_app.hwnd) return 1;

    ShowWindow(g_app.hwnd, nCmdShow);
    UpdateWindow(g_app.hwnd);

    g_app.bridge.ensureSharedMem();
    MSG msg{};
    bool running = true;
    while (running) {
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) { running = false; break; }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (!running) break;

        HANDLE hDataEvt = g_app.bridge.getDataEvent();
        DWORD count = hDataEvt ? 1u : 0u;
        DWORD waitRes = MsgWaitForMultipleObjects(count, hDataEvt ? &hDataEvt : nullptr, FALSE, 250u, QS_ALLINPUT);
        if (hDataEvt && waitRes == WAIT_OBJECT_0) {
            SendMessageW(g_app.hwnd, WM_USER + 1, 0, 0);
        }
    }
    if (pTimeEnd) pTimeEnd(4);
    if (hWinmm) FreeLibrary(hWinmm);
    return 0;
}
