// SPDX-FileCopyrightText: 2026 RickyYCheng
// SPDX-License-Identifier: MIT

#pragma once

#include <godot_cpp/classes/ref.hpp>
#include <godot_cpp/classes/resource.hpp>

class EdgarNativeKernel : public godot::RefCounted {
    GDCLASS(EdgarNativeKernel, godot::RefCounted);

protected:
    static void _bind_methods();

public:
    static godot::String resolve_path(const godot::String &reference);
    static godot::Ref<godot::Resource> get_proxy();
};
