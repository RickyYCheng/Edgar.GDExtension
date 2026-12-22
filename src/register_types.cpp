// SPDX-FileCopyrightText: 2026 RickyYCheng
// SPDX-License-Identifier: MIT

#include "edgar_native_kernel.h"
#include "edgar_native_generator.h"

#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/godot.hpp>

namespace {
void initialize(godot::ModuleInitializationLevel level) {
    if (level == godot::MODULE_INITIALIZATION_LEVEL_SCENE) {
        godot::ClassDB::register_internal_class<EdgarNativeKernel>();
        godot::ClassDB::register_internal_class<EdgarNativeGenerator>();
    }
}

void terminate(godot::ModuleInitializationLevel) {}
} // namespace

extern "C" GDExtensionBool GDE_EXPORT edgar_gdextension_library_init(
        GDExtensionInterfaceGetProcAddress get_proc_address, GDExtensionClassLibraryPtr library,
        GDExtensionInitialization *initialization) {
    godot::GDExtensionBinding::InitObject binding(get_proc_address, library, initialization);
    binding.register_initializer(initialize);
    binding.register_terminator(terminate);
    binding.set_minimum_library_initialization_level(godot::MODULE_INITIALIZATION_LEVEL_SCENE);
    return binding.init();
}
