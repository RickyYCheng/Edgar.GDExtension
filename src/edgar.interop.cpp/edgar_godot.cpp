#include <godot_cpp/core/class_db.hpp>

#include <godot_cpp/classes/project_settings.hpp>
#include <godot_cpp/classes/resource_loader.hpp>

#include "edgar_godot.h"

using namespace godot;

Ref<Resource> EdgarNativeKernel::get_proxy() {
    String path = ProjectSettings::get_singleton()->get_setting("Edgar/kernel/edgar_kernel_proxy", "res://addons/edgar.godot/proxy/yati/edgar_yati_proxy.gd");
    ResourceLoader *loader = ResourceLoader::get_singleton();
    return !path.is_empty() && loader->exists(path) ? loader->load(path) : Ref<Resource>();
}

void EdgarNativeKernel::_bind_methods() {
    ClassDB::bind_static_method(get_class_static(), D_METHOD("get_proxy"), &EdgarNativeKernel::get_proxy);
}
