#pragma once

#include "capture/VideoFrame.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <new>
#include <vector>

#if defined(__SSE2__)
#include <emmintrin.h>
#endif

namespace llcv::diagnostics {

class ContentFrameRateMonitor {
public:
    static constexpr int kUnavailable = -1;
    static constexpr int64_t kWindowUs = 990'000;
    static constexpr int64_t kMaxGapUs = 125'000;

    bool LastComparable() const { return lastComparable_; }
    bool LastSame() const { return lastSame_; }

    void Reset() {
        lastComparable_ = false;
        previousArrival_ = 0;
        previousSequence_ = 0;
        windowStart_ = 0;
        changes_ = 0;
        rateTenths_ = kUnavailable;
        allocationFailed_ = false;
    }

    int Observe(const capture::VideoFrame& frame, int64_t arrivalUs, uint64_t sequence, unsigned windowAlignment = 1) {
        lastComparable_ = false;
        if (allocationFailed_) return kUnavailable;
        Compare compare = Compare::Tolerant;
        switch (frame.layout) {
        case capture::FrameLayout::Nv12:
        case capture::FrameLayout::Yuyv:
        case capture::FrameLayout::Uyvy:
        case capture::FrameLayout::Yuv3Plane: compare = Compare::Tolerant; break;
        case capture::FrameLayout::P010: compare = Compare::TenBit; break;
        case capture::FrameLayout::Bgr24:
        case capture::FrameLayout::Rgb24: compare = Compare::Exact; break;
        case capture::FrameLayout::Bgr32: compare = Compare::IgnoreFourth; break;
        }
        if (arrivalUs <= 0 || !sequence || frame.planeCount < 1 || frame.planeCount > 3) {
            Reset();
            return kUnavailable;
        }
        Shape shape{frame.layout, frame.planeCount, {}};
        for (int i = 0; i < frame.planeCount; ++i) {
            const capture::FramePlane& plane = frame.planes[static_cast<size_t>(i)];
            if (plane.stride <= 0 || plane.height <= 0 || plane.stride > 65536 || plane.height > 16384 ||
                plane.data.size() < static_cast<size_t>(plane.stride) * static_cast<size_t>(plane.height) ||
                (compare == Compare::TenBit && (plane.stride & 1))) {
                Reset();
                return kUnavailable;
            }
            shape.planes[static_cast<size_t>(i)] = {plane.stride, plane.height};
        }
        const bool discontinuity = !previousArrival_ || arrivalUs <= previousArrival_ ||
                                   arrivalUs - previousArrival_ > kMaxGapUs || sequence != previousSequence_ + 1 ||
                                   shape != shape_;
        previousArrival_ = arrivalUs;
        previousSequence_ = sequence;
        compare_ = compare;
        if (discontinuity) {
            shape_ = shape;
            windowStart_ = arrivalUs;
            windowSequence_ = sequence;
            changes_ = 0;
            rateTenths_ = kUnavailable;
            BuildRows(frame);
            try {
                reference_.resize(referenceBytes_);
            } catch (const std::bad_alloc&) {
                allocationFailed_ = true;
                return kUnavailable;
            }
            Copy(frame);
            return kUnavailable;
        }
        lastComparable_ = true;
        lastSame_ = true;
        for (size_t row = 0; row < rowCount_; ++row) {
            const SampleRow& sample = rows_[row];
            const uint8_t* current = frame.planes[static_cast<size_t>(sample.plane)].data.data() + sample.offset;
            if (!SameRow(current, reference_.data() + sample.reference, sample.bytes, compare_)) {
                lastSame_ = false;
                ++changes_;
                Copy(frame);
                break;
            }
        }
        if (const int64_t elapsed = arrivalUs - windowStart_;
            elapsed >= kWindowUs && (windowAlignment <= 1 || (sequence - windowSequence_) % windowAlignment == 0)) {
            const int64_t rounded = (changes_ * 10'000'000 + elapsed / 2) / elapsed;
            rateTenths_ = static_cast<int>(std::min<int64_t>(rounded, 9999));
            windowStart_ = arrivalUs;
            windowSequence_ = sequence;
            changes_ = 0;
        }
        return rateTenths_;
    }

private:
    enum class Compare { Exact, Tolerant, TenBit, IgnoreFourth };

    struct Shape {
        capture::FrameLayout layout = capture::FrameLayout::Nv12;
        int planeCount = 0;
        std::array<std::array<int, 2>, 3> planes{};
        bool operator==(const Shape&) const = default;
    };

    struct SampleRow {
        int plane = 0;
        size_t offset = 0;
        size_t reference = 0;
        size_t bytes = 0;
    };

    void BuildRows(const capture::VideoFrame& frame) {
        rowCount_ = 0;
        referenceBytes_ = 0;
        for (int i = 0; i < frame.planeCount; ++i) {
            const capture::FramePlane& plane = frame.planes[static_cast<size_t>(i)];
            const int limit = i == 0 ? 64 : 32;
            const int count = std::min(plane.height, limit);
            for (int n = 0; n < count; ++n) {
                const int row = count > 1 ? n * (plane.height - 1) / (count - 1) : 0;
                const size_t bytes = static_cast<size_t>(plane.stride);
                rows_[rowCount_++] = {i, static_cast<size_t>(row) * bytes, referenceBytes_, bytes};
                referenceBytes_ += bytes;
            }
        }
    }

    void Copy(const capture::VideoFrame& frame) {
        for (size_t row = 0; row < rowCount_; ++row) {
            const SampleRow& sample = rows_[row];
            std::memcpy(reference_.data() + sample.reference,
                        frame.planes[static_cast<size_t>(sample.plane)].data.data() + sample.offset, sample.bytes);
        }
    }

    static bool SameRow(const uint8_t* a, const uint8_t* b, size_t bytes, Compare compare) {
        if (std::memcmp(a, b, bytes) == 0) return true;
        if (compare == Compare::Exact) return false;
        size_t i = 0;
        if (compare == Compare::IgnoreFourth) {
#if defined(__SSE2__)
            const __m128i mask = _mm_set1_epi32(0x00ffffff);
            const __m128i zero = _mm_setzero_si128();
            for (; bytes - i >= 16; i += 16) {
                const __m128i x = _mm_loadu_si128(reinterpret_cast<const __m128i*>(a + i));
                const __m128i y = _mm_loadu_si128(reinterpret_cast<const __m128i*>(b + i));
                const __m128i delta = _mm_and_si128(_mm_xor_si128(x, y), mask);
                if (_mm_movemask_epi8(_mm_cmpeq_epi8(delta, zero)) != 0xffff) return false;
            }
#endif
            for (; i + 4 <= bytes; i += 4) {
                if (std::memcmp(a + i, b + i, 3) != 0) return false;
            }
            return true;
        }
        constexpr int tolerance = 3;
        if (compare == Compare::TenBit) {
#if defined(__SSE2__)
            const __m128i limit = _mm_set1_epi16(tolerance);
            const __m128i zero = _mm_setzero_si128();
            for (; bytes - i >= 16; i += 16) {
                const __m128i x = _mm_srli_epi16(_mm_loadu_si128(reinterpret_cast<const __m128i*>(a + i)), 6);
                const __m128i y = _mm_srli_epi16(_mm_loadu_si128(reinterpret_cast<const __m128i*>(b + i)), 6);
                const __m128i delta = _mm_or_si128(_mm_subs_epu16(x, y), _mm_subs_epu16(y, x));
                if (_mm_movemask_epi8(_mm_cmpeq_epi16(_mm_subs_epu16(delta, limit), zero)) != 0xffff) return false;
            }
#endif
            for (; i + 2 <= bytes; i += 2) {
                const int delta = ((a[i + 1] << 2) | (a[i] >> 6)) - ((b[i + 1] << 2) | (b[i] >> 6));
                if (delta < -tolerance || delta > tolerance) return false;
            }
            return true;
        }
#if defined(__SSE2__)
        const __m128i limit = _mm_set1_epi8(tolerance);
        const __m128i zero = _mm_setzero_si128();
        for (; bytes - i >= 16; i += 16) {
            const __m128i x = _mm_loadu_si128(reinterpret_cast<const __m128i*>(a + i));
            const __m128i y = _mm_loadu_si128(reinterpret_cast<const __m128i*>(b + i));
            const __m128i delta = _mm_or_si128(_mm_subs_epu8(x, y), _mm_subs_epu8(y, x));
            if (_mm_movemask_epi8(_mm_cmpeq_epi8(_mm_subs_epu8(delta, limit), zero)) != 0xffff) return false;
        }
#endif
        for (; i < bytes; ++i) {
            const int delta = static_cast<int>(a[i]) - static_cast<int>(b[i]);
            if (delta < -tolerance || delta > tolerance) return false;
        }
        return true;
    }

    std::array<SampleRow, 128> rows_{};
    size_t rowCount_ = 0;
    size_t referenceBytes_ = 0;
    std::vector<uint8_t> reference_;
    Shape shape_;
    Compare compare_ = Compare::Tolerant;
    int64_t previousArrival_ = 0;
    int64_t windowStart_ = 0;
    int64_t changes_ = 0;
    uint64_t previousSequence_ = 0;
    uint64_t windowSequence_ = 0;
    int rateTenths_ = kUnavailable;
    bool allocationFailed_ = false;
    bool lastComparable_ = false;
    bool lastSame_ = false;
};

}
