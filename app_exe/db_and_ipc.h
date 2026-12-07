#pragma once
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <commdlg.h>
#include <shlobj.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "../common/shared_ipc.h"
#include "../common/lua_table_parser.h"
#include "../common/brand_db.h"
#include "embedded_dbs.h"

// ============================================================================
// UTF-8 <-> UTF-16 helpers for Win32 Unicode API
// ============================================================================
inline std::wstring Utf8ToWide(const std::string& s) {
    if (s.empty()) return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    if (n <= 0) return L"";
    std::wstring w(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), &w[0], n);
    return w;
}

inline std::string WideToUtf8(const std::wstring& w) {
    if (w.empty()) return "";
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    if (n <= 0) return "";
    std::string s(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), &s[0], n, nullptr, nullptr);
    return s;
}

inline std::string GetExeDirUtf8() {
    wchar_t buf[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, buf, MAX_PATH);
    std::wstring w(buf);
    size_t pos = w.find_last_of(L"\\/");
    return (pos != std::wstring::npos) ? WideToUtf8(w.substr(0, pos)) : ".";
}

inline std::string GetAppDataDirUtf8() {
    wchar_t buf[MAX_PATH] = {};
    DWORD n = GetEnvironmentVariableW(L"APPDATA", buf, MAX_PATH);
    if (n > 0 && n < MAX_PATH) return WideToUtf8(std::wstring(buf, n));
    return GetExeDirUtf8();
}

inline std::string FileNameOnly(const std::string& p) {
    size_t pos = p.find_last_of("\\/");
    return (pos != std::string::npos) ? p.substr(pos + 1) : p;
}

inline std::string ShortenPath(const std::string& p, size_t maxLen) {
    if (p.size() <= maxLen) return p;
    std::string fn = FileNameOnly(p);
    if (fn.size() + 6 >= maxLen) {
        return "..." + p.substr(p.size() - (maxLen - 3));
    }
    size_t head = std::max<size_t>(8, maxLen - fn.size() - 5);
    return p.substr(0, head) + "...\\" + fn;
}

inline bool FileExistsUtf8(const std::string& p) {
    DWORD a = GetFileAttributesW(Utf8ToWide(p).c_str());
    return (a != INVALID_FILE_ATTRIBUTES) && ((a & FILE_ATTRIBUTE_DIRECTORY) == 0);
}


// ============================================================================
// Track Spline Database & 1D QSS Simulator (for T_recommended calculations)
// Loads db_*.txt / GRIP_cfg*.txt / SPEED_cfg*.txt from splines\ folder
// ============================================================================
struct SplineSimResult {
    bool  valid    = false;
    float tLap1    = 0.0f;
    float tFlying  = 0.0f;
    float tBase    = 0.0f;
    float kTrack   = 0.0f;
    float kCar     = 0.0f;
    float ratio    = 0.0f;
    float tRec     = 0.0f;
    float vTopKmh  = 0.0f;
    float effDistKm = 0.0f;
};

struct SplineTrackEntry {
    std::string fileName;
    std::string trackName;
    std::string category;       // GRIP / SPEED / DRAG / DRIFT (v4.1)
    std::string locationRu;
    std::string locationEn;
    std::string configRu;
    std::string configEn;
    std::string displayName;    // Название из config_ru/en (+ location_ru/en)
    int   raceMode    = 6;      // 6=Grip, 12=TimeAttack, 3/0=Speed, 16=Drag
    int   laps        = 1;
    bool  isLoop      = false;
    int   lapSplitIdx = 0;
    float distEngineM = 0.0f;
    float dbKTrack    = 0.0f;
    float dbKCar      = -100.0f;
    float dbFlying    = 0.0f;
    bool  hasTwoLaps  = false;
    std::vector<float> ds;      // N-1 segment lengths (2D rx,rz)
    std::vector<float> kappa;   // N local curvatures (legacy)
    std::vector<float> rx, ry, rz, camber; // Полная геометрия сплайна для 78-узлового окна nfs.exe

    bool isGripLike() const {
        if (category == "GRIP") return true;
        if (category == "SPEED" || category == "DRAG" || category == "DRIFT") return false;
        return (raceMode == 6 || raceMode == 12);
    }

    const char* modeLabel(bool overrideTA = false) const {
        if (overrideTA) return "Time Attack";
        if (category == "SPEED" || raceMode == 3 || raceMode == 0) return "Speed";
        if (category == "DRAG"  || raceMode == 16) return "Drag";
        if (raceMode == 12) return "Time Attack";
        return "Grip";
    }

    SplineSimResult simulate(const float vals[21], uint32_t carMode, int overrideLaps = 0, int overrideMode = -1,
                             bool hasBounds = false, float vMin = 0.0f, float vMax = 1.0f, bool isCcxOverride = false,
                             float overrideVCur = -1.0f) const {
        SplineSimResult res;
        size_t nAll = rx.size();
        if (nAll < 4 || ds.size() < nAll - 1 || ry.size() < nAll || rz.size() < nAll || camber.size() < nAll) return res;

        const float P1 = 2.25f;
        const float P3 = vals[2];
        const float P4 = vals[3];
        const float P5 = vals[4];
        const float P6 = vals[5];
        const float P7 = vals[6];
        if (P3 <= 1.0f || P4 <= 0.01f || P5 <= 0.01f) return res;

        const float g = 9.81f;
        const float vTop = (P7 > 1e-7f) ? std::cbrt(P3 / P7) : 150.0f;
        res.vTopKmh = vTop * 3.6f;

        // Точные физические функции движка nfs.exe:
        // 0x00402F40 (corner_vmax), 0x00403210 (fc_grip), 0x00403070 (fwd_accel), 0x00403170 (bwd_brake)
        auto cornerVmax = [&](float k, float sl, float cam) -> float {
            float kEff = std::fabs(k) + P1 * k * k;
            float cEff = (k * cam > 0.0f) ? -std::fabs(cam) : std::fabs(cam);
            float num  = (cEff + P4) * g / std::sqrt(1.0f + sl * sl);
            float den  = kEff * (1.0f - cEff * P4) - std::sqrt(1.0f + cEff * cEff) * P6 * (cEff + P4);
            if (den <= 1e-7f || num <= 0.0f) return 10000.0f;
            return std::sqrt(num / den);
        };
        auto fcGrip = [&](float k, float sl, float cam, float vi) -> float {
            float kEff = std::fabs(k) + P1 * k * k;
            float cEff = (k * cam > 0.0f) ? -std::fabs(cam) : std::fabs(cam);
            float v2   = vi * vi;
            float alat = kEff * v2;
            float N    = P6 * v2 + (g / std::sqrt(1.0f + sl * sl) + alat * cEff) / std::sqrt(1.0f + cEff * cEff);
            if (N <= 1e-6f) return 0.0f;
            float u = alat / (P4 * N);
            if (u >= 1.0f) return 0.0f;
            return P5 * N * std::sqrt(1.0f - u * u);
        };
        auto fwdAccel = [&](float k, float sl, float cam, float vi) -> float {
            float sinSl = sl / std::sqrt(1.0f + sl * sl);
            float aEng  = P3 / std::max(vi, 13.8889f); // 50 км/ч (0x009FAF18)
            float aGrip = fcGrip(k, sl, cam, vi);
            return std::min(aEng, aGrip) - P7 * vi * vi - g * sinSl;
        };
        auto bwdBrake = [&](float k, float sl, float cam, float vi) -> float {
            float sinSl = sl / std::sqrt(1.0f + sl * sl);
            float aGrip = fcGrip(k, sl, cam, vi);
            return aGrip + P7 * vi * vi + g * sinSl;
        };

        // 78-узловое скользящее окно с шагом 8 узлов (0x00426420 + 0x00427F90)
        constexpr size_t W = 78;
        constexpr size_t STEP = 8;
        std::vector<float> v(nAll, 0.0f);
        float kRaw[W + 2], sRaw[W + 2], kWin[W], sWin[W], vWin[W];

        float vCur = 0.0f;
        size_t start = 0;
        while (start + 1 < nAll) {
            size_t m = std::min(W, nAll - start);
            if (m < 2) break;

            for (size_t j = 0; j < m + 2; ++j) { kRaw[j] = 0.0f; sRaw[j] = 0.0f; }

            float ax, az;
            if (start > 0) {
                ax = 3.0f * (rx[start] - rx[start - 1]);
                az = 3.0f * (rz[start] - rz[start - 1]);
            } else {
                ax = 3.0f * (rx[1] - rx[0]);
                az = 3.0f * (rz[1] - rz[0]);
            }
            float bx0 = rx[start + 1] - rx[start], bz0 = rz[start + 1] - rz[start];
            float cx0 = ax + bx0, cz0 = az + bz0;
            float den0 = std::hypot(ax, az) * std::hypot(bx0, bz0) * std::hypot(cx0, cz0);
            if (den0 > 1e-6f) kRaw[1] = (ax * bz0 - az * bx0) / den0;
            sRaw[1] = (ry[start + 1] - ry[start]) / ds[start];

            for (size_t j = 1; j + 1 < m; ++j) {
                size_t gi = start + j;
                float a1x = rx[gi] - rx[gi - 1],     a1z = rz[gi] - rz[gi - 1];
                float b1x = rx[gi + 1] - rx[gi],     b1z = rz[gi + 1] - rz[gi];
                float c1x = rx[gi + 1] - rx[gi - 1], c1z = rz[gi + 1] - rz[gi - 1];
                float den = std::hypot(a1x, a1z) * std::hypot(b1x, b1z) * std::hypot(c1x, c1z);
                if (den > 1e-6f) kRaw[j + 1] = (a1x * b1z - a1z * b1x) / den;
                sRaw[j + 1] = (ry[gi + 1] - ry[gi]) / ds[gi];
            }

            // Демпфирование первых двух узлов окна (0x004282C9..0x004282F8)
            kRaw[1] *= 0.25f;
            if (m >= 2) kRaw[2] *= 0.5f;

            // 3-точечное сглаживание (0x004282FE..0x00428343)
            for (size_t j = 0; j < m; ++j) {
                kWin[j] = (kRaw[j] + kRaw[j + 1] + kRaw[j + 2]) * (1.0f / 3.0f);
                sWin[j] = (sRaw[j] + sRaw[j + 1] + sRaw[j + 2]) * (1.0f / 3.0f);
                float vl = cornerVmax(kWin[j], sWin[j], camber[start + j]);
                vWin[j] = std::min(vTop, vl);
            }

            // Прямой проход (разгон)
            vWin[0] = vCur;
            for (size_t j = 0; j + 1 < m; ++j) {
                float a   = fwdAccel(kWin[j], sWin[j], camber[start + j], vWin[j]);
                float vn2 = vWin[j] * vWin[j] + 2.0f * a * ds[start + j];
                float vn  = (vn2 > 0.0f) ? std::sqrt(vn2) : 0.0f;
                if (vn < vWin[j + 1]) vWin[j + 1] = vn;
            }

            // Обратный проход (торможение, 3 итерации метода трапеций как в 0x004269E5)
            for (size_t j = m - 1; j > 0; --j) {
                size_t idx = j - 1;
                if (vWin[idx] <= vWin[idx + 1]) continue;
                float vn = vWin[idx + 1];
                float vp = vn;
                float dSeg = ds[start + idx];
                for (int it = 0; it < 3; ++it) {
                    float a1 = bwdBrake(kWin[idx], sWin[idx], camber[start + idx], vp);
                    float ve2 = vn * vn + 2.0f * a1 * dSeg;
                    float vEst = (ve2 > 0.0f) ? std::sqrt(ve2) : 0.0f;
                    float a2 = bwdBrake(kWin[idx], sWin[idx], camber[start + idx], vEst);
                    float vp2 = vn * vn + (a1 + a2) * dSeg;
                    vp = (vp2 > 0.0f) ? std::sqrt(vp2) : 0.0f;
                }
                if (vp < vWin[idx]) vWin[idx] = vp;
            }

            size_t commit = std::min(STEP, m - 1);
            for (size_t j = 0; j < commit; ++j) v[start + j] = vWin[j];
            if (start + commit >= nAll - 1) {
                v[nAll - 1] = vWin[m - 1];
                break;
            }
            vCur = vWin[commit];
            start += commit;
        }

        size_t nLap = hasTwoLaps
            ? ((lapSplitIdx > 10 && static_cast<size_t>(lapSplitIdx) < nAll - 2)
                ? static_cast<size_t>(lapSplitIdx) : (nAll / 2))
            : nAll;
        float t1 = 0.0f;
        size_t t1End = hasTwoLaps ? std::min(nLap, nAll - 1) : (nAll - 1);
        for (size_t i = 0; i < t1End; ++i) {
            t1 += (2.0f * ds[i]) / std::max(v[i] + v[i + 1], 0.5f);
        }
        float t2 = 0.0f;
        if (hasTwoLaps && nLap + 1 < nAll) {
            for (size_t i = nLap; i + 1 < nAll; ++i) {
                t2 += (2.0f * ds[i]) / std::max(v[i] + v[i + 1], 0.5f);
            }
            // Замыкающий сегмент 2-го круга (как в t_flying движка)
            t2 += ds[nAll - 2] / std::max(v[nAll - 1], 0.5f);
        }

        int effLaps = (overrideLaps > 0) ? overrideLaps : std::max(1, laps);
        int effMode = (overrideMode >= 0) ? overrideMode : raceMode;
        float oneLapDistM = (laps > 0) ? (distEngineM / static_cast<float>(laps)) : distEngineM;
        float effDistM = isGripLike() ? (oneLapDistM * static_cast<float>(effLaps)) : distEngineM;

        res.tLap1     = t1;
        res.tFlying   = hasTwoLaps ? t2 : 0.0f;
        res.effDistKm = effDistM / 1000.0f;

        if (effMode == 12 && hasTwoLaps) {
            res.tBase = t2;
        } else if (effMode == 3 || effMode == 16 || !hasTwoLaps) {
            res.tBase = t1;
        } else {
            res.tBase = t1 + static_cast<float>(std::max(1, effLaps) - 1) * t2;
        }

        if (dbKTrack > 0.001f && effLaps == laps && effMode == raceMode) {
            res.kTrack = dbKTrack;
        } else if (effMode == 16) {
            res.kTrack = 2.0f;
        } else {
            float baseK = 25.0f + 4.0f * (effDistM / 1000.0f);
            res.kTrack = (effMode == 12 && effLaps > 0) ? (baseK / static_cast<float>(effLaps)) : baseK;
        }

        // Формула (13): Ratio из (V_min, V_current, V_max) от nfs.exe+289860
        // V_current: Grip=+0x150 (vals[8]), Drift=+0x154 (vals[9]), Drag=+0x158 (vals[10]), Speed=+0x160 (overrideVCur)
        int vIdx = (carMode == 1) ? 9 : ((carMode == 2) ? 10 : ((carMode == 3) ? 11 : 8));
        float V = (overrideVCur >= 0.0f) ? overrideVCur : vals[vIdx];
        if (hasBounds) {
            float vCurClamped = std::max(0.0f, std::min(1.0f, V));
            if (std::fabs(vMax - vMin) < 1e-6f) {
                res.ratio = 1.0f;
            } else {
                float vClamped = std::max(vMin, std::min(vMax, vCurClamped));
                res.ratio = (vClamped - vMin) / (vMax - vMin);
            }
        } else {
            float normV = (V > 1.5f) ? (V / 1000.0f) : V;
            res.ratio = std::max(0.0f, std::min(1.0f, normV));
        }
        // Формула (14): k_car = -80 - 20 * Ratio + Offset + Shift
        float offset   = (effMode == 12) ? -5.0f : 0.0f;
        float ccxShift = isCcxOverride ? -15.0f : 0.0f;
        res.kCar = -80.0f - 20.0f * res.ratio + offset + ccxShift;
        res.tRec  = res.tBase - (res.kTrack * res.kCar) / 100.0f;
        res.valid = true;
        return res;
    }
};

struct SplineDatabase {
    std::string dirPath;
    std::vector<SplineTrackEntry> tracks;

    static bool parseFile(const std::string& fullPath, const std::string& fileName, SplineTrackEntry& out) {
        std::ifstream f(Utf8ToWide(fullPath));
        if (!f.is_open()) return false;
        out = SplineTrackEntry{};
        out.fileName = fileName;
        out.trackName = fileName;

        std::vector<float> rx, ry, rz, cb;
        std::string line;
        bool inCsv = false;
        while (std::getline(f, line)) {
            while (!line.empty() && (line.back() == '\r' || line.back() == '\n')) line.pop_back();
            if (line.empty()) continue;
            if (!inCsv) {
                if (line.rfind("idx,", 0) == 0) { inCsv = true; continue; }
                size_t eq = line.find('=');
                if (eq != std::string::npos) {
                    std::string k = line.substr(0, eq);
                    std::string v = line.substr(eq + 1);
                    if (k == "track_name")         out.trackName   = v;
                    else if (k == "category")      out.category    = v;
                    else if (k == "location_ru")   out.locationRu  = v;
                    else if (k == "location_en")   out.locationEn  = v;
                    else if (k == "config_ru")     out.configRu    = v;
                    else if (k == "config_en")     out.configEn    = v;
                    else if (k == "is_loop")       out.isLoop      = (std::atoi(v.c_str()) != 0);
                    else if (k == "lap_split_idx") out.lapSplitIdx = std::atoi(v.c_str());
                    else if (k == "race_mode")     out.raceMode    = std::atoi(v.c_str());
                    else if (k == "laps")          out.laps        = std::max(1, std::atoi(v.c_str()));
                    else if (k == "dist_engine_m") out.distEngineM = static_cast<float>(std::atof(v.c_str()));
                    else if (k == "k_track")       out.dbKTrack    = static_cast<float>(std::atof(v.c_str()));
                    else if (k == "k_car")         out.dbKCar      = static_cast<float>(std::atof(v.c_str()));
                    else if (k == "t_flying")      out.dbFlying    = static_cast<float>(std::atof(v.c_str()));
                }
            } else {
                // idx,x,y,z,lx,lz,w_left,w_right,offset,rx,rz,camber,v_sim
                float cols[13] = {};
                int ci = 0;
                const char* p = line.c_str();
                while (*p && ci < 13) {
                    char* endp = nullptr;
                    cols[ci++] = std::strtof(p, &endp);
                    if (!endp || endp == p) break;
                    p = (*endp == ',') ? (endp + 1) : endp;
                }
                if (ci >= 11) {
                    rx.push_back(cols[9]);
                    ry.push_back(cols[2]);
                    rz.push_back(cols[10]);
                    cb.push_back(ci >= 12 ? cols[11] : 0.0f);
                }
            }
        }
        size_t n = rx.size();
        if (n < 10) return false;

        const std::string& cfg = !out.configRu.empty() ? out.configRu : out.configEn;
        const std::string& loc = !out.locationRu.empty() ? out.locationRu : out.locationEn;
        if (!cfg.empty()) {
            if (!loc.empty() && cfg.find(loc) == std::string::npos) {
                out.displayName = cfg + " (" + loc + ")";
            } else {
                out.displayName = cfg;
            }
        } else if (!loc.empty()) {
            out.displayName = loc;
        } else {
            out.displayName = out.trackName;
        }
        out.hasTwoLaps = (out.dbFlying > 0.05f) || out.isLoop;
        out.ds.resize(n - 1);
        float sumD = 0.0f;
        for (size_t i = 0; i + 1 < n; ++i) {
            float dx = rx[i + 1] - rx[i], dz = rz[i + 1] - rz[i];
            float d = std::hypot(dx, dz); // 2D длина сегмента как в nfs.exe 0x00427F90
            out.ds[i] = std::max(d, 1e-4f);
            sumD += out.ds[i];
        }
        if (out.distEngineM <= 1.0f) {
            out.distEngineM = out.hasTwoLaps ? (sumD * 0.5f * out.laps) : sumD;
        }
        out.kappa.assign(n, 0.0f);
        for (size_t i = 1; i + 1 < n; ++i) {
            float ax = rx[i] - rx[i - 1],     az = rz[i] - rz[i - 1];
            float bx = rx[i + 1] - rx[i],     bz = rz[i + 1] - rz[i];
            float cx = rx[i + 1] - rx[i - 1], cz = rz[i + 1] - rz[i - 1];
            float den = std::hypot(ax, az) * std::hypot(bx, bz) * std::hypot(cx, cz);
            if (den > 1e-6f) {
                out.kappa[i] = (std::fabs(ax * bz - az * bx) * 2.0f) / den;
            }
        }
        out.rx = std::move(rx);
        out.ry = std::move(ry);
        out.rz = std::move(rz);
        out.camber = std::move(cb);
        return true;
    }

    int loadFromDir(const std::string& dir) {
        tracks.clear();
        dirPath = dir;
        if (dir.empty()) return 0;
        std::wstring pat = Utf8ToWide(dir + "\\*.txt");
        WIN32_FIND_DATAW fd{};
        HANDLE h = FindFirstFileW(pat.c_str(), &fd);
        if (h == INVALID_HANDLE_VALUE) return 0;
        do {
            if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) continue;
            std::string fn = WideToUtf8(fd.cFileName);
            SplineTrackEntry te;
            if (parseFile(dir + "\\" + fn, fn, te)) {
                tracks.push_back(std::move(te));
            }
        } while (FindNextFileW(h, &fd));
        FindClose(h);
        std::sort(tracks.begin(), tracks.end(), [](const SplineTrackEntry& a, const SplineTrackEntry& b) {
            return a.trackName < b.trackName;
        });
        return static_cast<int>(tracks.size());
    }
};

// ============================================================================
// Stock DB & VLT Profiles DB (loads existing .lua files directly!)
// ============================================================================
struct StockCarEntry {
    std::string name;
    std::array<float, 21> vals{};
    std::map<std::string, std::array<float, 21>> modes;
};

struct ProfilePartItem {
    std::string phys;
    std::string stage;
    std::string brand;
    std::string brandHash;
    std::string label;
};

struct ProfileSlotData {
    int slot = 0;
    std::string name;
    int mCount = 0;
    std::map<int, ProfilePartItem> items;
};

struct ProfileCarEntry {
    std::string name;
    int bpCarType = 0;
    std::map<std::string, ProfileSlotData> slots;
};

struct MatchSamePhysRec {
    std::string carHash;
    std::string carName;
    std::string stage;
    std::string brand;
    std::string brandHash;
    std::string label;
    std::string displayLabel;
    bool isRawBrand = false;
    int cnt = 1;
};

struct MatchDiffPhysRec {
    std::string carHash;
    std::string carName;
    std::string phys;
    std::string label;
};

struct Databases {
    std::string stockDbPath    = ""; // пусто = встроенная база (76/76)
    std::string profilesDbPath = ""; // пусто = встроенная VLT-база (76/76)
    bool stockIsEmbedded       = true;
    bool profilesIsEmbedded    = true;
    std::string cfgIniPath;
    std::string splinesDir;
    SplineDatabase splineDB;

    std::unordered_map<std::string, StockCarEntry> stockDB;
    std::unordered_map<std::string, ProfileCarEntry> profCars;
    std::unordered_map<std::string, std::string> profBrandNames;

    // Indices for instant O(1) lookup in "Совпадения"
    struct PhysIdxRec {
        std::string carHash, carName, slotKey, stage, brand, brandHash, label;
        int idx = 0;
    };
    struct SbIdxRec {
        std::string carHash, carName, phys, label;
        int idx = 0;
    };
    std::unordered_map<std::string, std::vector<PhysIdxRec>> physIndex;
    std::unordered_map<std::string, std::vector<SbIdxRec>>   sbIndex;

    // Stats
    int statTotal = 0, statFullAll = 0, statGrip = 0, statDrift = 0, statDrag = 0, statSpeed = 0;

    void initPaths() {
        cfgIniPath = GetAppDataDirUtf8() + "\\statsEdps_v105.ini";
        // В v1.0.5 обе базы (76/76) вшиты напрямую в statsEdps.exe — внешние .ini-пути не требуются!
        stockDbPath.clear();
        profilesDbPath.clear();
        loadEmbeddedStockDB();
        loadEmbeddedProfilesDB();
        loadConfig();
        if (splinesDir.empty()) splinesDir = GetExeDirUtf8() + "\\splines";
        splineDB.loadFromDir(splinesDir);
    }

    void loadConfig() {
        std::ifstream f(cfgIniPath);
        if (!f.is_open()) return;
        std::string line;
        while (std::getline(f, line)) {
            while (!line.empty() && (line.back() == '\r' || line.back() == '\n')) line.pop_back();
            if (line.rfind("stock_db=", 0) == 0 && line.size() > 9)    stockDbPath    = line.substr(9);
            if (line.rfind("profiles_db=", 0) == 0 && line.size() > 12) profilesDbPath = line.substr(12);
            if (line.rfind("splines_dir=", 0) == 0 && line.size() > 12) splinesDir = line.substr(12);
        }
    }

    void saveConfig() const {
        std::ofstream f(cfgIniPath, std::ios::trunc);
        if (!f.is_open()) return;
        f << "stock_db=" << stockDbPath << "\n";
        f << "profiles_db=" << profilesDbPath << "\n";
        f << "splines_dir=" << splinesDir << "\n";
    }

    static bool extractArray21(const LuaValue* tbl, std::array<float, 21>& out) {
        out.fill(0.0f);
        if (!tbl || !tbl->isTable()) return false;
        bool any = false;
        for (int i = 1; i <= 21; ++i) {
            const LuaValue* v = tbl->getInt(i);
            if (v && v->isNumber()) {
                out[i - 1] = static_cast<float>(v->nval);
                any = true;
            }
        }
        return any;
    }

    void loadEmbeddedStockDB() {
        stockDB.clear();
        for (uint32_t i = 0; i < EmbeddedDB::STOCK_CAR_COUNT; ++i) {
            const auto& sc = EmbeddedDB::STOCK_CARS[i];
            StockCarEntry e;
            e.name = sc.name;
            std::memcpy(e.vals.data(), sc.vals, sizeof(float) * 21);
            for (uint16_t m = 0; m < sc.modeCount; ++m) {
                const auto& sm = EmbeddedDB::STOCK_MODES[sc.modeStart + m];
                std::array<float, 21> mv{};
                std::memcpy(mv.data(), sm.vals, sizeof(float) * 21);
                e.modes[sm.modeKey] = mv;
            }
            stockDB[sc.hash] = std::move(e);
        }
        stockIsEmbedded = true;
        recalcStats();
    }

    bool loadStockDB(bool explicitOnly) {
        if (explicitOnly && !stockDbPath.empty() && FileExistsUtf8(stockDbPath)) {
            LuaTableParser parser;
            LuaValue root;
            if (parser.parseFile(stockDbPath, root) && root.isTable()) {
                stockDB.clear();
                for (const auto& kv : root.strMap) {
                    if (!kv.second.isTable()) continue;
                    StockCarEntry e;
                    e.name = kv.second.getStr("name", "CAR_" + kv.first);
                    extractArray21(kv.second.get("vals"), e.vals);
                    const LuaValue* modesTbl = kv.second.get("modes");
                    if (modesTbl && modesTbl->isTable()) {
                        for (const auto& mkv : modesTbl->strMap) {
                            std::array<float, 21> mv{};
                            if (extractArray21(&mkv.second, mv)) e.modes[mkv.first] = mv;
                        }
                        for (const auto& mkv : modesTbl->intMap) {
                            std::array<float, 21> mv{};
                            if (extractArray21(&mkv.second, mv)) e.modes[std::to_string(mkv.first)] = mv;
                        }
                    }
                    stockDB[kv.first] = std::move(e);
                }
                stockIsEmbedded = false;
                recalcStats();
                return true;
            }
            return false;
        }
        // По умолчанию используем встроенную базу (76/76), не требующую внешних файлов!
        if (!stockDbPath.empty() && FileExistsUtf8(stockDbPath)) {
            if (loadStockDB(true)) return true;
        }
        stockDbPath.clear();
        loadEmbeddedStockDB();
        return true;
    }

    void recalcStats() {
        statTotal = statFullAll = statGrip = statDrift = statDrag = statSpeed = 0;
        const auto& driftSet = ProStreetMeta::driftEligibleNames();
        for (const auto& kv : stockDB) {
            statTotal++;
            const auto& m = kv.second.modes;
            bool h0 = m.count("0") > 0, h1 = m.count("1") > 0, h2 = m.count("2") > 0, h3 = m.count("3") > 0;
            if (h0) statGrip++;
            if (h1) statDrift++;
            if (h2) statDrag++;
            if (h3) statSpeed++;
            bool needsDrift = driftSet.count(ProStreetMeta::toUpperAscii(kv.second.name)) > 0;
            if (h0 && h2 && h3 && (!needsDrift || h1)) statFullAll++;
        }
    }

    void loadEmbeddedProfilesDB() {
        profCars.clear();
        profBrandNames.clear();
        for (uint32_t i = 0; i < EmbeddedDB::PROF_CAR_COUNT; ++i) {
            const auto& pc = EmbeddedDB::PROF_CARS[i];
            ProfileCarEntry ce;
            ce.name = pc.name;
            ce.bpCarType = pc.bpCarType;
            for (uint16_t s = 0; s < pc.slotCount; ++s) {
                const auto& ps = EmbeddedDB::PROF_SLOTS[pc.slotStart + s];
                ProfileSlotData sd;
                sd.slot   = ps.slotNum;
                sd.name   = EmbeddedDB::SLOT_NAMES[ps.snameId];
                sd.mCount = ps.mCount;
                for (uint16_t k = 0; k < ps.itemCount; ++k) {
                    const auto& pi = EmbeddedDB::PROF_ITEMS[ps.itemStart + k];
                    ProfilePartItem it;
                    it.phys      = EmbeddedDB::PHYS_KEYS[pi.physId];
                    it.stage     = EmbeddedDB::STAGES[pi.stageId];
                    it.brand     = EmbeddedDB::BRANDS[pi.brandId];
                    it.brandHash = EmbeddedDB::BHASHES[pi.bhashId];
                    it.label     = it.stage + " — " + it.brand;
                    sd.items[pi.idx] = std::move(it);
                }
                ce.slots[EmbeddedDB::SLOT_KEYS[ps.skeyId]] = std::move(sd);
            }
            profCars[pc.hash] = std::move(ce);
        }
        profilesIsEmbedded = true;
        rebuildProfileIndices();
    }

    bool loadProfilesDB(bool explicitOnly) {
        if (explicitOnly && !profilesDbPath.empty() && FileExistsUtf8(profilesDbPath)) {
            LuaTableParser parser;
            LuaValue root;
            if (parser.parseFile(profilesDbPath, root) && root.isTable()) {
                profCars.clear();
                profBrandNames.clear();
                const LuaValue* bTbl = root.get("brandNames");
                if (bTbl && bTbl->isTable()) {
                    for (const auto& kv : bTbl->strMap) {
                        if (kv.second.isString()) profBrandNames[kv.first] = kv.second.sval;
                    }
                }
                const LuaValue* cTbl = root.get("cars");
                if (cTbl && cTbl->isTable()) {
                    for (const auto& ckv : cTbl->strMap) {
                        if (!ckv.second.isTable()) continue;
                        ProfileCarEntry ce;
                        ce.name = ckv.second.getStr("name", "CAR_" + ckv.first);
                        ce.bpCarType = static_cast<int>(ckv.second.getIntVal("bpCarType", 0));
                        const LuaValue* sTbl = ckv.second.get("slots");
                        if (sTbl && sTbl->isTable()) {
                            for (const auto& skv : sTbl->strMap) {
                                if (!skv.second.isTable()) continue;
                                ProfileSlotData sd;
                                sd.slot   = static_cast<int>(skv.second.getIntVal("slot", 0));
                                sd.name   = skv.second.getStr("name", skv.first);
                                sd.mCount = static_cast<int>(skv.second.getIntVal("mCount", 0));
                                const LuaValue* iTbl = skv.second.get("items");
                                if (iTbl && iTbl->isTable()) {
                                    for (const auto& ikv : iTbl->intMap) {
                                        if (!ikv.second.isTable()) continue;
                                        ProfilePartItem pi;
                                        pi.phys      = ikv.second.getStr("phys");
                                        pi.stage     = ikv.second.getStr("stage");
                                        pi.brand     = ikv.second.getStr("brand");
                                        pi.brandHash = ikv.second.getStr("brandHash");
                                        pi.label     = ikv.second.getStr("label");
                                        sd.items[static_cast<int>(ikv.first)] = std::move(pi);
                                    }
                                }
                                ce.slots[skv.first] = std::move(sd);
                            }
                        }
                        profCars[ckv.first] = std::move(ce);
                    }
                }
                profilesIsEmbedded = false;
                rebuildProfileIndices();
                return true;
            }
            return false;
        }
        // По умолчанию используем встроенную VLT-базу (76/76)!
        if (!profilesDbPath.empty() && FileExistsUtf8(profilesDbPath)) {
            if (loadProfilesDB(true)) return true;
        }
        profilesDbPath.clear();
        loadEmbeddedProfilesDB();
        return true;
    }

    void rebuildProfileIndices() {
        physIndex.clear();
        sbIndex.clear();
        for (auto& ckv : profCars) {
            const std::string& carHash = ckv.first;
            ProfileCarEntry& ce = ckv.second;
            auto itS = stockDB.find(carHash);
            if (itS != stockDB.end()) ce.name = itS->second.name;
            else ce.name = ProStreetMeta::normalizeCarName(ce.name);

            for (auto& skv : ce.slots) {
                const std::string& slotKey = skv.first;
                for (auto& ikv : skv.second.items) {
                    ProfilePartItem& it = ikv.second;
                    std::string resolvedB = ProStreetMeta::lookupBrandName(it.brandHash, &profBrandNames);
                    if (!resolvedB.empty()) {
                        it.brand = resolvedB;
                        it.label = it.stage + " — " + resolvedB;
                    }
                    if (!it.phys.empty() && it.phys != "00000000") {
                        physIndex[it.phys].push_back({ carHash, ce.name, slotKey, it.stage, it.brand, it.brandHash, it.label, ikv.first });
                        std::string bKey = (!it.brandHash.empty() && it.brandHash != "00000000" && it.brandHash != "FFFFFFFF") ? it.brandHash : it.brand;
                        if (!bKey.empty() && !it.stage.empty() && it.stage != "Сток") {
                            sbIndex[slotKey + "|" + it.stage + "|" + bKey].push_back({ carHash, ce.name, it.phys, it.label, ikv.first });
                        }
                    }
                }
            }
        }
        for (auto& kv : physIndex) {
            std::sort(kv.second.begin(), kv.second.end(), [](const PhysIdxRec& a, const PhysIdxRec& b) {
                return (a.carName != b.carName) ? (a.carName < b.carName) : (a.idx < b.idx);
            });
        }
        for (auto& kv : sbIndex) {
            std::sort(kv.second.begin(), kv.second.end(), [](const SbIdxRec& a, const SbIdxRec& b) {
                return (a.carName != b.carName) ? (a.carName < b.carName) : (a.phys < b.phys);
            });
        }
    }

    void findMatches(const std::string& activeBaseHash, const std::string& slotKey,
                     const std::string& physHex, const std::string& stageName,
                     const std::string& brandHash,
                     std::vector<MatchSamePhysRec>& outSame,
                     std::vector<MatchDiffPhysRec>& outDiff) const {
        outSame.clear();
        outDiff.clear();
        std::string activeCanon = ProStreetMeta::canonicalCarHash(activeBaseHash);

        if (!physHex.empty()) {
            auto it = physIndex.find(physHex);
            if (it != physIndex.end()) {
                std::unordered_map<std::string, size_t> byCar;
                for (const auto& m : it->second) {
                    std::string mCanon = ProStreetMeta::canonicalCarHash(m.carHash);
                    if (m.carHash == activeBaseHash || mCanon == activeCanon) continue;
                    auto itc = byCar.find(mCanon);
                    if (itc == byCar.end()) {
                        MatchSamePhysRec rec;
                        rec.carHash = m.carHash; rec.carName = m.carName;
                        rec.stage = m.stage; rec.brand = m.brand; rec.brandHash = m.brandHash;
                        rec.label = m.label; rec.isRawBrand = ProStreetMeta::isRawHex8(m.brand);
                        rec.cnt = 1;
                        byCar[mCanon] = outSame.size();
                        outSame.push_back(std::move(rec));
                    } else {
                        outSame[itc->second].cnt++;
                    }
                }
                for (auto& r : outSame) {
                    r.displayLabel = (r.cnt > 1) ? (r.label + " (" + std::to_string(r.cnt) + "x)") : r.label;
                }
            }
        }

        bool hasBH = !brandHash.empty() && brandHash != "00000000" && brandHash != "FFFFFFFF";
        if (!slotKey.empty() && !stageName.empty() && stageName != "Сток" && hasBH) {
            auto it = sbIndex.find(slotKey + "|" + stageName + "|" + brandHash);
            if (it != sbIndex.end()) {
                std::unordered_set<std::string> seen;
                for (const auto& m : it->second) {
                    std::string mCanon = ProStreetMeta::canonicalCarHash(m.carHash);
                    if (m.carHash == activeBaseHash || mCanon == activeCanon || m.phys == physHex) continue;
                    if (seen.insert(mCanon + "|" + m.phys).second) {
                        outDiff.push_back({ m.carHash, m.carName, m.phys, m.label });
                    }
                }
            }
        }
    }

    const std::array<float, 21>* getStockValsForMode(const std::string& baseHash, const std::string& modeKey, bool& outExact) const {
        outExact = false;
        auto it = stockDB.find(baseHash);
        if (it == stockDB.end()) return nullptr;
        auto itm = it->second.modes.find(modeKey);
        if (itm != it->second.modes.end()) { outExact = true; return &itm->second; }
        return &it->second.vals;
    }

    const ProfileCarEntry* getProfileCar(const std::string& baseHash) const {
        std::string canon = ProStreetMeta::canonicalCarHash(baseHash);
        auto it = profCars.find(canon);
        if (it != profCars.end()) return &it->second;
        it = profCars.find(baseHash);
        return (it != profCars.end()) ? &it->second : nullptr;
    }
};

// ============================================================================
// Pure Shared-Memory IPC Client (No DLL Injection — connects to statsEdps.asi)
// ============================================================================
class GameBridge {
    HANDLE          hMap = nullptr;
    HANDLE          hCmdEvent = nullptr;
    HANDLE          hAckEvent = nullptr;
    HANDLE          hDataEvent = nullptr;
    ShmSharedState* shm  = nullptr;
    DWORD           attachedPid = 0;
    uint32_t        lastConnectTryTick = 0;
    bool            syncedKnownTypes = false;
    std::string     statusText = "Ожидание игры (поместите statsEdps.asi в папку scripts\\ игры)...";

public:
    bool isConnected() const {
        if (!shm) return false;
        std::atomic_thread_fence(std::memory_order_acquire);
        return shm->magic == SHM_MAGIC && shm->version == SHM_VERSION &&
               shm->dllPid != 0 && shm->dllUnloaded == 0 &&
               (GetTickCount() - shm->dllHeartbeat) < 3000u;
    }

    std::string getStatus() const { return statusText; }
    DWORD getPid() const { return attachedPid; }
    HANDLE getDataEvent() const { return hDataEvent; }

    void ensureSharedMem() {
        if (!hCmdEvent) {
            hCmdEvent = CreateEventA(nullptr, FALSE, FALSE, SHM_CMD_EVENT_NAME);
        }
        if (!hAckEvent) {
            hAckEvent = CreateEventA(nullptr, FALSE, FALSE, SHM_ACK_EVENT_NAME);
        }
        if (!hDataEvent) {
            hDataEvent = CreateEventA(nullptr, FALSE, FALSE, SHM_DATA_EVENT_NAME);
        }
        if (shm) return;

        hMap = OpenFileMappingA(FILE_MAP_ALL_ACCESS, FALSE, SHM_NAME);
        if (!hMap) {
            hMap = CreateFileMappingA(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(ShmSharedState), SHM_NAME);
        }
        if (hMap) {
            shm = reinterpret_cast<ShmSharedState*>(MapViewOfFile(hMap, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(ShmSharedState)));
            if (shm && (shm->magic != SHM_MAGIC || shm->version != SHM_VERSION)) {
                std::memset(shm, 0, sizeof(ShmSharedState));
                shm->magic = SHM_MAGIC;
                shm->version = SHM_VERSION;
            }
        }
    }

    void tickConnect(const Databases& dbs) {
        ensureSharedMem();
        if (isConnected()) {
            DWORD curPid = shm->dllPid;
            if (attachedPid != curPid) {
                attachedPid = curPid;
                syncedKnownTypes = false;
                statusText = "Подключено к statsEdps.asi (PID " + std::to_string(curPid) + ")";
            }
            if (!syncedKnownTypes) syncKnownCarTypes(dbs);
            return;
        }

        uint32_t now = GetTickCount();
        if (now - lastConnectTryTick < 500u) return;
        lastConnectTryTick = now;

        attachedPid = 0;
        syncedKnownTypes = false;
        statusText = "Ожидание игры (поместите statsEdps.asi в папку scripts\\ игры)";
    }

    bool sendCommand(uint32_t cmdType, uint32_t p1 = 0, uint32_t p2 = 0, float fp = 0.0f,
                     bool waitAck = false, std::string* outMsg = nullptr, bool* outOk = nullptr) {
        if (!isConnected()) return false;
        if (waitAck && hAckEvent) ResetEvent(hAckEvent);

        uint32_t nextSeq = shm->cmdSeq + 1;
        shm->cmdType   = cmdType;
        shm->cmdParam1 = p1;
        shm->cmdParam2 = p2;
        shm->cmdFParam = fp;
        std::atomic_thread_fence(std::memory_order_release);
        shm->cmdSeq    = nextSeq;

        if (hCmdEvent) SetEvent(hCmdEvent);
        if (!waitAck) return true;

        uint32_t t0 = GetTickCount();
        while (shm->cmdAckSeq != nextSeq) {
            uint32_t elapsed = GetTickCount() - t0;
            if (elapsed >= 1500u) break;
            DWORD rem = 1500u - elapsed;
            if (hAckEvent) {
                WaitForSingleObject(hAckEvent, rem > 50u ? 50u : rem);
            } else {
                Sleep(1);
            }
            std::atomic_thread_fence(std::memory_order_acquire);
        }

        std::atomic_thread_fence(std::memory_order_acquire);
        if (shm->cmdAckSeq == nextSeq) {
            if (outOk)  *outOk  = (shm->cmdResultOk != 0);
            if (outMsg) *outMsg = shm->cmdResultMsg;
            return true;
        }
        return false;
    }

    void syncKnownCarTypes(const Databases& dbs) {
        if (!isConnected()) return;
        for (const auto& kv : dbs.profCars) {
            if (kv.second.bpCarType > 0) {
                uint32_t hVal = static_cast<uint32_t>(std::strtoul(kv.first.c_str(), nullptr, 16));
                if (hVal != 0) {
                    sendCommand(CMD_SYNC_KNOWN_CAR_TYPE, hVal, static_cast<uint32_t>(kv.second.bpCarType), 0.0f, true);
                }
            }
        }
        syncedKnownTypes = true;
    }

    bool readFastSnapshot(ShmSharedState& dst, uint32_t& ioLastFastSeq, bool& outChanged) const {
        outChanged = false;
        if (!isConnected()) return false;
        uint32_t s1 = shm->fastSeq;
        std::atomic_thread_fence(std::memory_order_acquire);
        if (s1 == 0 || (s1 & 1u) != 0) return false;
        if (s1 == ioLastFastSeq) return true;
        size_t fastBytes = offsetof(ShmSharedState, catalogSeq);
        std::memcpy(&dst, shm, fastBytes);
        std::atomic_thread_fence(std::memory_order_acquire);
        if (shm->fastSeq == s1) {
            ioLastFastSeq = s1;
            outChanged = true;
            return true;
        }
        return false;
    }

    bool readCatalogSnapshot(ShmSharedState& dst, uint32_t& ioLastCatSeq, bool& outChanged) const {
        outChanged = false;
        if (!isConnected()) return false;
        uint32_t s1 = shm->catalogSeq;
        std::atomic_thread_fence(std::memory_order_acquire);
        if (s1 == 0 || (s1 & 1u) != 0) return false;
        if (s1 == ioLastCatSeq) return true;
        std::memcpy(dst.catalogCarHash, shm->catalogCarHash, sizeof(dst.catalogCarHash));
        std::memcpy(dst.inspectSlots, shm->inspectSlots, sizeof(dst.inspectSlots));
        std::atomic_thread_fence(std::memory_order_acquire);
        if (shm->catalogSeq == s1) {
            ioLastCatSeq = s1;
            outChanged = true;
            return true;
        }
        return false;
    }

    // В ASI-режиме закрытие GUI не выгружает statsEdps.asi из nfs.exe —
    // повторный запуск statsEdps.exe мгновенно переподключится к работающей игре.
    void shutdownAndUnload() {
        if (hDataEvent) { CloseHandle(hDataEvent); hDataEvent = nullptr; }
        if (hAckEvent) { CloseHandle(hAckEvent); hAckEvent = nullptr; }
        if (hCmdEvent) { CloseHandle(hCmdEvent); hCmdEvent = nullptr; }
        if (shm) { UnmapViewOfFile(shm); shm = nullptr; }
        if (hMap) { CloseHandle(hMap); hMap = nullptr; }
        attachedPid = 0;
        syncedKnownTypes = false;
    }
};
