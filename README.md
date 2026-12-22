# Edgar.GDExtension

A C++17 graph-based room generator for Godot 4. Use it directly through ClassDB or as the native kernel for [Edgar.Godot](https://github.com/RickyYCheng/Edgar.Godot). The solver and its state live inside the extension.

## Build

Install Python 3, SCons 4 and a C++17 compiler for your target. The pinned [godot-cpp](https://github.com/godotengine/godot-cpp/tree/godot-4.3-stable) submodule targets the Godot 4.3 ABI. The tests run on Godot 4.8.

```sh
git submodule update --init godot-cpp
scons target=template_debug
scons target=template_release
```

SCons detects the host platform and architecture. To target another system, pass its `platform` and `arch` options with the appropriate toolchain. See the [library selectors](game/edgar.godot.gdextension/edgar.godot.gdextension) for supported paths. The editor loads the debug library. Release exports use the release library.

## Standalone

Copy the descriptor and matching libraries from `game/edgar.godot.gdextension/` into your project, preserving the `bin/` subdirectory. [The example](game/main.gd) joins two rooms with a hallway.

```gdscript
var generator: Variant = ClassDB.class_call_static(&"EdgarNativeGenerator", &"cons", nodes, edges, layers)
if generator != null:
    var layout: Dictionary = generator.generate_layout_with_seed_injection(7)
```

`cons` takes nodes, edges and template layers. Optional arguments are minimum room distance (0), default repeat mode (−1) and override mode (−1). An override takes precedence over the node’s mode and the default. Invalid input returns `null`. An unsuccessful search returns an empty dictionary. Seeded calls on a shared instance are serialized. Use separate generators for parallel searches.

## Edgar.Godot 0.7

With Godot closed, copy the extension as above. Replace the contents of `addons/edgar.godot/kernel/edgar_binding.gd` in your consumer project with [edgar_binding.gd.in](edgar_binding.gd.in), keeping the existing UID. Reimport the project and check `generator.get_backend() == &"native"` on a generator created through `EdgarGodotGenerator`. The optional backend argument asserts which kernel is installed.

Use the same engine, kernel build and ordered graph data on peers that regenerate from a seed. Exchange the final layout when peers can differ.

## Test

```sh
godot --headless --path game --import
godot --headless --path game --script res://tests/run.gd
scons geometry
./bin/geometry
```

To compare complete layouts with the GDScript kernel, keep both kernels and the examples in an imported Edgar.Godot 0.7 checkout. Run `godot --headless --path <checkout> --script <absolute-path-to-tests/parity.gd> -- 32`.

The [MIT-licensed C++ core](third_party/edgar/LICENSE) comes from [edgar.defold at f0917e2](https://github.com/RickyYCheng/edgar.defold/tree/f0917e29dd26d2846a09e5a10bfcd86b74ef0799). Local changes support limit outlines, injectable random streams and Godot’s seeded placement order.
