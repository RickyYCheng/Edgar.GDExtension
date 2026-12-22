// SPDX-FileCopyrightText: 2026 RickyYCheng
// SPDX-License-Identifier: MIT

#include "edgar_native_generator.h"

#include "edgar_native_kernel.h"
#include "edgar_graph.h"

#include <godot_cpp/classes/packed_scene.hpp>
#include <godot_cpp/classes/random_number_generator.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/scene_state.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

using namespace godot;

namespace {
class GodotRandom final : public Edgar::Random::Source {
    Ref<RandomNumberGenerator> rng;

public:
    GodotRandom() { rng.instantiate(); }
    explicit GodotRandom(int32_t seed) : GodotRandom() { rng->set_seed(seed); }

    std::unique_ptr<Source> Clone() const override {
        auto copy = std::make_unique<GodotRandom>();
        copy->rng->set_state(rng->get_state());
        return copy;
    }

    double Unit() override { return rng->randf(); }

    uint64_t Index(uint64_t count) override {
        if (count <= (uint64_t(1) << 31))
            return rng->randi_range(0, int32_t(count - 1));
        // A configuration space can span several signed 32-bit walls.
        const auto block = (count - 1) >> 32;
        for (;;) {
            uint64_t value = rng->randi();
            if (block)
                value |= Index(block + 1) << 32;
            if (value < count)
                return value;
        }
    }
};

Edgar::Random seeded(const Variant &seed) {
    return Edgar::Random(std::make_unique<GodotRandom>(edgar::decode_seed(seed)));
}

// Keep failures on the extension side of the GDExtension ABI. Callers use
// null for an invalid graph and an empty dictionary for a failed search.
template <class Function>
auto checked(Function operation) -> decltype(operation()) {
    try {
        return operation();
    } catch (const std::exception &error) {
        UtilityFunctions::print_verbose("[Edgar.GDExtension] ", String::utf8(error.what()));
    } catch (...) {
        UtilityFunctions::push_error("[Edgar.GDExtension] Unexpected generator failure.");
    }
    return {};
}

Dictionary get_link(const String &name, const Ref<Resource> &proxy) {
    if (proxy.is_valid()) {
        if (!proxy->has_method("get_lnk")) {
            return {};
        }
        const Variant value = proxy->call("get_lnk", name);
        return value.get_type() == Variant::DICTIONARY ? Dictionary(value) : Dictionary();
    }
    auto *loader = ResourceLoader::get_singleton();
    if ((!name.begins_with("res://") && !name.begins_with("uid://")) || name.contains("..") ||
            !loader->exists(name, "PackedScene")) {
        return {};
    }
    const Ref<PackedScene> scene = loader->load(name, "PackedScene");
    if (scene.is_null()) {
        return {};
    }
    const Ref<SceneState> state = scene->get_state();
    if (state.is_null() || state->get_node_count() == 0) {
        return {};
    }
    for (int i = 0; i < state->get_node_property_count(0); ++i) {
        if (state->get_node_property_name(0, i) == StringName("metadata/lnk")) {
            const Variant value = state->get_node_property_value(0, i);
            return value.get_type() == Variant::DICTIONARY ? Dictionary(value) : Dictionary();
        }
    }
    return {};
}
} // namespace

EdgarNativeGenerator::EdgarNativeGenerator() = default;
EdgarNativeGenerator::~EdgarNativeGenerator() = default;

Ref<EdgarNativeGenerator> EdgarNativeGenerator::cons(Variant raw_nodes, Variant raw_edges, Variant raw_layers,
        Variant minimum_room_distance, Variant room_template_repeat_mode_default,
        Variant room_template_repeat_mode_override) {
    if (raw_nodes.get_type() != Variant::DICTIONARY || raw_edges.get_type() != Variant::ARRAY ||
            raw_layers.get_type() != Variant::ARRAY) {
        return {};
    }
    const Dictionary nodes = raw_nodes;
    const Array edges = raw_edges;
    const Array layers = raw_layers;
    if (nodes.is_empty() || layers.is_empty()) {
        return {};
    }
    return checked([&] {
        const auto level = edgar::decode_level(nodes, edges, layers, minimum_room_distance,
                room_template_repeat_mode_default, room_template_repeat_mode_override);
        Edgar::GraphBasedGeneratorConfiguration<std::string> options;
        // Bound synchronous work by iterations so seed replay is independent of CPU speed.
        options.EarlyStopIfIterationsExceeded = 12000;
        options.UseSampleOrder = true;
        Ref<EdgarNativeGenerator> self;
        self.instantiate();
        self->generator = std::make_unique<edgar::Generator>(level, options);
        self->generator->InjectRandomGenerator(Edgar::Random(std::make_unique<GodotRandom>()));
        return self;
    });
}

bool EdgarNativeGenerator::resource_valid(Ref<Resource> resource) {
    return resource.is_valid() && resource->has_meta("is_edgar_graph") &&
            edgar::is_flag(resource->get_meta("is_edgar_graph"));
}

Ref<EdgarNativeGenerator> EdgarNativeGenerator::from_resource(Ref<Resource> level) {
    if (!resource_valid(level) || !level->has_meta("nodes") || !level->has_meta("edges") ||
            !level->has_meta("layers")) {
        return {};
    }
    const Variant nodes = level->get_meta("nodes");
    const Variant edges = level->get_meta("edges");
    const Variant paths = level->get_meta("layers");
    if (nodes.get_type() != Variant::DICTIONARY || edges.get_type() != Variant::ARRAY ||
            paths.get_type() != Variant::ARRAY) {
        return {};
    }

    const Array raw_layers = paths;
    const auto proxy = EdgarNativeKernel::get_proxy();
    Dictionary cache;
    Array layers;
    for (int i = 0; i < raw_layers.size(); ++i) {
        if (raw_layers[i].get_type() != Variant::PACKED_STRING_ARRAY &&
                raw_layers[i].get_type() != Variant::ARRAY) {
            return {};
        }
        const Array names = raw_layers[i];
        Dictionary layer;
        for (int j = 0; j < names.size(); ++j) {
            if (names[j].get_type() != Variant::STRING) {
                return {};
            }
            const String name = names[j];
            if (name.is_empty() || layer.has(name)) {
                return {};
            }
            if (!cache.has(name)) {
                const Dictionary link = get_link(name, proxy);
                if (link.is_empty()) {
                    continue;
                }
                cache[name] = link;
            }
            layer[name] = cache[name];
        }
        layers.push_back(layer);
    }
    return cons(nodes, edges, layers, level->get_meta("minimum_room_distance", 0),
            level->get_meta("room_template_repeat_mode_default", -1),
            level->get_meta("room_template_repeat_mode_override", -1));
}

void EdgarNativeGenerator::inject_seed(Variant seed) {
    if (generator) {
        checked([&] {
            std::lock_guard<std::mutex> guard(mutex);
            generator->InjectRandomGenerator(seeded(seed));
            return true;
        });
    }
}

Dictionary EdgarNativeGenerator::generate_layout() {
    if (!generator) {
        return {};
    }
    return checked([&] {
        std::lock_guard<std::mutex> guard(mutex);
        return edgar::encode_layout(generator->GenerateLayout());
    });
}

Dictionary EdgarNativeGenerator::generate_layout_with_seed_injection(Variant seed) {
    if (!generator) {
        return {};
    }
    return checked([&] {
        // Reseed and generate as one operation, even when the same generator is
        // shared by multiple worker tasks.
        std::lock_guard<std::mutex> guard(mutex);
        generator->InjectRandomGenerator(seeded(seed));
        return edgar::encode_layout(generator->GenerateLayout());
    });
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
