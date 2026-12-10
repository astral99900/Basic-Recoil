// Pure logic with no OS calls, so it can be checked without Windows or a game.
// Movement values are integers in tenths of a pixel per tick (82 means 8.2 px).
#pragma once

#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <sstream>
#include <string>
#include <vector>

namespace recoil {

// Slider ranges are my own choice, not game data. Change them here if you need more.
inline constexpr int kDyMin = 0, kDyMax = 300;
inline constexpr int kDxMin = -100, kDxMax = 100;
inline constexpr int kIntervalMin = 1, kIntervalMax = 50;
inline constexpr std::size_t kMaxPresets = 12;
inline constexpr std::size_t kMaxNameBytes = 96;

// Turns tenths-of-a-pixel input into whole pixels and carries the remainder to the next tick.
class Accumulator {
public:
    void Reset() { rx_ = 0; ry_ = 0; }
    void Step(int dx10, int dy10, int& outX, int& outY) {
        rx_ += dx10;
        ry_ += dy10;
        outX = rx_ / 10;  // integer division truncates toward zero
        outY = ry_ / 10;
        rx_ -= outX * 10;
        ry_ -= outY * 10;
    }

private:
    int rx_ = 0;
    int ry_ = 0;
};

inline std::string FormatTenths(int v10) {
    const int a = v10 < 0 ? -v10 : v10;
    char buf[32];
    std::snprintf(buf, sizeof buf, "%s%d.%d", v10 < 0 ? "-" : "", a / 10, a % 10);
    return buf;
}

struct Preset {
    std::string name;  // UTF-8
    int dy10 = 0;
    int dx10 = 0;
    int interval = 10;
};

inline bool InRange(const Preset& p) {
    return p.dy10 >= kDyMin && p.dy10 <= kDyMax && p.dx10 >= kDxMin && p.dx10 <= kDxMax &&
           p.interval >= kIntervalMin && p.interval <= kIntervalMax;
}

inline std::string SanitizeName(std::string name) {
    for (char& c : name)
        if (c == '\t' || c == '\r' || c == '\n') c = ' ';
    if (name.size() > kMaxNameBytes) {
        std::size_t cut = kMaxNameBytes;
        while (cut > 0 && (static_cast<unsigned char>(name[cut]) & 0xC0) == 0x80) --cut;  // do not split a UTF-8 sequence
        name.resize(cut);
    }
    const auto first = name.find_first_not_of(' ');
    if (first == std::string::npos) return {};
    const auto last = name.find_last_not_of(' ');
    return name.substr(first, last - first + 1);
}

inline bool ParseInt(const std::string& s, int& out) {
    if (s.empty()) return false;
    char* end = nullptr;
    const long v = std::strtol(s.c_str(), &end, 10);
    if (end == s.c_str() || *end != '\0' || v < -1000000 || v > 1000000) return false;
    out = static_cast<int>(v);
    return true;
}

// File format: one preset per line, "name<TAB>dy10<TAB>dx10<TAB>interval". Bad lines are skipped.
inline std::vector<Preset> ParsePresets(const std::string& text) {
    std::vector<Preset> out;
    std::istringstream in(text);
    std::string line;
    while (std::getline(in, line) && out.size() < kMaxPresets) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        std::vector<std::string> f;
        std::size_t pos = 0;
        while (true) {
            const auto tab = line.find('\t', pos);
            if (tab == std::string::npos) { f.push_back(line.substr(pos)); break; }
            f.push_back(line.substr(pos, tab - pos));
            pos = tab + 1;
        }
        if (f.size() != 4) continue;
        Preset p;
        p.name = SanitizeName(f[0]);
        if (p.name.empty() || !ParseInt(f[1], p.dy10) || !ParseInt(f[2], p.dx10) || !ParseInt(f[3], p.interval) ||
            !InRange(p))
            continue;
        out.push_back(std::move(p));
    }
    return out;
}

inline std::string SerializePresets(const std::vector<Preset>& v) {
    std::string s;
    for (const Preset& p : v)
        s += p.name + '\t' + std::to_string(p.dy10) + '\t' + std::to_string(p.dx10) + '\t' + std::to_string(p.interval) + '\n';
    return s;
}

// Replaces a preset with the same name, or appends a new one. Returns false if the limit is reached.
inline bool UpsertPreset(std::vector<Preset>& v, const Preset& p) {
    for (Preset& e : v)
        if (e.name == p.name) { e = p; return true; }
    if (v.size() >= kMaxPresets) return false;
    v.push_back(p);
    return true;
}

}  // namespace recoil
