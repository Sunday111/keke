#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <limits>

namespace forge
{
struct Cell
{
    int x{}, y{};
    Cell operator+(Cell other) const { return {x + other.x, y + other.y}; }
    bool operator==(const Cell&) const = default;
};
constexpr Cell down{0, 1};
enum class Metal : std::uint8_t
{
    Empty,
    Copper,
    Ice,
    Stone
};

struct Piece
{
    std::array<Cell, 5> blocks{};
    int count{};
    Cell pivot{};

    Piece Shift(Cell delta) const
    {
        auto result = *this;
        result.pivot = pivot + delta;
        return result;
    }
    Piece Rotate() const
    {
        auto result = *this;
        for (auto& c : result.blocks) c = {-c.y, c.x};
        return result;
    }
    void Each(auto fn) const
    {
        for (int i = 0; i < count; ++i) fn(pivot + blocks[static_cast<std::size_t>(i)]);
    }
    bool Touches(const Piece& other) const
    {
        bool hit = false;
        Each(
            [&](Cell a)
            {
                other.Each(
                    [&](Cell b)
                    {
                        if (a == b) hit = true;
                    });
            });
        return hit;
    }
};

constexpr Piece Make(auto... cells)
{
    static_assert(sizeof...(cells) <= 5);
    return {{cells...}, sizeof...(cells), {}};
}

constexpr Cell left{-1, 0}, right{1, 0}, up{0, -1}, centre{};
constexpr std::array patterns{
    Make(left, centre, right, Cell{-1, -1}),
    Make(left, centre, right, Cell{1, -1}),
    Make(left, centre, up),
    Make(left, centre, right),
    Make(left, centre, right, up, down),
    Make(left, centre, right, Cell{-1, -1}, Cell{1, -1}),
    Make(left, centre, up, Cell{1, -1}),
    Make(centre, left, right, up),
    Make(centre, up, right, Cell{1, -1}),
    Make(left, centre, right, Cell{-2, 0}, Cell{2, 0})};

struct Board
{
    static constexpr int width = 16, height = 18;
    using Row = std::array<Metal, width>;
    std::array<Row, height> rows{};
    int margin{};
    Metal& At(Cell c) { return rows[static_cast<std::size_t>(c.y)][static_cast<std::size_t>(c.x)]; }
    bool Fits(const Piece& piece) const
    {
        bool fits = true;
        piece.Each(
            [&](Cell c)
            {
                if (c.x < margin || c.x >= width - margin || c.y < 0 || c.y >= height ||
                    rows[static_cast<std::size_t>(c.y)][static_cast<std::size_t>(c.x)] != Metal::Empty)
                    fits = false;
            });
        return fits;
    }
    void Settle(const Piece& piece, Metal metal)
    {
        piece.Each([&](Cell c) { At(c) = metal; });
    }
    Piece Landing(Piece piece, const Piece& other) const
    {
        if (!piece.count) return piece;
        while (Fits(piece.Shift(down)) && !piece.Shift(down).Touches(other)) piece = piece.Shift(down);
        return piece;
    }
    int Clear()
    {
        auto dest = rows.rbegin();
        for (auto it = rows.rbegin(); it != rows.rend(); ++it)
        {
            if (std::find(it->begin() + margin, it->end() - margin, Metal::Empty) == it->end() - margin) continue;
            *dest++ = *it;
        }
        int lines = static_cast<int>(rows.rend() - dest);
        std::fill(dest, rows.rend(), Row{});
        return lines;
    }
    int Cost() const
    {
        int holes = 0, total = 0, roughness = 0, highest = 0, last = 0;
        for (int x = margin; x < width - margin; ++x)
        {
            int rise = 0;
            int level = height;
            for (auto& row : rows)
            {
                if (row[static_cast<std::size_t>(x)] != Metal::Empty)
                {
                    if (!rise) rise = level;
                }
                else if (rise)
                    ++holes;
                --level;
            }
            highest = std::max(highest, rise);
            total += rise;
            if (x > margin) roughness += std::abs(rise - last);
            last = rise;
        }
        return holes * 55 + total * 3 + roughness * 5 + highest * 7;
    }
};

struct Intent
{
    int sideways{};
    bool rotate{}, soft{}, drop{};
};

inline Intent Partner(const Board& board, Piece piece, const Piece& human)
{
    auto projected = board;
    if (human.count) projected.Settle(board.Landing(human, piece), Metal::Copper);
    Intent best{};
    int bestCost = std::numeric_limits<int>::max();
    for (int turns = 0; turns < 4; ++turns, piece = piece.Rotate())
    {
        if (!board.Fits(piece) || piece.Touches(human)) break;
        for (int direction : {-1, 1})
        {
            for (int offset = 0; offset < Board::width; ++offset)
            {
                auto candidate = piece.Shift({direction * offset, 0});
                if (!board.Fits(candidate) || candidate.Touches(human)) break;
                auto landing = board.Landing(candidate, human);
                if (!projected.Fits(landing) || board.Fits(landing.Shift(down))) continue;
                auto trial = projected;
                trial.Settle(landing, Metal::Ice);
                const auto lines = trial.Clear();
                const int cost = trial.Cost() - lines * 150 + turns + offset;
                if (cost < bestCost)
                {
                    bestCost = cost;
                    best = {turns ? 0 : offset ? direction : 0, turns != 0, false, turns == 0 && offset == 0};
                }
            }
        }
    }
    return best;
}
}  // namespace forge
