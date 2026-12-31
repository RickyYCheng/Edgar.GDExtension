# SPDX-FileCopyrightText: 2026 RickyYCheng
# SPDX-License-Identifier: MIT

extends SceneTree
## Run against an Edgar.Godot 0.7 checkout with both kernel sources installed.

const Guide := preload("res://examples/shared/guide.gd")
const Reference := preload("res://addons/edgar.godot/kernel/internal/edgar_gdscript_generator.gd")
var checked := 0
var failures := 0


func _initialize() -> void:
	_run.call_deferred()


func _run() -> void:
	var args := OS.get_cmdline_user_args()
	var samples := maxi(1, int(args[0])) if args.size() else 32
	if EdgarGodot.Binding.ID != &"native" or not Reference.is_available():
		printerr("Install the native binding and keep the GDScript reference kernel.")
		quit(2)
		return
	for page in Guide.SCENES.size():
		var scene: Node = load(Guide.SCENES[page]).instantiate()
		root.add_child(scene)
		var renderer: EdgarRenderer2D = scene.edgar_renderer
		var start := renderer.seed
		# Fog, streaming and multiplayer share the Vault graph.
		for i in (1 if page in [1, 2, 6] else samples):
			if page == 4 and i > 0:
				renderer.graph_seed = i - 1
				renderer.generate_layout()
			_compare(renderer.generator, renderer.level, start + i, Guide.SCENES[page])
		scene.free()
	var limit := load("res://examples/shared/level.edgar-graph") as EdgarGraphResource
	var generator := EdgarGodotGenerator.from_resource(limit)
	for i in samples:
		_compare(generator, limit, i, "limit room")
	_mixed_stream(samples, false)
	_mixed_stream(samples, true)
	print("Kernel parity: %d layouts, %d failures" % [checked, failures])
	quit(1 if failures or not checked else 0)


func _compare(native: EdgarGodotGenerator, level: EdgarGraphResource, value: int, label: String) -> void:
	checked += 1
	if not level or not native or native.get_backend() != &"native":
		failures += 1
		printerr("Missing native generator for ", label)
		return
	# The reference adapter consumes normalized inputs. The standalone extension
	# must produce the same layout directly from the original graph resource.
	var reference := Reference.cons(native._nodes, native._edges, native._layers, level.minimum_room_distance,
			level.room_template_repeat_mode_default, level.room_template_repeat_mode_override)
	var direct: RefCounted = ClassDB.class_call_static(&"EdgarNativeGenerator", &"from_resource", level)
	var actual := native.generate_layout_with_seed_injection(value)
	var expected := native._layout(reference.generate_layout_with_seed_injection(value)) if reference else {}
	var standalone := native._layout(direct.generate_layout_with_seed_injection(value)) if direct else {}
	if actual.is_empty() or actual != expected or var_to_bytes(actual) != var_to_bytes(expected) \
			or standalone != actual or var_to_bytes(standalone) != var_to_bytes(actual) \
			or actual != native.generate_layout_with_seed_injection(value):
		failures += 1
		printerr("Layout mismatch at ", label, ", seed ", value)


# Exercise collapsed-neighbor order, disjoint door ranges and four-sided corridors.
func _mixed_stream(samples: int, four_sides: bool) -> void:
	var nodes := {}
	var edges := []
	for i in 6:
		nodes[str(i)] = {"repeat_mode": 0, "is_corridor_room": i >= 4, "edgar_layer": int(i >= 4)}
	for pair in [[0, 4], [1, 4], [1, 2], [2, 5], [5, 3], [3, 0]]:
		edges.append({"from_node": str(pair[0]), "to_node": str(pair[1])})
	var layers := [{"room": _link(6, four_sides)}, {"hall": _link(2, four_sides)}]
	var native: RefCounted = ClassDB.class_call_static(&"EdgarNativeGenerator", &"cons", nodes, edges, layers)
	var reference := Reference.cons(nodes, edges, layers, 0, -1, -1)
	if not native or not reference:
		printerr("Cannot create mixed graph")
		failures += 1
		return
	for i in samples:
		var value := (i * 18974673 & 0xffffffff) - 2147483648
		reference.inject_seed(value)
		if not native.begin_generation(value):
			printerr("Cannot start mixed graph, seed ", value)
			failures += 1
			return
		var step: Dictionary = native.step_generation(1 + i % 5, 0)
		while not step.done:
			step = native.step_generation(1 + i % 5, 0)
		for actual: Dictionary in [step.layout, native.generate_layout()]:
			var expected: Dictionary = reference.generate_layout()
			checked += 1
			for layout: Dictionary in [actual, expected]:
				for room in layout.get("rooms", []):
					room.outline = PackedVector2Array(room.outline)
			if actual.get("rooms", []).size() != 6 or actual != expected or var_to_bytes(actual) != var_to_bytes(expected):
				printerr("Mixed graph stream mismatch, seed ", value, ", four sides ", four_sides)
				failures += 1
				break


func _link(width: int, four_sides: bool) -> Dictionary:
	var height := 3 if width == 2 and four_sides else 5
	var stride := 1 if four_sides else 2
	var doors: Array[PackedVector2Array] = []
	for y in range(0, height - 1, stride):
		for x in [0, width]:
			doors.append(PackedVector2Array([Vector2(x, y), Vector2(x, y + 1)]))
	if width > 2 or four_sides:
		for x in range(0, width - 1, stride):
			for y in [0, height]:
				doors.append(PackedVector2Array([Vector2(x, y), Vector2(x + 1, y)]))
	return {
		"boundary": PackedVector2Array([Vector2.ZERO, Vector2(width, 0), Vector2(width, height), Vector2(0, height)]),
		"doors": doors,
		"transformations": [0, 1, 2, 3],
	}
