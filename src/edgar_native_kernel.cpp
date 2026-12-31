// SPDX-FileCopyrightText: 2026 RickyYCheng
// SPDX-License-Identifier: MIT

#include "edgar_native_kernel.h"

#include <godot_cpp/classes/project_settings.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/resource_uid.hpp>
#include <godot_cpp/core/class_db.hpp>

using namespace godot;

String EdgarNativeKernel::resolve_path(const String &reference) {
    if (!reference.begins_with("uid://")) {
        return reference;
    }
    auto *uids = ResourceUID::get_singleton();
    const int64_t id = uids->text_to_id(reference);
    return uids->has_id(id) ? uids->get_id_path(id) : String();
}

Ref<Resource> EdgarNativeKernel::get_proxy() {
    const Variant setting = ProjectSettings::get_singleton()->get_setting(
            "Edgar/kernel/edgar_kernel_proxy", "res://addons/edgar.godot/templates/2d/internal/yati/edgar_yati_proxy.gd");
    if (setting.get_type() != Variant::STRING) {
        return {};
    }
    const String path = resolve_path(setting);
    auto *loader = ResourceLoader::get_singleton();
    if (!path.begins_with("res://") || path.contains("..") || !path.ends_with(".gd") ||
            !loader->exists(path, "Script")) {
        return {};
    }
    return loader->load(path, "Script");
}

void EdgarNativeKernel::_bind_methods() {
    ClassDB::bind_static_method(get_class_static(), D_METHOD("get_proxy"), &EdgarNativeKernel::get_proxy);
}
