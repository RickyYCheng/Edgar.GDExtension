# Edgar.GDExtension

Edgar.GDExtension is the Godot-Cpp binding library for [Edgar-Dotnet](https://github.com/OndrejNepozitek/Edgar-DotNet), implemented via C# Native Aot technology. It aims to provide Edgar usage opportunities for non-Godot-CSharp users.

Please note the following:
- This is a self-built native backend for [Edgar.Godot](https://github.com/RickyYCheng/Edgar.Godot.git), not a third plugin package. Installing the `.gdextension` alone does not switch the GDScript or Managed ZIP to Native.

- Build for your Godot version, target platform, architecture and configuration. Compilation requires the .NET SDK.

- All strings are handled in UTF-8 encoding.

## Using the Edgar.Godot API

Install the `.gdextension` and matching libraries. With Godot closed, follow the [Native integration instructions](https://github.com/RickyYCheng/Edgar.Godot/blob/main/packaging/README.md#native) in your **local consumer project only**. Start from the GDScript ZIP, omit `kernel/edgar.gdscript/` and `kernel/edgar_gdscript_generator.gd` with its `.uid`, and replace the contents of `kernel/edgar_binding.gd` with `packaging/native.gd.in` from Edgar.Godot. Keep `edgar_binding.gd.uid` and leave the source checkout unchanged.

After reimport, use the shared GDScript API: `var generator := EdgarGodotGenerator.cons(nodes, edges, layers)`. Check `generator != null and generator.get_backend() == &"native"` before generating. The optional seventh argument `&"native"` only asserts the installed kernel ID; it cannot select or switch kernels.

## Standalone native backend example

This repository provides only the native backend. `EdgarNativeKernel` and `EdgarNativeGenerator` are internal ClassDB registrations, not global GDScript identifiers. The standalone example below uses `ClassDB.class_call_static`. The three-argument factory uses distance `0` and leaves both repeat policies unspecified (`-1`). An explicit override takes precedence over a node's `repeat_mode`, which takes precedence over the default.

```gdscript
extends Node

func _ready() -> void:
	var nodes : Dictionary = { 
		"_GraphNode_00000": { 
			"edgar_layer": 1, 
			"is_corridor_room": false, 
			"position_offset": Vector2(400.0, 280.0) 
		}, 
		"_GraphNode_00001": { 
			"edgar_layer": 0, 
			"is_corridor_room": false, 
			"position_offset": Vector2(80.0, 100.0) 
		}, 
		"_GraphNode_28080": { 
			"edgar_layer": 0, 
			"is_corridor_room": false, 
			"position_offset": Vector2(400.0, 100.0) 
		}, 
		"_GraphNode_28096": { 
			"edgar_layer": 0, 
			"is_corridor_room": false, 
			"position_offset": Vector2(740.0, 100.0)
		} 
	}
	var edges : Array[Dictionary] = [
		{ "from_node": "_GraphNode_00001", "to_node": "_GraphNode_28080" }, 
		{ "from_node": "_GraphNode_28080", "to_node": "_GraphNode_28096" }, 
		{ "from_node": "_GraphNode_00001", "to_node": "_GraphNode_00000" }
	]
	var layers : Array[Dictionary] = [
		{ 
			"res://assets/basic.tmj": { 
				"boundary": [Vector2(0.0, 256.0), Vector2(0.0, 0.0), Vector2(256.0, 0.0), Vector2(256.0, 256.0)], 
				"doors": [
					[Vector2(256.0, 96.0), Vector2(256.0, 80.0), Vector2(256.0, 64.0), Vector2(256.0, 48.0), Vector2(256.0, 32.0)], 
					[Vector2(0.0, 160.0), Vector2(0.0, 176.0), Vector2(0.0, 192.0), Vector2(0.0, 208.0), Vector2(0.0, 224.0)]
				] 
			} 
		}, 
		{ 
			"res://assets/limit.tmj": { 
				"boundary": [Vector2(0.0, -16.0), Vector2(1136.0, -16.0), Vector2(1136.0, 976.0), Vector2(-16.0, 976.0), Vector2(-16.0, 0.0), Vector2(0.0, 0.0), Vector2(0.0, 960.0), Vector2(1120.0, 960.0), Vector2(1120.0, 0.0), Vector2(0.0, 0.0)], 
				"doors": [
					[Vector2(0.0, 864.0), Vector2(0.0, 848.0), Vector2(0.0, 832.0), Vector2(0.0, 816.0), Vector2(0.0, 800.0)]
				] 
			} 
		}
	]
	var generator: Variant = ClassDB.class_call_static(&"EdgarNativeGenerator", &"cons", nodes, edges, layers)
	if generator == null:
		push_error("Native generator creation failed")
		return
	var layout: Dictionary = generator.generate_layout()
	if layout.is_empty():
		push_error("Native layout generation failed")
		return
	print(layout)
```
