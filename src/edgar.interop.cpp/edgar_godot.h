//© Copyright 2014-2022, Juan Linietsky, Ariel Manzur and the Godot community (CC-BY 3.0)
#ifndef EDGAR_GODOT_H
#define EDGAR_GODOT_H

#include <godot_cpp/classes/ref.hpp>
#include <godot_cpp/classes/resource.hpp>

using namespace godot;

class EdgarNativeKernel : public RefCounted {
    GDCLASS(EdgarNativeKernel, RefCounted);

protected:
    static void _bind_methods();

public:
    static Ref<Resource> get_proxy();
};

#endif // EDGAR_GODOT_H
