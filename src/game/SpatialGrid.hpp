#pragma once

#include <array>
#include <cstdint>
#include <vector>

namespace nd {

/// Fixed 120px spatial hash grid (11 x 8 = 88 cells for 1200x800 arena).
/// O(1) clear + insert with zero heap allocations per frame once warmed up.
class SpatialGrid {
public:
    static constexpr float kCellSize = 120.0f;
    static constexpr float kInvCellSize = 1.0f / kCellSize;
    static constexpr int kCols = 11;
    static constexpr int kRows = 8;
    static constexpr int kCellCount = kCols * kRows;

    struct Entry {
        std::uint32_t index = 0;
        float x = 0.0f;
        float y = 0.0f;
        float radius = 0.0f;
        std::uint32_t uid = 0;
    };

    SpatialGrid() {
        for (auto& cell : cells_) {
            cell.reserve(16);
        }
    }

    void clear() noexcept {
        for (auto& cell : cells_) {
            cell.clear();
        }
    }

    void insert(std::uint32_t index, float x, float y, float radius, std::uint32_t uid) noexcept {
        const float pad = radius + 8.0f;
        int x0 = static_cast<int>((x - pad) * kInvCellSize);
        int x1 = static_cast<int>((x + pad) * kInvCellSize);
        int y0 = static_cast<int>((y - pad) * kInvCellSize);
        int y1 = static_cast<int>((y + pad) * kInvCellSize);
        if (x0 < 0) x0 = 0;
        if (x1 >= kCols) x1 = kCols - 1;
        if (y0 < 0) y0 = 0;
        if (y1 >= kRows) y1 = kRows - 1;

        const Entry item{index, x, y, radius, uid};
        for (int cy = y0; cy <= y1; ++cy) {
            const int row_off = cy * kCols;
            for (int cx = x0; cx <= x1; ++cx) {
                cells_[static_cast<std::size_t>(row_off + cx)].push_back(item);
            }
        }
    }

    const std::vector<Entry>& query_point(float x, float y) const noexcept {
        int cx = static_cast<int>(x * kInvCellSize);
        int cy = static_cast<int>(y * kInvCellSize);
        if (cx < 0) cx = 0;
        else if (cx >= kCols) cx = kCols - 1;
        if (cy < 0) cy = 0;
        else if (cy >= kRows) cy = kRows - 1;
        return cells_[static_cast<std::size_t>(cy * kCols + cx)];
    }

private:
    std::array<std::vector<Entry>, kCellCount> cells_{};
};

}  // namespace nd
