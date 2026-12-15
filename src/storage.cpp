#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <climits>
#include <cmath>
#include <string>
#include <unordered_set>
#include <utility>

#include "document.h"
#include "json.hpp"

namespace {

using Json = nlohmann::json;
constexpr double kMaxCoord = 10000000.0;
constexpr int kMaxId = INT_MAX - 1;

struct ScopedHandle {
    HANDLE h = INVALID_HANDLE_VALUE;
    explicit ScopedHandle(HANDLE value) : h(value) {}
    ~ScopedHandle() {
        if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
    }
    ScopedHandle(const ScopedHandle&) = delete;
    ScopedHandle& operator=(const ScopedHandle&) = delete;
};

bool utf8ToWide(const std::string& s, std::wstring& out) {
    if (s.empty()) {
        out.clear();
        return true;
    }
    if (s.size() > static_cast<size_t>(INT_MAX)) return false;
    const int len = static_cast<int>(s.size());
    const int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s.data(), len, nullptr, 0);
    if (n <= 0) return false;
    out.resize(static_cast<size_t>(n));
    return MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s.data(), len, out.data(), n) == n;
}

bool wideToUtf8(const std::wstring& s, std::string& out) {
    if (s.empty()) {
        out.clear();
        return true;
    }
    if (s.size() > static_cast<size_t>(INT_MAX)) return false;
    const int len = static_cast<int>(s.size());
    const int n = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, s.data(), len, nullptr, 0, nullptr, nullptr);
    if (n <= 0) return false;
    out.resize(static_cast<size_t>(n));
    return WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, s.data(), len, out.data(), n, nullptr, nullptr) == n;
}

bool readInt(const Json& obj, const char* key, int& out) {
    if (!obj.is_object()) return false;
    const auto it = obj.find(key);
    if (it == obj.end() || !it->is_number_integer()) return false;
    if (it->is_number_unsigned()) {
        const unsigned long long v = it->get<unsigned long long>();
        if (v > static_cast<unsigned long long>(INT_MAX)) return false;
        out = static_cast<int>(v);
    } else {
        const long long v = it->get<long long>();
        if (v < INT_MIN || v > INT_MAX) return false;
        out = static_cast<int>(v);
    }
    return true;
}

bool readNumber(const Json& obj, const char* key, double& out) {
    if (!obj.is_object()) return false;
    const auto it = obj.find(key);
    if (it == obj.end() || !it->is_number()) return false;
    out = it->get<double>();
    return std::isfinite(out);
}

bool readBool(const Json& obj, const char* key, bool& out) {
    if (!obj.is_object()) return false;
    const auto it = obj.find(key);
    if (it == obj.end() || !it->is_boolean()) return false;
    out = it->get<bool>();
    return true;
}

bool readText(const Json& obj, const char* key, std::wstring& out) {
    if (!obj.is_object()) return false;
    const auto it = obj.find(key);
    if (it == obj.end() || !it->is_string()) return false;
    return utf8ToWide(it->get<std::string>(), out);
}

bool coordOk(float v) {
    return std::isfinite(v) && v >= -kMaxCoord && v <= kMaxCoord;
}

bool sizeOk(float v) {
    return std::isfinite(v) && v > 0.0f && v <= kMaxCoord;
}

bool validEnd(const End& e, const std::unordered_set<int>& boxIds) {
    if (e.box < 0) return false;
    if (e.box == 0) return coordOk(e.u) && coordOk(e.v);
    if (boxIds.find(e.box) == boxIds.end()) return false;
    if (!std::isfinite(e.u) || !std::isfinite(e.v)) return false;
    if (e.u < 0.0f || e.u > 1.0f || e.v < 0.0f || e.v > 1.0f) return false;
    return e.u == 0.0f || e.u == 1.0f || e.v == 0.0f || e.v == 1.0f;
}

bool validateDocument(const Document& doc) {
    std::unordered_set<int> ids;
    std::unordered_set<int> boxIds;
    for (const Box& b : doc.boxes) {
        if (b.id <= 0 || b.id > kMaxId || !ids.insert(b.id).second) return false;
        if (!coordOk(b.x) || !coordOk(b.y) || !sizeOk(b.w) || !sizeOk(b.h)) return false;
        boxIds.insert(b.id);
    }
    for (const Line& ln : doc.lines) {
        if (ln.id <= 0 || ln.id > kMaxId || !ids.insert(ln.id).second) return false;
        if (!validEnd(ln.a, boxIds) || !validEnd(ln.b, boxIds)) return false;
    }
    return true;
}

bool parseEnd(const Json& j, End& e) {
    if (!j.is_object()) return false;
    double u = 0.0, v = 0.0;
    if (!readInt(j, "box", e.box) || !readNumber(j, "u", u) || !readNumber(j, "v", v)) return false;
    if (u < -kMaxCoord || u > kMaxCoord || v < -kMaxCoord || v > kMaxCoord) return false;
    e.u = static_cast<float>(u);
    e.v = static_cast<float>(v);
    return std::isfinite(e.u) && std::isfinite(e.v);
}

bool parseBox(const Json& j, Box& b) {
    if (!j.is_object()) return false;
    double x = 0.0, y = 0.0, w = 0.0, h = 0.0;
    if (!readInt(j, "id", b.id) ||
        !readNumber(j, "x", x) || !readNumber(j, "y", y) ||
        !readNumber(j, "w", w) || !readNumber(j, "h", h)) {
        return false;
    }
    b.x = static_cast<float>(x);
    b.y = static_cast<float>(y);
    b.w = static_cast<float>(w);
    b.h = static_cast<float>(h);
    return readText(j, "text", b.text);
}

bool parseLine(const Json& j, Line& ln) {
    if (!j.is_object() || !readInt(j, "id", ln.id)) return false;
    const auto a = j.find("a");
    const auto b = j.find("b");
    if (a == j.end() || b == j.end() || !parseEnd(*a, ln.a) || !parseEnd(*b, ln.b)) return false;
    return readBool(j, "arrowA", ln.arrowA) &&
           readBool(j, "arrowB", ln.arrowB) &&
           readBool(j, "dashed", ln.dashed) &&
           readText(j, "text", ln.text);
}

bool readFileUtf8(const std::wstring& path, std::string& out) {
    if (path.empty()) return false;
    ScopedHandle h(CreateFileW(path.c_str(), GENERIC_READ,
                               FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                               nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr));
    if (h.h == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER size{};
    if (!GetFileSizeEx(h.h, &size) || size.QuadPart < 0) return false;
    if (static_cast<unsigned long long>(size.QuadPart) > static_cast<unsigned long long>(out.max_size())) return false;
    out.resize(static_cast<size_t>(size.QuadPart));
    size_t pos = 0;
    while (pos < out.size()) {
        const DWORD want = static_cast<DWORD>(std::min<size_t>(out.size() - pos, 1u << 20));
        DWORD got = 0;
        if (!ReadFile(h.h, out.data() + pos, want, &got, nullptr) || got == 0) return false;
        pos += got;
    }
    return true;
}

bool writeFileAtomic(const std::wstring& path, const std::string& data) {
    if (path.empty()) return false;
    static std::atomic<unsigned> sequence{0};
    const unsigned long long ticks = static_cast<unsigned long long>(GetTickCount64());
    const unsigned long long pid = static_cast<unsigned long long>(GetCurrentProcessId());
    std::wstring temp;
    HANDLE h = INVALID_HANDLE_VALUE;
    for (int attempt = 0; attempt < 100; ++attempt) {
        const unsigned n = sequence.fetch_add(1, std::memory_order_relaxed);
        temp = path + L".tmp." + std::to_wstring(pid) + L"." + std::to_wstring(ticks) + L"." + std::to_wstring(n);
        h = CreateFileW(temp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h != INVALID_HANDLE_VALUE) break;
        const DWORD err = GetLastError();
        if (err != ERROR_FILE_EXISTS && err != ERROR_ALREADY_EXISTS) return false;
    }
    if (h == INVALID_HANDLE_VALUE) return false;

    bool ok = true;
    size_t pos = 0;
    while (ok && pos < data.size()) {
        const DWORD want = static_cast<DWORD>(std::min<size_t>(data.size() - pos, 1u << 20));
        DWORD wrote = 0;
        if (!WriteFile(h, data.data() + pos, want, &wrote, nullptr) || wrote != want) {
            ok = false;
        } else {
            pos += wrote;
        }
    }
    if (ok && !FlushFileBuffers(h)) ok = false;
    if (!CloseHandle(h)) ok = false;
    if (!ok) {
        DeleteFileW(temp.c_str());
        return false;
    }
    if (!MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(temp.c_str());
        return false;
    }
    return true;
}

Json endJson(const End& e) {
    Json j;
    j["box"] = e.box;
    j["u"] = e.u;
    j["v"] = e.v;
    return j;
}

} // namespace

bool loadJson(const std::wstring& path, Document& doc) {
    try {
        std::string bytes;
        if (!readFileUtf8(path, bytes)) return false;
        const Json root = Json::parse(bytes);
        if (!root.is_object()) return false;
        int version = 0;
        if (!readInt(root, "version", version) || version != 1) return false;
        const auto boxesIt = root.find("boxes");
        const auto linesIt = root.find("lines");
        if (boxesIt == root.end() || !boxesIt->is_array() ||
            linesIt == root.end() || !linesIt->is_array()) {
            return false;
        }

        Document tmp;
        tmp.boxes.reserve(boxesIt->size());
        for (const Json& jb : *boxesIt) {
            Box b;
            if (!parseBox(jb, b)) return false;
            tmp.boxes.push_back(std::move(b));
        }
        tmp.lines.reserve(linesIt->size());
        for (const Json& jl : *linesIt) {
            Line ln;
            if (!parseLine(jl, ln)) return false;
            tmp.lines.push_back(std::move(ln));
        }
        if (!validateDocument(tmp)) return false;

        int maxId = 0;
        for (const Box& b : tmp.boxes) maxId = std::max(maxId, b.id);
        for (const Line& ln : tmp.lines) maxId = std::max(maxId, ln.id);
        tmp.nextId = maxId + 1;
        doc = std::move(tmp);
        return true;
    } catch (...) {
        return false;
    }
}

bool saveJson(const std::wstring& path, const Document& doc) {
    try {
        if (!validateDocument(doc)) return false;
        Json root;
        root["version"] = 1;

        Json boxes = Json::array();
        for (const Box& b : doc.boxes) {
            std::string text;
            if (!wideToUtf8(b.text, text)) return false;
            Json jb;
            jb["id"] = b.id;
            jb["x"] = b.x;
            jb["y"] = b.y;
            jb["w"] = b.w;
            jb["h"] = b.h;
            jb["text"] = std::move(text);
            boxes.push_back(std::move(jb));
        }

        Json lines = Json::array();
        for (const Line& ln : doc.lines) {
            std::string text;
            if (!wideToUtf8(ln.text, text)) return false;
            Json jl;
            jl["id"] = ln.id;
            jl["a"] = endJson(ln.a);
            jl["b"] = endJson(ln.b);
            jl["arrowA"] = ln.arrowA;
            jl["arrowB"] = ln.arrowB;
            jl["dashed"] = ln.dashed;
            jl["text"] = std::move(text);
            lines.push_back(std::move(jl));
        }

        root["boxes"] = std::move(boxes);
        root["lines"] = std::move(lines);
        const std::string bytes = root.dump(2, ' ', false) + "\n";
        return writeFileAtomic(path, bytes);
    } catch (...) {
        return false;
    }
}
