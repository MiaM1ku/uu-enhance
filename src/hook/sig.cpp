#include "hook/sig.h"
#include "core/log.h"
#include <cstring>
#include <cstdlib>
#include <vector>

namespace sig {
namespace {

// 解析 "48 8B ?? 05" 形式；返回 false 表示格式错误。
bool parse(const char* text, std::vector<unsigned char>& bytes, std::vector<bool>& mask) {
    bytes.clear();
    mask.clear();
    if (!text) return false;
    const char* p = text;
    while (*p) {
        while (*p == ' ') ++p;
        if (!*p) break;
        if (p[0] == '?' && p[1] == '?') {
            bytes.push_back(0);
            mask.push_back(false);
            p += 2;
        } else {
            char* end = nullptr;
            const unsigned long v = std::strtoul(p, &end, 16);
            if (end == p || v > 0xFF) return false;
            bytes.push_back((unsigned char)v);
            mask.push_back(true);
            p = end;
        }
    }
    return !bytes.empty();
}

// 最长连续定值段做锚点，先定位再逐字节校验。
struct Anchor {
    size_t start, len;
};

Anchor longest_run(const std::vector<bool>& mask) {
    Anchor best{0, 0};
    size_t i = 0;
    while (i < mask.size()) {
        if (!mask[i]) { ++i; continue; }
        size_t j = i;
        while (j < mask.size() && mask[j]) ++j;
        if (j - i > best.len) best = {i, j - i};
        i = j;
    }
    return best;
}

}  // namespace

bool match_at(uintptr_t ea, const char* pattern) {
    std::vector<unsigned char> bytes;
    std::vector<bool> mask;
    if (!parse(pattern, bytes, mask)) return false;
    const auto* p = (const unsigned char*)ea;
    for (size_t i = 0; i < bytes.size(); ++i)
        if (mask[i] && p[i] != bytes[i]) return false;
    return true;
}

bool is_func_start(const resolver::ModRange& r, uintptr_t ea) {
    if (!r.pdata_beg || !r.pdata_end) return false;
    const uint32_t rva = (uint32_t)(ea - r.img_beg);
    auto* tbl = (const RUNTIME_FUNCTION*)r.pdata_beg;
    const size_t n = (r.pdata_end - r.pdata_beg) / sizeof(RUNTIME_FUNCTION);
    size_t lo = 0, hi = n;
    while (lo < hi) {
        const size_t mid = (lo + hi) / 2;
        if (tbl[mid].BeginAddress < rva) lo = mid + 1;
        else hi = mid;
    }
    return lo < n && tbl[lo].BeginAddress == rva;
}

uintptr_t locate(const resolver::ModRange& r, const char* name, const char* pattern, uintptr_t preferNear) {
    std::vector<unsigned char> bytes;
    std::vector<bool> mask;
    if (!parse(pattern, bytes, mask)) {
        uu_log("sig %s: bad pattern", name);
        return 0;
    }
    if (!r.text_beg || r.text_end <= r.text_beg + bytes.size()) return 0;

    const Anchor a = longest_run(mask);
    if (a.len < 4) {
        uu_log("sig %s: anchor too short (%zu)", name, a.len);
        return 0;
    }
    const unsigned char* anchor = &bytes[a.start];
    const unsigned char* beg = (const unsigned char*)r.text_beg;
    const unsigned char* end = (const unsigned char*)r.text_end;
    const size_t patLen = bytes.size();
    const unsigned char* limit = end - patLen;

    std::vector<uintptr_t> hits;
    const unsigned char* cur = beg;
    while (cur <= limit) {
        // 逐个候选起点：先在候选区间里定位锚点首字节，再回推起点
        const unsigned char* found = (const unsigned char*)std::memchr(
            cur + a.start, anchor[0], (size_t)(limit - cur) + 1);
        if (!found) break;
        const unsigned char* p = found - a.start;
        if (std::memcmp(found, anchor, a.len) == 0) {
            bool ok = true;
            for (size_t i = 0; i < patLen && ok; ++i)
                if (mask[i] && p[i] != bytes[i]) ok = false;
            if (ok) {
                hits.push_back((uintptr_t)p);
                if (hits.size() >= 16) break;
            }
        }
        cur = p + 1;
    }

    if (hits.empty()) {
        uu_log("sig %s: no match", name);
        return 0;
    }
    if (hits.size() == 1) return hits[0];

    // 多命中：优先离参考点最近的，其次优先 .pdata 函数入口
    uintptr_t best = 0;
    long long bestScore = -1;
    for (uintptr_t h : hits) {
        long long score = 0;
        if (preferNear) {
            const long long d = (long long)h - (long long)preferNear;
            score = -(d < 0 ? -d : d);
        }
        if (is_func_start(r, h)) score += 1;
        if (score > bestScore) { bestScore = score; best = h; }
    }
    uu_log("sig %s: %zu hits, picked 0x%llX", name, hits.size(), (unsigned long long)best);
    return best;
}

}  // namespace sig
