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

`cons` takes nodes, edges and template layers. A room with no `edgar_layer` uses layer 0. A missing `is_corridor_room` means an ordinary room. Optional arguments are minimum room distance (0), default repeat mode (−1) and override mode (−1). An override takes precedence over the node’s mode and the default. Invalid input returns `null`. An unsuccessful search returns an empty dictionary. Seeded calls on a shared instance are serialized. Use separate generators for parallel searches.

Use `ClassDB.class_call_static(&"EdgarNativeGenerator", &"from_resource", graph)` with an `EdgarGraphResource` or another resource implementing `get_edgar_graph_data()`. File-backed graphs use sorted room names for seed replay. In-memory graphs retain insertion order. Standalone projects may also supply graph metadata on a `Resource` marked `is_edgar_graph = true`.

Resource layers contain lists of template paths or scene UIDs. The extension reads `lnk` from the scene root or its inherited base without instantiating the scene. With Edgar.Godot installed, its template proxy also resolves Tiled maps.

### Spread a search across frames

One caller drives a generator at a time. `begin_generation()` continues its random stream. Pass a seed to reset the stream and start in one call. In a Node, yield between slices with `await`.

```gdscript
func build_layout(generator: RefCounted) -> Dictionary:
    if not generator.begin_generation(7):
        return {}
    var result: Dictionary = generator.step_generation()
    while not result.done:
        await get_tree().process_frame
        result = generator.step_generation()
    return result.layout
```

`step_generation(64, 2)` defaults to 64 iterations and a cooperative 2 ms budget. Use 0 ms to limit only iterations. The total search limit is 12,000 perturbations. The first excess attempt returns `iteration_limit` at 12,001. An invalid budget returns `invalid_budget` without advancing. Each result reports `status`, cumulative `iterations`, active `elapsed_ms` and any `error`. Only `success` includes rooms.

While `is_generating()` is true, a second start, reseeding and synchronous generation are blocked. `cancel_generation()` releases the search immediately. The next step reports `cancelled` once, then `idle`. A new search discards the pending cancellation.

## Edgar.Godot 0.7

With Godot closed, copy the extension as above. Replace the contents of `addons/edgar.godot/kernel/internal/edgar_binding.gd` in your consumer project with [edgar_binding.gd.in](edgar_binding.gd.in). Keep its UID and the adjacent `generator_factory.gd`. Reopen the project to let Godot discover the extension. Both native classes are internal ClassDB entries. Use `EdgarGodotGenerator` in the plugin and check `generator.get_backend() == &"native"`. The optional backend argument checks the installed binding. A mismatch returns `null`.

Use the same engine, kernel build and ordered graph data on peers that regenerate from a seed. Exchange the final layout when peers can differ.

## Test

```sh
godot --headless --path game --import
godot --headless --path game --script res://tests/run.gd
scons core_tests
./bin/geometry
./bin/generator
```

To compare example layouts and mixed corridor seed streams, keep both kernels and the examples in an imported Edgar.Godot 0.7 checkout. Run `godot --headless --path <checkout> --script <absolute-path-to-tests/parity.gd> -- 32`.

The [MIT-licensed C++ core](third_party/edgar/LICENSE) comes from [edgar.defold at f0917e2](https://github.com/RickyYCheng/edgar.defold/tree/f0917e29dd26d2846a09e5a10bfcd86b74ef0799). Local changes support limit outlines, shared corridor spaces, injectable random streams, Godot’s seeded placement order and progress reporting on exceptions.
