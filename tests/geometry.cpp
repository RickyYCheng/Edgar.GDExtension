// SPDX-FileCopyrightText: 2026 RickyYCheng
// SPDX-License-Identifier: MIT

#include <edgar/geometry.h>

#include <iostream>
#include <set>

namespace {
using Point = Edgar::Vector2Int;
using Ring = std::vector<Point>;
using Polygon = Edgar::PolygonGrid2D;

void check(bool valid, const char *message) {
    if (!valid) {
        throw std::logic_error(message);
    }
}

void invalid(const Ring &ring) {
    try {
        const Polygon polygon(ring);
    } catch (const std::invalid_argument &) {
        return;
    }
    throw std::logic_error("An invalid polygon was accepted");
}

void check_limit_room() {
    // A one-cell wall around a 70 by 60 void, with a corner in common.
    Ring points = {{0, 0}, {70, 0}, {70, 60}, {0, 60}, {0, 0},
                   {-1, 0}, {-1, 61}, {71, 61}, {71, -1}, {0, -1}};
    for (size_t i = 0; i < points.size(); ++i) {
        std::rotate(points.begin(), points.begin() + 1, points.end());
        for (auto transform : Edgar::TransformationGrid2DHelper::GetAll()) {
            const auto polygon = Polygon(points).Transform(transform) + Point{35, -41};
            check(polygon.HasHole(), "Lost inner boundary");
            std::set<Point> actual;
            for (const auto &part : Edgar::GridPolygonPartitioning::GetPartitions(polygon)) {
                for (int x = part.A.X; x < part.B.X; ++x) {
                    for (int y = part.A.Y; y < part.B.Y; ++y) {
                        check(actual.emplace(x, y).second, "Overlapping rectangles");
                    }
                }
            }
            check(actual.size() == 263, "Unexpected total wall area");
            for (int x = -1; x <= 70; ++x) {
                for (int y = -1; y <= 60; ++y) {
                    const bool inside = (x == -1 || x == 70 || y == -1 || y == 60) && (x != -1 || y != -1);
                    const Point a = Point{x, y}.Transform(transform);
                    const Point b = Point{x + 1, y + 1}.Transform(transform);
                    const Point cell{std::min(a.X, b.X) + 35, std::min(a.Y, b.Y) - 41};
                    check((actual.count(cell) != 0) == inside, "Hole changed after rotation or reflection");
                }
            }
        }
    }
}

void check_clipped_directions() {
    using Line = Edgar::OrthogonalLineGrid2D;
    using Intersection = Edgar::OrthogonalLineIntersection;
    for (Point step : Ring{{1, 0}, {-1, 0}, {0, 1}, {0, -1}}) {
        const Line side({}, step * 3);
        const Line middle(step, step * 2);
        const auto pieces = Intersection::RemoveIntersections({middle, side});
        check(pieces.size() == 3, "Clipped endpoints missing");
        check(pieces[1].From == side.GetNormalized().From && pieces[2].From == side.GetNormalized().To,
              "Clipping changed sample order");
        for (size_t i = 1; i < pieces.size(); ++i) {
            check(pieces[i].Length == 0 && pieces[i].GetDirection() == side.GetDirection(),
                  "Singleton lost the original wall direction");
        }
    }
}

void check_invalid_outlines() {
    invalid({{0, 0}, {0, 2}, {2, 2}, {2, 0}, {0, 0}}); // Explicit close.
    invalid({{0, 0}, {0, 4}, {4, 4}, {4, 1}, {-1, 1}, {-1, 0}}); // Crossing.
    invalid({{0, 0}, {0, 4}, {4, 4}, {4, 1}, {0, 1}, {0, 2}, {2, 2}, {2, 0}}); // T junction.
    invalid({{0, 0}, {0, 2}, {2, 2}, {2, 0}, {0, 0}, {0, -2}, {-2, -2}, {-2, 0}});
    invalid({{0, 0}, {0, 3}, {4, 3}, {4, 0}, {0, 0}, {-1, 0}, {-1, -1}, {0, -1}});
    invalid({{0, 0}, {1, 0}, {1, 1}, {0, 1}, {0, 0}, {-1, 0}, {-1, 6}, {5, 6}, {5, 5},
             {4, 5}, {4, 4}, {5, 4}, {5, 5}, {6, 5}, {6, -1}, {0, -1}});
}
} // namespace

int main() {
    try {
        check_limit_room();
        check_invalid_outlines();
        check_clipped_directions();
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
    std::cout << "Geometry passed 80 transformed outlines, negative controls and clipped directions.\n";
}
