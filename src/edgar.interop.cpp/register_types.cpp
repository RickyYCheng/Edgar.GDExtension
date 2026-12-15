#include "register_types.h"
#include <cmath>
#include <gdextension_interface.h>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/defs.hpp>
#include <godot_cpp/godot.hpp>
#include <godot_cpp/variant/utility_functions.hpp>
#include "edgar_godot.h"
#include "edgar_godot_generator.h"

using namespace godot;

static bool fits_int32(double number) {
    return std::isfinite(number) && number >= INT32_MIN && number <= INT32_MAX &&
            std::trunc(number) == number;
}

bool edgar::read_int32(const Variant &value, int32_t &out) {
    if (value.get_type() == Variant::INT) {
        const int64_t number = value;
        if (number < INT32_MIN || number > INT32_MAX) return false;
        out = static_cast<int32_t>(number);
        return true;
    }
    if (value.get_type() == Variant::FLOAT) {
        const double number = value;
        if (!fits_int32(number)) return false;
        out = static_cast<int32_t>(number);
        return true;
    }
    return false;
}

namespace {
void EDGAR_CALL gdprint(const char *str) {
    interop_status([&] {
        UtilityFunctions::push_error(String::utf8(str));
        return true;
    });
}

bool read_name(const Variant &value, String &name) {
    if (value.get_type() != Variant::STRING && value.get_type() != Variant::STRING_NAME) {
        return false;
    }
    name = value;
    return !name.is_empty();
}

bool read_points(const Variant &value, Array &points) {
    if (value.get_type() != Variant::PACKED_VECTOR2_ARRAY && value.get_type() != Variant::ARRAY) return false;
    // Keep Vector2i inputs in integer storage; a float round trip can change large coordinates.
    points = value;
    for (int64_t i = 0; i < points.size(); ++i) {
        if (points[i].get_type() == Variant::VECTOR2I) continue;
        if (points[i].get_type() != Variant::VECTOR2) return false;
        const Vector2 p = points[i];
        if (!fits_int32(p.x) || !fits_int32(p.y)) return false;
    }
    return true;
}

bool iter_layers(const Array &layers, VisitItem visit) {
    for (int64_t i = 0; i < layers.size(); ++i) {
        if (layers[i].get_type() != Variant::DICTIONARY) return false;
        Dictionary layer = layers[i];
        if (!visit(&layer)) return false;
    }
    return true;
}

bool iter_layer(const Dictionary &layer, VisitTemplate visit) {
    const Array keys = layer.keys();
    for (int64_t i = 0; i < keys.size(); ++i) {
        String name;
        if (!read_name(keys[i], name) || layer[keys[i]].get_type() != Variant::DICTIONARY) return false;
        Dictionary lnk = layer[keys[i]];
        const CharString utf8 = name.utf8();
        if (!visit(utf8.get_data(), &lnk)) return false;
    }
    return true;
}

bool iter_lnk_boundary(const Dictionary &lnk, VisitPoint visit) {
    Array pts;
    if (!read_points(lnk.get("boundary", Variant()), pts) || pts.size() < 3) return false;
    // Godot and Edgar use opposite winding for the input polygon.
    for (int64_t i = pts.size(); i > 0; --i) {
        const Vector2i pt = pts[i - 1];
        if (!visit(pt.x, pt.y)) return false;
    }
    return true;
}

bool iter_doors(const Dictionary &lnk, VisitItem visit) {
    const Variant value = lnk.get("doors", Variant());
    if (value.get_type() != Variant::ARRAY) return false;
    const Array doors = value;
    for (int64_t i = 0; i < doors.size(); ++i) {
        Array door;
        if (!read_points(doors[i], door) || door.size() < 2 || !visit(&door)) return false;
    }
    return true;
}

bool iter_door(const Array &door, VisitSegment visit) {
    for (int64_t i = 1; i < door.size(); ++i) {
        const Vector2i from = door[i - 1];
        const Vector2i to = door[i];
        if (!visit(from.x, from.y, to.x, to.y)) return false;
    }
    return true;
}

bool iter_nodes(const Dictionary &nodes, VisitNode visit) {
    const Array keys = nodes.keys();
    for (int64_t i = 0; i < keys.size(); ++i) {
        String node;
        if (!read_name(keys[i], node) || nodes[keys[i]].get_type() != Variant::DICTIONARY) return false;
        const Dictionary dict = nodes[keys[i]];
        int32_t layer, repeat_mode;
        const Variant corridor = dict.get("is_corridor_room", Variant());
        if (!edgar::read_int32(dict.get("edgar_layer", Variant()), layer) ||
                !edgar::read_int32(dict.get("repeat_mode", -1), repeat_mode) ||
                corridor.get_type() != Variant::BOOL) return false;
        const CharString utf8 = node.utf8();
        if (!visit(utf8.get_data(), layer, bool(corridor) ? 1 : 0, repeat_mode)) return false;
    }
    return true;
}

bool iter_edges(const Array &edges, VisitEdge visit) {
    for (int64_t i = 0; i < edges.size(); ++i) {
        if (edges[i].get_type() != Variant::DICTIONARY) return false;
        const Dictionary connection = edges[i];
        String from, to;
        if (!read_name(connection.get("from_node", Variant()), from) ||
                !read_name(connection.get("to_node", Variant()), to)) return false;
        const CharString from_utf8 = from.utf8();
        const CharString to_utf8 = to.utf8();
        if (!visit(from_utf8.get_data(), to_utf8.get_data())) return false;
    }
    return true;
}

bool iter_transformations(const Dictionary &lnk, VisitTransformation visit) {
    if (!lnk.has("transformations")) return true;
    const Variant value = lnk["transformations"];
    if (value.get_type() != Variant::ARRAY && value.get_type() != Variant::PACKED_INT32_ARRAY &&
            value.get_type() != Variant::PACKED_INT64_ARRAY) return false;
    const Array transformations = value;
    for (int64_t i = 0; i < transformations.size(); ++i) {
        int32_t transformation;
        if (!edgar::read_int32(transformations[i], transformation) || !visit(transformation)) return false;
    }
    return true;
}

template <typename Source, typename Visitor, bool (*iterate)(const Source &, Visitor)>
int32_t EDGAR_CALL invoke(void *source, Visitor visit) {
    return interop_status([&] {
        return source && visit && iterate(*static_cast<const Source *>(source), visit);
    });
}

const NativeCallbacks callbacks = {
    &gdprint,
    &invoke<Array, VisitItem, iter_layers>,
    &invoke<Dictionary, VisitTemplate, iter_layer>,
    &invoke<Dictionary, VisitPoint, iter_lnk_boundary>,
    &invoke<Dictionary, VisitItem, iter_doors>,
    &invoke<Array, VisitSegment, iter_door>,
    &invoke<Dictionary, VisitNode, iter_nodes>,
    &invoke<Array, VisitEdge, iter_edges>,
    &invoke<Dictionary, VisitTransformation, iter_transformations>
};
} // namespace

void initialize_types(ModuleInitializationLevel p_level) {
    if (p_level != MODULE_INITIALIZATION_LEVEL_SCENE) {
        return;
    }

    edgar_set_callbacks_v2(&callbacks);
    ClassDB::register_internal_class<EdgarNativeKernel>();
    ClassDB::register_internal_class<EdgarNativeGenerator>();
}

void uninitialize_types(ModuleInitializationLevel p_level) {
    if (p_level != MODULE_INITIALIZATION_LEVEL_SCENE) {
        return;
    }
    edgar_set_callbacks_v2(nullptr);
}

extern "C" {
    // Initialization.

    GDExtensionBool GDE_EXPORT edgar_gdextension_library_init(GDExtensionInterfaceGetProcAddress p_get_proc_address, GDExtensionClassLibraryPtr p_library, GDExtensionInitialization *r_initialization) {
        GDExtensionBinding::InitObject init_obj(p_get_proc_address, p_library, r_initialization);

        init_obj.register_initializer(initialize_types);
        init_obj.register_terminator(uninitialize_types);
        init_obj.set_minimum_library_initialization_level(MODULE_INITIALIZATION_LEVEL_SCENE);

        return init_obj.init();
    }
}
