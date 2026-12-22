# SPDX-FileCopyrightText: 2026 RickyYCheng
# SPDX-License-Identifier: MIT

extends SceneTree
## Run against an Edgar.Godot 0.7 checkout with both kernel sources installed.

const Guide := preload("res://examples/shared/guide.gd")
const Reference := preload("res://addons/edgar.godot/kernel/edgar_gdscript_generator.gd")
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
	var limit := load("res://examples/shared/level.edgar-graph")
	var generator := EdgarGodotGenerator.from_resource(limit)
	for i in samples:
		_compare(generator, limit, i, "limit room")
	print("Kernel parity: %d layouts, %d failures" % [checked, failures])
	quit(1 if failures or not checked else 0)


func _compare(native: EdgarGodotGenerator, level: Resource, value: int, label: String) -> void:
	checked += 1
	if not native or native.get_backend() != &"native":
		failures += 1
		printerr("Missing native generator for ", label)
		return
	# Use the same normalized metadata and public layout checks on both results.
	var reference := Reference.cons(native._nodes, native._edges, native._layers,
			level.get_meta("minimum_room_distance", 0), level.get_meta("room_template_repeat_mode_default", -1),
			level.get_meta("room_template_repeat_mode_override", -1))
	var actual := native.generate_layout_with_seed_injection(value)
	if not reference or actual.is_empty() or actual != native._layout(reference.generate_layout_with_seed_injection(value)) \
			or actual != native.generate_layout_with_seed_injection(value):
		failures += 1
		printerr("Layout mismatch at ", label, ", seed ", value)
