#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <godot_cpp/variant/typed_array.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/packed_scene.hpp>
#include <godot_cpp/classes/scene_state.hpp>

#include "_csharp_global_helper.h"
#include "edgar_godot.h"
#include "edgar_godot_generator.h"

using namespace godot;

EdgarNativeGenerator::~EdgarNativeGenerator() {
    if (handle) edgar_free_v2(handle);
}

Ref<EdgarNativeGenerator> EdgarNativeGenerator::cons(Dictionary nodes, Array edges, Array layers,
        Variant minimum_room_distance, Variant room_template_repeat_mode_default,
        Variant room_template_repeat_mode_override) {
    int32_t distance, default_mode, override_mode;
    if (nodes.is_empty() || layers.is_empty() ||
            !edgar::read_int32(minimum_room_distance, distance) || distance < 0 ||
            !edgar::read_int32(room_template_repeat_mode_default, default_mode) || default_mode < -1 ||
            !edgar::read_int32(room_template_repeat_mode_override, override_mode) || override_mode < -1) {
        return {};
    }

    Ref<EdgarNativeGenerator> self;
    self.instantiate();
    self->handle = edgar_alloc_v2(&nodes, &edges, &layers, distance, default_mode, override_mode);
    if (!self->handle) return {};
    return self;
}

bool EdgarNativeGenerator::resource_valid(Ref<Resource> resource) {
    return resource.is_valid() && resource->has_meta("is_edgar_graph");
}

Dictionary EdgarNativeGenerator::get_lnk(const String &template_name, Ref<Resource> proxy) {
    if (proxy.is_valid()) {
        const Variant value = proxy->call("get_lnk", template_name);
        if (value.get_type() != Variant::DICTIONARY) return {};
        return value;
    }

    Ref<PackedScene> _template = ResourceLoader::get_singleton()->load(template_name);
    if (_template.is_null()) {
        UtilityFunctions::push_error("[Edgar.GDExtension] Failed to load template: " + template_name);
        return Dictionary();
    }
    Ref<SceneState> scene_state = _template->get_state();
    if (scene_state.is_null() || scene_state->get_node_count() == 0) return {};
    for (int i = 0; i < scene_state->get_node_property_count(0); i++) {
        String prop_name = scene_state->get_node_property_name(0, i);
        if (prop_name == "metadata/lnk") {
            const Variant value = scene_state->get_node_property_value(0, i);
            if (value.get_type() != Variant::DICTIONARY) return {};
            return value;
        }
    }
    return Dictionary();
}

Ref<EdgarNativeGenerator> EdgarNativeGenerator::from_resource(Ref<Resource> level) {
    if (!resource_valid(level) || !level->has_meta("nodes") || !level->has_meta("edges") ||
            !level->has_meta("layers")) return {};

    const Variant nodes = level->get_meta("nodes");
    const Variant edges = level->get_meta("edges");
    const Variant paths = level->get_meta("layers");
    const Variant distance = level->get_meta("minimum_room_distance", 0);
    const Variant default_mode = level->get_meta("room_template_repeat_mode_default", -1);
    const Variant override_mode = level->get_meta("room_template_repeat_mode_override", -1);
    if (nodes.get_type() != Variant::DICTIONARY || edges.get_type() != Variant::ARRAY ||
            paths.get_type() != Variant::ARRAY) return {};

    const Array raw_layers = paths;
    const Ref<Resource> proxy = EdgarNativeKernel::get_proxy();
    Dictionary cache;
    Array layers;
    for (int64_t i = 0; i < raw_layers.size(); ++i) {
        if (raw_layers[i].get_type() != Variant::PACKED_STRING_ARRAY &&
                raw_layers[i].get_type() != Variant::ARRAY) return {};
        const Array names = raw_layers[i];
        Dictionary layer;
        for (int64_t j = 0; j < names.size(); ++j) {
            if (names[j].get_type() != Variant::STRING) return {};
            const String name = names[j];
            if (name.is_empty()) return {};
            if (!cache.has(name)) {
                const Dictionary lnk = get_lnk(name, proxy);
                if (lnk.is_empty()) return {};
                cache[name] = lnk;
            }
            layer[name] = cache[name];
        }
        layers.push_back(layer);
    }
    // Keep the original numeric types until the same checks as a direct cons() call.
    return cons(nodes, edges, layers, distance, default_mode, override_mode);
}

static int32_t EDGAR_CALL fill_result_dict(void *rooms, const char *name, int32_t pos_x, int32_t pos_y,
        int32_t is_corridor, const char *template_name, int32_t transformation,
        const int32_t *outline_pts, int32_t outline_size, int32_t doors_count,
        const char *const *doors_from_rooms, const char *const *doors_to_rooms, const int32_t *doors_line_data) {
    return interop_status([&] {
        if (!rooms || !name || !template_name || !outline_pts || outline_size < 6 || outline_size % 2 ||
                doors_count < 0 || doors_count > INT32_MAX / 4 ||
                (doors_count && (!doors_from_rooms || !doors_to_rooms || !doors_line_data))) return false;

        Dictionary room;
        room["room"] = String::utf8(name);
        room["position"] = Vector2(pos_x, pos_y);
        room["is_corridor"] = is_corridor != 0;
        room["template"] = String::utf8(template_name);
        room["transformation"] = transformation;

        TypedArray<Vector2> outline;
        for (int32_t i = 0; i < outline_size; i += 2) {
            outline.push_back(Vector2(outline_pts[i], outline_pts[i + 1]));
        }
        room["outline"] = outline;

        Array doors;
        for (int32_t i = 0; i < doors_count; ++i) {
            if (!doors_from_rooms[i] || !doors_to_rooms[i]) return false;
            Dictionary door;
            door["from_room"] = String::utf8(doors_from_rooms[i]);
            door["to_room"] = String::utf8(doors_to_rooms[i]);
            const int32_t *line = doors_line_data + i * 4;
            Dictionary door_line;
            door_line["from"] = Vector2(line[0], line[1]);
            door_line["to"] = Vector2(line[2], line[3]);
            door["door_line"] = door_line;
            doors.push_back(door);
        }
        room["doors"] = doors;
        static_cast<Array *>(rooms)->push_back(room);
        return true;
    });
}

bool EdgarNativeGenerator::try_inject_seed(int64_t seed) {
    return handle && seed >= INT32_MIN && seed <= INT32_MAX &&
            edgar_inject_seed_v2(handle, static_cast<int32_t>(seed)) == 1;
}

void EdgarNativeGenerator::inject_seed(int64_t seed) {
    if (!try_inject_seed(seed)) {
        UtilityFunctions::push_error("[Edgar.GDExtension] Seed injection failed.");
    }
}

Dictionary EdgarNativeGenerator::generate_layout() {
    Array rooms;
    if (!handle || edgar_generate_v2(handle, &rooms, &fill_result_dict) != 1 || rooms.is_empty()) return {};

    Dictionary result;
    result["rooms"] = rooms;
    return result;
}

Dictionary EdgarNativeGenerator::generate_layout_with_seed_injection(int64_t seed) {
    return try_inject_seed(seed) ? generate_layout() : Dictionary();
}

void EdgarNativeGenerator::_bind_methods() {
    ClassDB::bind_static_method(get_class_static(), D_METHOD("cons", "nodes", "edges", "layers",
            "minimum_room_distance", "room_template_repeat_mode_default", "room_template_repeat_mode_override"),
            &EdgarNativeGenerator::cons, DEFVAL(0), DEFVAL(-1), DEFVAL(-1));
    ClassDB::bind_static_method(get_class_static(), D_METHOD("resource_valid", "resource"), &EdgarNativeGenerator::resource_valid);
    ClassDB::bind_static_method(get_class_static(), D_METHOD("from_resource", "resource"), &EdgarNativeGenerator::from_resource);
    ClassDB::bind_method(D_METHOD("inject_seed", "seed"), &EdgarNativeGenerator::inject_seed);
    ClassDB::bind_method(D_METHOD("generate_layout"), &EdgarNativeGenerator::generate_layout);
    ClassDB::bind_method(D_METHOD("generate_layout_with_seed_injection", "seed"), &EdgarNativeGenerator::generate_layout_with_seed_injection);
}
