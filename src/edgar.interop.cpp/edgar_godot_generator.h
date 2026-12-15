//© Copyright 2014-2022, Juan Linietsky, Ariel Manzur and the Godot community (CC-BY 3.0)
#ifndef EDGAR_GODOT_GENERATOR_H
#define EDGAR_GODOT_GENERATOR_H

#include <godot_cpp/classes/ref.hpp>
#include <godot_cpp/classes/resource.hpp>
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/variant.hpp>

#include "_csharp_global_helper.h"

using namespace godot;

namespace edgar {
    bool read_int32(const Variant &value, int32_t &out);
}

using FillRoom = int32_t (EDGAR_CALL *)(void *, const char *, int32_t, int32_t, int32_t,
        const char *, int32_t, const int32_t *, int32_t, int32_t,
        const char *const *, const char *const *, const int32_t *);

extern "C" {
    void *EDGAR_CALL edgar_alloc_v2(Dictionary *nodes, Array *edges, Array *layers,
            int32_t minimum_room_distance, int32_t room_template_repeat_mode_default,
            int32_t room_template_repeat_mode_override);
    int32_t EDGAR_CALL edgar_generate_v2(void *handle, void *rooms, FillRoom fill_room);
    int32_t EDGAR_CALL edgar_inject_seed_v2(void *handle, int32_t seed);
}

class EdgarNativeGenerator : public RefCounted {
    GDCLASS(EdgarNativeGenerator, RefCounted);

protected:
    static void _bind_methods();

private:
    void *handle = nullptr;
    bool try_inject_seed(int64_t seed);
    static Dictionary get_lnk(const String &template_name, Ref<Resource> proxy);

public:
    EdgarNativeGenerator() = default;
    EdgarNativeGenerator(const EdgarNativeGenerator &) = delete;
    ~EdgarNativeGenerator() override;

    static Ref<EdgarNativeGenerator> cons(Dictionary nodes, Array edges, Array layers,
            Variant minimum_room_distance = 0, Variant room_template_repeat_mode_default = -1,
            Variant room_template_repeat_mode_override = -1);
    static Ref<EdgarNativeGenerator> from_resource(Ref<Resource> resource);
    static bool resource_valid(Ref<Resource> resource);

    void inject_seed(int64_t seed);
    Dictionary generate_layout();
    Dictionary generate_layout_with_seed_injection(int64_t seed);
};

#endif // EDGAR_GODOT_GENERATOR_H
