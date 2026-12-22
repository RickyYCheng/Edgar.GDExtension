// SPDX-FileCopyrightText: 2026 RickyYCheng
// SPDX-License-Identifier: MIT

#include "edgar_graph.h"

#include <godot_cpp/variant/typed_array.hpp>

#include <cmath>
#include <map>

namespace edgar {
using namespace godot;

bool is_flag(const Variant &value) {
    if (value.get_type() == Variant::BOOL) {
        return true;
    }
    if (value.get_type() == Variant::FLOAT || value.get_type() == Variant::INT) {
        const double number = value;
        return number == 0 || number == 1;
    }
    return false;
}

namespace {
using Repeat = Edgar::RoomTemplateRepeatMode;
using Transform = Edgar::TransformationGrid2D;
using Point = Edgar::Vector2Int;
using Templates = std::vector<Edgar::RoomTemplateGrid2D>;

// Godot JSON represents integer fields as floats. Check before narrowing.
int64_t integer(const Variant &value, int64_t minimum, int64_t maximum) {
    if (value.get_type() == Variant::INT) {
        const int64_t number = value;
        if (minimum <= number && number <= maximum) {
            return number;
        }
    } else if (value.get_type() == Variant::FLOAT) {
        const double number = value;
        if (minimum <= number && number <= maximum && std::trunc(number) == number) {
            return static_cast<int64_t>(number);
        }
    }
    throw std::invalid_argument("Expected an integer within the supported range");
}

Dictionary dictionary(const Variant &value) {
    if (value.get_type() != Variant::DICTIONARY) {
        throw std::invalid_argument("Expected a dictionary");
    }
    return value;
}

std::string identifier(const Variant &value) {
    if (value.get_type() != Variant::STRING && value.get_type() != Variant::STRING_NAME) {
        throw std::invalid_argument("Expected a room or template name");
    }
    const CharString text = String(value).utf8();
    if (!text.length()) {
        throw std::invalid_argument("Empty name");
    }
    return {text.get_data(), static_cast<size_t>(text.length())};
}

String to_string(const std::string &value) {
    return String::utf8(value.data(), static_cast<int64_t>(value.size()));
}

Vector2 to_vector(Point point) {
    const Vector2 value(static_cast<real_t>(point.X), static_cast<real_t>(point.Y));
    if (double(value.x) != point.X || double(value.y) != point.Y) {
        throw std::overflow_error("Coordinate cannot be represented exactly by Vector2");
    }
    return value;
}

std::vector<Point> points(const Variant &value) {
    if (value.get_type() != Variant::PACKED_VECTOR2_ARRAY && value.get_type() != Variant::ARRAY) {
        throw std::invalid_argument("Expected a list of grid points");
    }
    const Array data = value;
    std::vector<Point> result;
    result.reserve(data.size());
    for (int i = 0; i < data.size(); ++i) {
        if (data[i].get_type() == Variant::VECTOR2I) {
            const Vector2i p = data[i];
            (void)to_vector({p.x, p.y});
            result.emplace_back(p.x, p.y);
        } else if (data[i].get_type() == Variant::VECTOR2) {
            const Vector2 p = data[i];
            result.emplace_back(int(integer(p.x, INT32_MIN, INT32_MAX)), int(integer(p.y, INT32_MIN, INT32_MAX)));
        } else {
            throw std::invalid_argument("Expected Vector2 or Vector2i");
        }
    }
    return result;
}

std::vector<Transform> transformations(const Dictionary &link) {
    if (!link.has("transformations")) {
        return {Transform::Identity};
    }
    const Variant value = link["transformations"];
    if (value.get_type() != Variant::ARRAY && value.get_type() != Variant::PACKED_INT32_ARRAY &&
            value.get_type() != Variant::PACKED_INT64_ARRAY) {
        throw std::invalid_argument("Expected a list of transformations");
    }
    const Array raw = value;
    if (raw.is_empty()) {
        throw std::invalid_argument("A template needs at least one transformation");
    }
    std::vector<Transform> result;
    for (int i = 0; i < raw.size(); ++i) {
        result.push_back(static_cast<Transform>(integer(raw[i], 0, 7)));
    }
    return result;
}

Templates templates(const Dictionary &layer, Repeat mode) {
    Templates result;
    const Array names = layer.keys();
    for (int i = 0; i < names.size(); ++i) {
        const auto link = dictionary(layer[names[i]]);
        auto boundary = points(link.get("boundary", Variant()));
        // Metadata winds clockwise on screen, the core uses Cartesian winding.
        std::reverse(boundary.begin(), boundary.end());
        const Variant raw = link.get("doors", Variant());
        if (raw.get_type() != Variant::ARRAY) {
            throw std::invalid_argument("Expected a list of door polylines");
        }
        const Array paths = raw;
        std::vector<Edgar::DoorGrid2D> doors;
        for (int j = 0; j < paths.size(); ++j) {
            const auto path = points(paths[j]);
            if (path.size() < 2) {
                throw std::invalid_argument("A door needs at least two points");
            }
            for (size_t k = 1; k < path.size(); ++k) {
                doors.emplace_back(path[k - 1], path[k]);
            }
        }
        result.emplace_back(Edgar::PolygonGrid2D(std::move(boundary)),
                Edgar::ManualDoorModeGrid2D(std::move(doors)), identifier(names[i]), mode, transformations(link));
    }
    return result;
}
} // namespace

Edgar::LevelDescriptionGrid2D<std::string> decode_level(const Dictionary &nodes, const Array &edges,
        const Array &layers, const Variant &distance, const Variant &default_mode, const Variant &override_mode) {
    Edgar::LevelDescriptionGrid2D<std::string> level;
    level.MinimumRoomDistance = int(integer(distance, 0, INT32_MAX));
    const int fallback = int(integer(default_mode, -1, 2));
    const int forced = int(integer(override_mode, -1, 2));
    if (fallback != -1) {
        level.RoomTemplateRepeatModeDefault = static_cast<Repeat>(fallback);
    }
    if (forced != -1) {
        level.RoomTemplateRepeatModeOverride = static_cast<Repeat>(forced);
    }
    // Template equality in the core is by identity. Inherited and explicit
    // choices with the same effective policy must share the exact same pool.
    std::map<std::pair<int, Repeat>, Templates> pools;
    std::vector<bool> used(layers.size());
    const Array names = nodes.keys();
    for (int i = 0; i < names.size(); ++i) {
        const auto node = dictionary(nodes[names[i]]);
        const int index = int(integer(node.get("edgar_layer", Variant()), 0, layers.size() - 1));
        const Variant flag = node.get("is_corridor_room", Variant());
        if (!is_flag(flag) || !is_flag(node.get("is_pivot", false))) {
            throw std::invalid_argument("Expected a boolean or numeric room flag");
        }
        const bool corridor = flag;
        used[index] = true;
        const int requested = int(integer(node.get("repeat_mode", -1), -1, 2));
        const auto mode = level.RoomTemplateRepeatModeOverride.value_or(
                requested == -1 ? *level.RoomTemplateRepeatModeDefault : static_cast<Repeat>(requested));
        auto &pool = pools[{index, mode}];
        if (pool.empty()) {
            pool = templates(dictionary(layers[index]), mode);
        }
        level.AddRoom(identifier(names[i]), {corridor, pool});
    }
    for (int i = 0; i < layers.size(); ++i) {
        if (!used[i]) {
            templates(dictionary(layers[i]), Repeat::NoRepeat);
        }
    }
    for (int i = 0; i < edges.size(); ++i) {
        const auto edge = dictionary(edges[i]);
        level.AddConnection(identifier(edge.get("from_node", Variant())), identifier(edge.get("to_node", Variant())));
    }
    return level;
}

int32_t decode_seed(const Variant &value) {
    const int64_t seed = integer(value, INT32_MIN, UINT32_MAX);
    return static_cast<int32_t>(seed > INT32_MAX ? seed - (INT64_C(1) << 32) : seed);
}

Dictionary encode_layout(const Edgar::LayoutGrid2D<std::string> &layout) {
    if (!layout) {
        return {};
    }
    // Match the typed arrays and insertion order used by the other Godot
    // adapters so the same layout serializes to the same Variant bytes.
    TypedArray<Dictionary> rooms;
    for (const auto &source : layout.Rooms) {
        Dictionary room;
        room["room"] = to_string(source.Room);
        room["position"] = to_vector(source.Position);
        TypedArray<Vector2> outline;
        for (const auto point : source.Outline.GetPoints()) {
            outline.push_back(to_vector(point));
        }
        room["outline"] = outline;
        room["is_corridor"] = source.IsCorridor;
        room["transformation"] = static_cast<int>(source.Transformation);
        TypedArray<Dictionary> doors;
        for (const auto &connection : source.Doors) {
            Dictionary line;
            line["from"] = to_vector(connection.DoorLine.From);
            line["to"] = to_vector(connection.DoorLine.To);
            Dictionary door;
            door["from_room"] = to_string(connection.FromRoom);
            door["to_room"] = to_string(connection.ToRoom);
            door["door_line"] = line;
            doors.push_back(door);
        }
        room["doors"] = doors;
        room["template"] = to_string(source.RoomTemplate.Name);
        rooms.push_back(room);
    }
    Dictionary result;
    result["rooms"] = rooms;
    return result;
}
} // namespace edgar
