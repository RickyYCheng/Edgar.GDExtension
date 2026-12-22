// SPDX-FileCopyrightText: 2026 RickyYCheng
// SPDX-License-Identifier: MIT

#include "edgar_native_kernel.h"

#include <godot_cpp/classes/project_settings.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/core/class_db.hpp>

using namespace godot;

Ref<Resource> EdgarNativeKernel::get_proxy() {
    const Variant setting = ProjectSettings::get_singleton()->get_setting(
            "Edgar/kernel/edgar_kernel_proxy", "res://addons/edgar.godot/proxy/yati/edgar_yati_proxy.gd");
    if (setting.get_type() != Variant::STRING) {
        return {};
    }
    const String path = setting;
    auto *loader = ResourceLoader::get_singleton();
    if ((!path.begins_with("res://") && !path.begins_with("uid://")) || path.contains("..") ||
            !loader->exists(path, "Script")) {
        return {};
    }
    return loader->load(path, "Script");
}

void EdgarNativeKernel::_bind_methods() {
    ClassDB::bind_static_method(get_class_static(), D_METHOD("get_proxy"), &EdgarNativeKernel::get_proxy);
}
