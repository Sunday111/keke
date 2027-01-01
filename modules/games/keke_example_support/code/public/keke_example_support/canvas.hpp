#pragma once
#include <algorithm>
#include <keke_game/game.hpp>

namespace arcade
{
using keke::Color;
using keke::V2;

struct Canvas
{
    keke::Frame& frame;
    void Rect(V2 center, V2 size, Color color, float angle = 0) const
    {
        frame.sprites.push_back({center, size, color, angle});
    }
    void Text(V2 top, std::string_view text, float pixel, Color ink) const
    {
        static constexpr std::string_view alphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-";
        static constexpr std::uint8_t glyphs[][7] = {
            {14, 17, 17, 31, 17, 17, 17}, {30, 17, 17, 30, 17, 17, 30}, {15, 16, 16, 16, 16, 16, 15},
            {30, 17, 17, 17, 17, 17, 30}, {31, 16, 16, 30, 16, 16, 31}, {31, 16, 16, 30, 16, 16, 16},
            {15, 16, 16, 23, 17, 17, 15}, {17, 17, 17, 31, 17, 17, 17}, {31, 4, 4, 4, 4, 4, 31},
            {7, 2, 2, 2, 2, 18, 12},      {17, 18, 20, 24, 20, 18, 17}, {16, 16, 16, 16, 16, 16, 31},
            {17, 27, 21, 21, 17, 17, 17}, {17, 25, 25, 21, 19, 19, 17}, {14, 17, 17, 17, 17, 17, 14},
            {30, 17, 17, 30, 16, 16, 16}, {14, 17, 17, 17, 21, 18, 13}, {30, 17, 17, 30, 20, 18, 17},
            {15, 16, 16, 14, 1, 1, 30},   {31, 4, 4, 4, 4, 4, 4},       {17, 17, 17, 17, 17, 17, 14},
            {17, 17, 17, 17, 17, 10, 4},  {17, 17, 17, 21, 21, 21, 10}, {17, 17, 10, 4, 10, 17, 17},
            {17, 17, 10, 4, 4, 4, 4},     {31, 1, 2, 4, 8, 16, 31},     {14, 17, 19, 21, 25, 17, 14},
            {4, 12, 4, 4, 4, 4, 14},      {30, 1, 1, 14, 16, 16, 31},   {30, 1, 1, 14, 1, 1, 30},
            {2, 6, 10, 18, 31, 2, 2},     {31, 16, 16, 30, 1, 1, 30},   {14, 16, 16, 30, 17, 17, 14},
            {31, 1, 2, 4, 8, 8, 8},       {14, 17, 17, 14, 17, 17, 14}, {14, 17, 17, 15, 1, 1, 14},
            {0, 0, 0, 31, 0, 0, 0}};
        static_assert(std::size(glyphs) == alphabet.size());
        float x = top.x() - (6.f * static_cast<float>(text.size()) - 1) * pixel * .5f;
        for (char ch : text)
        {
            auto index = alphabet.find(ch);
            if (index != alphabet.npos)
            {
                float y = top.y() + pixel * .5f;
                for (unsigned row : glyphs[index])
                {
                    for (int col = 0; col < 5;)
                    {
                        if (!(row & (16u >> col)))
                        {
                            ++col;
                            continue;
                        }
                        int first = col++;
                        while (col < 5 && (row & (16u >> col))) ++col;
                        Rect(
                            {x + static_cast<float>(first + col) * .5f * pixel, y},
                            {static_cast<float>(col - first) * pixel, pixel},
                            ink);
                    }
                    y += pixel;
                }
            }
            x += 6 * pixel;
        }
    }
};
}  // namespace arcade
