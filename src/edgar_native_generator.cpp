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

#include <chrono>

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

const char *status_name(Edgar::GenerationStatus status) {
    using Status = Edgar::GenerationStatus;
    switch (status) {
        case Status::Running: return "running";
        case Status::Success: return "success";
        case Status::Cancelled: return "cancelled";
        case Status::IterationLimit: return "iteration_limit";
        case Status::TimeLimit: return "time_limit";
        case Status::NoSolution: return "no_solution";
    }
    return "error";
}

Dictionary report(const char *status, bool done, int iterations = 0, int64_t elapsed = 0,
        const Dictionary &layout = {}, const String &error = {}) {
    Dictionary result;
    result["done"] = done;
    result["status"] = status;
    result["iterations"] = iterations;
    result["elapsed_ms"] = elapsed;
    result["layout"] = layout;
    result["error"] = error;
    return result;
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
    const String path = EdgarNativeKernel::resolve_path(name);
    auto *loader = ResourceLoader::get_singleton();
    if (!path.begins_with("res://") || path.contains("\\") || path.split("/").has("..") ||
            (path.get_extension() != "tscn" && path.get_extension() != "scn") || !loader->exists(path, "PackedScene")) {
        return {};
    }
    Ref<PackedScene> scene = loader->load(path, "PackedScene");
    while (scene.is_valid()) {
        const Ref<SceneState> state = scene->get_state();
        if (state.is_null() || state->get_node_count() == 0) {
            break;
        }
        for (int i = 0; i < state->get_node_property_count(0); ++i) {
            if (state->get_node_property_name(0, i) == StringName("metadata/lnk")) {
                const Variant value = state->get_node_property_value(0, i);
                return value.get_type() == Variant::DICTIONARY ? Dictionary(value) : Dictionary();
            }
        }
        // Inherited scenes store only overrides. The root instance is their base.
        scene = state->get_node_instance(0);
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
        // A short failed chain can restart many times before reaching the
        // reference's total perturbation limit.
        options.MaxRestarts = *options.EarlyStopIfIterationsExceeded;
        options.UseSampleOrder = true;
        Ref<EdgarNativeGenerator> self;
        self.instantiate();
        self->generator = std::make_unique<edgar::Generator>(level, options);
        self->generator->InjectRandomGenerator(Edgar::Random(std::make_unique<GodotRandom>()));
        return self;
    });
}

bool EdgarNativeGenerator::resource_valid(Ref<Resource> resource) {
    if (resource.is_null()) {
        return false;
    }
    if (resource->has_method("get_edgar_graph_data")) {
        return true;
    }
    const Variant marker = resource->get_meta("is_edgar_graph", false);
    return edgar::is_flag(marker) && bool(marker);
}

Ref<EdgarNativeGenerator> EdgarNativeGenerator::from_resource(Ref<Resource> level) {
    if (!resource_valid(level)) {
        return {};
    }
    const bool provider = level->has_method("get_edgar_graph_data");
    Dictionary data;
    if (provider) {
        const Variant graph = level->call("get_edgar_graph_data");
        if (graph.get_type() != Variant::DICTIONARY) {
            return {};
        }
        data = graph;
    } else {
        for (const char *field : {"nodes", "edges", "layers", "minimum_room_distance",
                     "room_template_repeat_mode_default", "room_template_repeat_mode_override"}) {
            if (level->has_meta(field)) {
                data[field] = level->get_meta(field);
            }
        }
    }
    const Variant raw_nodes = data.get("nodes", Variant());
    const Variant edges = data.get("edges", Variant());
    const Variant paths = data.get("layers", Variant());
    if (raw_nodes.get_type() != Variant::DICTIONARY || edges.get_type() != Variant::ARRAY ||
            paths.get_type() != Variant::ARRAY) {
        return {};
    }
    Dictionary nodes = raw_nodes;
    if (provider && !level->get_path().is_empty()) {
        // File graphs use sorted room order for seed replay. Leave the source
        // and the insertion order of procedural graphs untouched.
        Array keys = nodes.keys();
        keys.sort();
        Dictionary ordered;
        for (int i = 0; i < keys.size(); ++i) {
            ordered[keys[i]] = nodes[keys[i]];
        }
        nodes = ordered;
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
    return cons(nodes, edges, layers, data.get("minimum_room_distance", 0),
            data.get("room_template_repeat_mode_default", -1),
            data.get("room_template_repeat_mode_override", -1));
}

void EdgarNativeGenerator::inject_seed(Variant seed) {
    checked([&] {
        std::lock_guard<std::mutex> guard(mutex);
        if (!generator || generator->IsGenerating()) {
            return false;
        }
        generator->InjectRandomGenerator(seeded(seed));
        return true;
    });
}

Dictionary EdgarNativeGenerator::run_sync(const Variant *seed) {
    return checked([&] {
        std::lock_guard<std::mutex> guard(mutex);
        if (!generator || generator->IsGenerating()) {
            return Dictionary();
        }
        if (seed) {
            generator->InjectRandomGenerator(seeded(*seed));
        }
        cancellation_pending = false;
        return edgar::encode_layout(generator->GenerateLayout());
    });
}

Dictionary EdgarNativeGenerator::generate_layout() {
    return run_sync(nullptr);
}

Dictionary EdgarNativeGenerator::generate_layout_with_seed_injection(Variant seed) {
    return run_sync(&seed);
}

bool EdgarNativeGenerator::begin_generation(Variant seed) {
    return checked([&] {
        std::lock_guard<std::mutex> guard(mutex);
        if (!generator || generator->IsGenerating()) {
            return false;
        }
        if (seed.get_type() != Variant::NIL) {
            generator->InjectRandomGenerator(seeded(seed));
        }
        generator->BeginGeneration();
        cancellation_pending = false;
        return true;
    });
}

Dictionary EdgarNativeGenerator::step_generation(int64_t max_iterations, int64_t max_milliseconds) {
    std::lock_guard<std::mutex> guard(mutex);
    if (cancellation_pending) {
        cancellation_pending = false;
        return report("cancelled", true, generator->IterationsCount, generator->TimeTotal);
    }
    if (!generator || !generator->IsGenerating()) {
        return report("idle", true);
    }
    if (max_iterations < 1 || max_iterations > INT32_MAX || max_milliseconds < 0 || max_milliseconds > INT32_MAX) {
        return report("invalid_budget", false, generator->IterationsCount, generator->TimeTotal, {},
                "Expected 1..2147483647 iterations and 0..2147483647 milliseconds.");
    }

    try {
        const auto step = generator->Step(static_cast<int>(max_iterations), std::chrono::milliseconds(max_milliseconds));
        return report(status_name(step.Run.Status), step.Done, step.Run.Iterations, step.Run.Time,
                step.Run.Success ? edgar::encode_layout(step.Layout) : Dictionary());
    } catch (const std::exception &error) {
        return report("error", true, generator->IterationsCount, generator->TimeTotal, {}, String::utf8(error.what()));
    } catch (...) {
        return report("error", true, generator->IterationsCount, generator->TimeTotal, {}, "Unexpected generator failure.");
    }
}

void EdgarNativeGenerator::cancel_generation() {
    std::lock_guard<std::mutex> guard(mutex);
    if (generator && generator->IsGenerating()) {
        generator->CancelGeneration();
        cancellation_pending = true;
    }
}

bool EdgarNativeGenerator::is_generating() {
    std::lock_guard<std::mutex> guard(mutex);
    return generator && generator->IsGenerating();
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
    ClassDB::bind_method(D_METHOD("begin_generation", "seed"), &EdgarNativeGenerator::begin_generation, DEFVAL(Variant()));
    ClassDB::bind_method(D_METHOD("step_generation", "max_iterations", "max_milliseconds"),
            &EdgarNativeGenerator::step_generation, DEFVAL(64), DEFVAL(2));
    ClassDB::bind_method(D_METHOD("cancel_generation"), &EdgarNativeGenerator::cancel_generation);
    ClassDB::bind_method(D_METHOD("is_generating"), &EdgarNativeGenerator::is_generating);
}
