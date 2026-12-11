#include "core/StructXRay.hpp"

#include <algorithm>
#include <numeric>
#include <sstream>

namespace cviz {

namespace {

int roundUp(int value, int align) {
    if (align <= 1) return value;
    const int rem = value % align;
    return rem == 0 ? value : (value + (align - rem));
}

} // namespace

StructXRayAnalysis StructXRay::analyze(const StructLayoutInfo& info) {
    StructXRayAnalysis res;
    res.name = info.name;
    res.totalSize = std::max(0, info.totalSize);
    res.alignment = std::max(1, info.alignment);

    // Sort fields by byteOffset preserving declaration order on ties (bitfields/zero-size)
    std::vector<StructFieldLayout> sorted = info.fields;
    std::stable_sort(sorted.begin(), sorted.end(), [](const StructFieldLayout& a, const StructFieldLayout& b) {
        return a.byteOffset < b.byteOffset;
    });

    int cursor = 0;
    for (const auto& f : sorted) {
        const int fStart = std::max(0, f.byteOffset);
        const int fSize = std::max(0, f.byteSize);
        if (fStart > cursor) {
            LayoutSegment pad;
            pad.startByte = cursor;
            pad.byteSize = fStart - cursor;
            pad.isPadding = true;
            pad.label = "padding";
            res.paddingBytes += pad.byteSize;
            res.segments.push_back(std::move(pad));
        }
        if (fSize > 0) {
            LayoutSegment seg;
            seg.startByte = fStart;
            seg.byteSize = fSize;
            seg.isPadding = false;
            seg.label = f.name;
            seg.typeName = f.typeName;
            seg.alignment = std::max(1, f.alignment);
            res.fieldBytes += fSize;
            res.segments.push_back(std::move(seg));
        }
        cursor = std::max(cursor, fStart + fSize);
    }

    if (res.totalSize == 0 && cursor > 0) {
        res.totalSize = cursor;
    }
    if (res.totalSize > cursor) {
        LayoutSegment tail;
        tail.startByte = cursor;
        tail.byteSize = res.totalSize - cursor;
        tail.isPadding = true;
        tail.label = "tail padding";
        res.paddingBytes += tail.byteSize;
        res.segments.push_back(std::move(tail));
    }

    if (res.totalSize > 0) {
        res.wastedPercent = (100.0 * static_cast<double>(res.paddingBytes)) / static_cast<double>(res.totalSize);
    }

    // Optimal packing simulation: sort descending by (alignment, byteSize)
    std::vector<size_t> order(info.fields.size());
    std::iota(order.begin(), order.end(), 0);
    std::stable_sort(order.begin(), order.end(), [&](size_t ia, size_t ib) {
        const auto& a = info.fields[ia];
        const auto& b = info.fields[ib];
        const int aa = std::max(1, a.alignment);
        const int ab = std::max(1, b.alignment);
        if (aa != ab) return aa > ab;
        if (a.byteSize != b.byteSize) return a.byteSize > b.byteSize;
        return ia < ib;
    });

    int optOffset = 0;
    int maxAlign = res.alignment;
    int optFieldBytes = 0;
    for (size_t idx : order) {
        StructFieldLayout f = info.fields[idx];
        const int al = std::max(1, f.alignment);
        maxAlign = std::max(maxAlign, al);
        optOffset = roundUp(optOffset, al);
        f.byteOffset = optOffset;
        optOffset += std::max(0, f.byteSize);
        optFieldBytes += std::max(0, f.byteSize);
        res.optimalOrder.push_back(std::move(f));
    }

    res.optimalTotalSize = sorted.empty() ? res.totalSize : roundUp(optOffset, maxAlign);
    res.optimalPaddingBytes = std::max(0, res.optimalTotalSize - optFieldBytes);
    res.bytesSaved = std::max(0, res.totalSize - res.optimalTotalSize);

    if (res.bytesSaved > 0) {
        std::ostringstream oss;
        oss << "Reorder fields to save " << res.bytesSaved << "B ("
            << res.totalSize << "B \u2192 " << res.optimalTotalSize << "B): ";
        for (size_t i = 0; i < res.optimalOrder.size(); ++i) {
            if (i > 0) oss << ", ";
            oss << res.optimalOrder[i].name;
        }
        res.suggestionText = oss.str();
    } else if (!info.fields.empty()) {
        std::ostringstream oss;
        oss << "Layout is pack-optimal (" << res.totalSize << "B";
        if (res.paddingBytes > 0) {
            oss << ", " << res.paddingBytes << "B alignment padding";
        }
        oss << ").";
        res.suggestionText = oss.str();
    } else {
        res.suggestionText = "No fields to analyze.";
    }

    return res;
}

} // namespace cviz
