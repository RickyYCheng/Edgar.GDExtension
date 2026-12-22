// SPDX-FileCopyrightText: 2026 RickyYCheng
// SPDX-License-Identifier: MIT

#pragma once

#include <edgar/generator.h>
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/variant.hpp>

namespace edgar {
using Generator = Edgar::GraphBasedGeneratorGrid2D<std::string>;

Edgar::LevelDescriptionGrid2D<std::string> decode_level(const godot::Dictionary &nodes,
        const godot::Array &edges, const godot::Array &layers, const godot::Variant &distance,
        const godot::Variant &default_mode, const godot::Variant &override_mode);
bool is_flag(const godot::Variant &value);
int32_t decode_seed(const godot::Variant &value);
godot::Dictionary encode_layout(const Edgar::LayoutGrid2D<std::string> &layout);
} // namespace edgar
