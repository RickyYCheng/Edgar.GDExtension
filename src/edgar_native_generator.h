// SPDX-FileCopyrightText: 2026 RickyYCheng
// SPDX-License-Identifier: MIT

#pragma once

#include <godot_cpp/classes/ref.hpp>
#include <godot_cpp/classes/resource.hpp>
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/variant.hpp>

#include <cstdint>
#include <memory>
#include <mutex>
#include <string>

namespace Edgar {
template <class TRoom> class GraphBasedGeneratorGrid2D;
}

class EdgarNativeGenerator : public godot::RefCounted {
    GDCLASS(EdgarNativeGenerator, godot::RefCounted);

    std::unique_ptr<Edgar::GraphBasedGeneratorGrid2D<std::string>> generator;
    std::mutex mutex;
    // Cancellation releases the search immediately. Its terminal report is
    // available once, unless the caller starts another search first.
    bool cancellation_pending = false;

    godot::Dictionary run_sync(const godot::Variant *seed);

protected:
    static void _bind_methods();

public:
    EdgarNativeGenerator();
    ~EdgarNativeGenerator() override;
    EdgarNativeGenerator(const EdgarNativeGenerator &) = delete;

    static godot::Ref<EdgarNativeGenerator> cons(godot::Variant nodes, godot::Variant edges, godot::Variant layers,
            godot::Variant minimum_room_distance = 0, godot::Variant room_template_repeat_mode_default = -1,
            godot::Variant room_template_repeat_mode_override = -1);
    static godot::Ref<EdgarNativeGenerator> from_resource(godot::Ref<godot::Resource> resource);
    static bool resource_valid(godot::Ref<godot::Resource> resource);

    void inject_seed(godot::Variant seed);
    godot::Dictionary generate_layout();
    godot::Dictionary generate_layout_with_seed_injection(godot::Variant seed);

    bool begin_generation(godot::Variant seed = {});
    godot::Dictionary step_generation(int64_t max_iterations = 64, int64_t max_milliseconds = 2);
    void cancel_generation();
    bool is_generating();
};
