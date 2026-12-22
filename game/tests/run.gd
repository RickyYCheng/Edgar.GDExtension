# SPDX-FileCopyrightText: 2026 RickyYCheng
# SPDX-License-Identifier: MIT

extends SceneTree

const GENERATOR := &"EdgarNativeGenerator"
const PROXY_PATH := "Edgar/kernel/edgar_kernel_proxy"
const PROXY := preload("proxy.gd")
const ROOM := "res://tests/room.tscn"
const NODES := {
	"A": {"edgar_layer": 0, "is_corridor_room": false},
	"Ω": {"edgar_layer": 0.0, "is_corridor_room": 0.0, "repeat_mode": 2.0},
	"H": {"edgar_layer": 1.0, "is_corridor_room": 1.0},
}
const EDGES := [{"from_node": "A", "to_node": "H"}, {"from_node": "H", "to_node": "Ω"}]
var checks := 0
var failures := 0


func _initialize() -> void:
	_check(ClassDB.class_exists(&"EdgarNativeKernel"), "native kernel registration")
	_check(ClassDB.is_parent_class(GENERATOR, &"RefCounted"), "generator lifetime")
	if not failures:
		_contract()
		_seed_and_repeat()
		_geometry()
		_resources()
		_invalid()
		_lifetimes()
	print("Edgar.GDExtension: %d checks, %d failures" % [checks, failures])
	quit(1 if failures else 0)


func _check(ok: bool, label: String) -> void:
	checks += 1
	if not ok:
		printerr("FAIL ", label)
		failures += 1


func _link(width: int) -> Dictionary:
	return {
		"boundary": [Vector2i.ZERO, Vector2i(width, 0), Vector2i(width, 3), Vector2i(0, 3)],
		"doors": [PackedVector2Array([Vector2(0, 1), Vector2(0, 2)]), [Vector2i(width, 1), Vector2i(width, 2)]],
	}


func _layers() -> Array:
	return [{"amber": _link(4), "café": _link(4)}, {"passage": _link(2)}]


func _make(nodes: Dictionary, edges: Array, layers: Array, distance = 0, fallback = -1, forced = -1) -> Variant:
	return ClassDB.class_call_static(GENERATOR, &"cons", nodes, edges, layers, distance, fallback, forced)


func _contract() -> void:
	var methods := {&"cons": 6, &"inject_seed": 1, &"generate_layout": 0, &"generate_layout_with_seed_injection": 1}
	for method in ClassDB.class_get_method_list(GENERATOR, true):
		if methods.has(method.name):
			_check(method.args.size() == methods[method.name], method.name)
			_check(bool(method.flags & METHOD_FLAG_STATIC) == (method.name == &"cons"), method.name)
			methods.erase(method.name)
	_check(methods.is_empty(), "required factory and instance methods")
	var generator: Variant = ClassDB.class_call_static(GENERATOR, &"cons", NODES, EDGES, _layers())
	_check(generator != null and generator.get_class() == GENERATOR, "three-argument factory")


func _paired(layout: Dictionary) -> bool:
	var by_name := {}
	for room in layout.get("rooms", []):
		by_name[room.room] = room
	if by_name.size() != 3 or not by_name.has_all(["A", "Ω", "H"]):
		return false
	if by_name.H.template != "passage" or not by_name.H.is_corridor or by_name.H.doors.size() != 2:
		return false
	for name in ["A", "Ω"]:
		var room: Dictionary = by_name[name]
		if room.template not in ["amber", "café"] or room.is_corridor or room.doors.size() != 1:
			return false
		var link: Dictionary = room.doors[0]
		if link.from_room != name or link.to_room != "H" or link.door_line.from.distance_to(link.door_line.to) != 1:
			return false
		var matched := false
		for other in by_name.H.doors:
			if other.from_room == "H" and other.to_room == name:
				matched = room.position + link.door_line.from == by_name.H.position + other.door_line.to \
						and room.position + link.door_line.to == by_name.H.position + other.door_line.from
		if not matched:
			return false
	return true


func _seed_and_repeat() -> void:
	var layers := _layers()
	var first: Variant = _make(NODES, EDGES, layers)
	var other: Variant = _make(NODES, EDGES, layers, 0.0, 2.0)
	var loose: Variant = _make(NODES, EDGES, layers, 0, 2, 0)
	_check(first != null and other != null and loose != null, "factories with numeric flags")
	if not first or not other or not loose:
		return
	layers[0].clear()
	var repeated := false
	var choices := {}
	for value in [0, 1, 2, 3, 4, 5, 6, 7, -1, -2147483648, 2147483647]:
		var layout: Dictionary = first.generate_layout_with_seed_injection(value)
		_check(_paired(layout), "mirrored world doors %d" % value)
		if layout.is_empty():
			continue
		_check(layout.rooms[0].template != layout.rooms[1].template, "shared repeat policy")
		choices[layout.rooms[0].template] = true
		other.inject_seed(value & 0xffffffff)
		_check(layout == other.generate_layout(), "signed seed replay")
		_check(first.generate_layout() == other.generate_layout(), "independent streams")
		var relaxed: Dictionary = loose.generate_layout_with_seed_injection(value)
		_check(_paired(relaxed), "repeat override")
		repeated = repeated or relaxed.rooms[0].template == relaxed.rooms[1].template
		var saved := layout.duplicate(true)
		layout.rooms[0].doors.clear()
		_check(first.generate_layout_with_seed_injection(value) == saved, "independent result storage")
	_check(repeated and choices.size() == 2, "template variation and override precedence")
	var strict: Variant = _make(NODES, EDGES, _layers(), 2)
	var impossible: Variant = _make(NODES, EDGES, _layers(), 3)
	_check(_paired(strict.generate_layout_with_seed_injection(1)), "exact clearance")
	_check(impossible.generate_layout_with_seed_injection(1).is_empty(), "insufficient clearance")


func _geometry() -> void:
	var corners := [
		Vector2(4, 3), Vector2(3, -4), Vector2(-4, -3), Vector2(-3, 4),
		Vector2(4, -3), Vector2(-4, 3), Vector2(3, 4), Vector2(-3, -4),
	]
	for operation in 8:
		var link := _link(4)
		link.transformations = PackedInt64Array([operation])
		var generator: Variant = _make({"A": NODES.A}, [], [{"room": link}])
		var layout: Dictionary = generator.generate_layout_with_seed_injection(0)
		_check(layout.rooms.size() == 1, "single room")
		var room: Dictionary = layout.rooms[0]
		_check(room.transformation == operation and corners[operation] in room.outline, "transform %d" % operation)
		_check(room.outline.size() == 4 and room.position == -Vector2.ZERO.min(corners[operation]), "normalized origin")
	var link := _link(4)
	link.doors = [[Vector2(0, 0), Vector2(0, 1), Vector2(0, 2), Vector2(0, 3)]]
	var nodes := {"A": NODES.A, "B": NODES.A}
	var edges := [{"from_node": "A", "to_node": "B"}]
	var one_side: Variant = _make(nodes, edges, [{"room": link}])
	_check(one_side.generate_layout().is_empty(), "incompatible door directions")
	link.transformations = PackedInt32Array([0, 5])
	var mirrored: Variant = _make(nodes, edges, [{"room": link}])
	var result: Dictionary = mirrored.generate_layout_with_seed_injection(11)
	var door: Dictionary = result.rooms[0].doors[0].door_line
	_check(door.from.distance_to(door.to) == 1, "individual polyline segments")


func _resource(resource: Resource) -> Variant:
	return ClassDB.class_call_static(GENERATOR, &"from_resource", resource)


func _resources() -> void:
	var level := Resource.new()
	_check(_resource(null) == null and _resource(level) == null, "missing metadata")
	level.set_meta("is_edgar_graph", "yes")
	_check(not ClassDB.class_call_static(GENERATOR, &"resource_valid", level), "invalid graph flag")
	level.set_meta("is_edgar_graph", true)
	level.set_meta("nodes", {"A": NODES.A})
	level.set_meta("edges", [])
	level.set_meta("layers", [PackedStringArray([ROOM])])
	var generator: Variant = _resource(level)
	_check(generator != null and generator.generate_layout().rooms[0].template == ROOM, "root scene metadata")
	level.set_meta("layers", [[ROOM, ROOM]])
	_check(_resource(level) == null, "duplicate template")
	level.set_meta("layers", [["res://tests/missing.tscn"]])
	_check(_resource(level) == null, "missing template")
	level.set_meta("layers", [["virtual"], ["virtual"]])
	ProjectSettings.set_setting(PROXY_PATH, "res://tests/proxy.gd")
	generator = _resource(level)
	_check(generator != null and generator.generate_layout().rooms[0].template == "virtual", "static proxy")
	_check(PROXY.requests == ["virtual"], "per-resource proxy cache")
	ProjectSettings.set_setting(PROXY_PATH, null)


func _invalid() -> void:
	var layers := _layers()
	for input in [[null, EDGES, layers], [NODES, "edge", layers], [NODES, EDGES, null]]:
		_check(ClassDB.class_call_static(GENERATOR, &"cons", input[0], input[1], input[2]) == null, "malformed container")
	_check(_make(NODES, EDGES, layers + [null]) == null, "malformed unused layer")
	for bad in [-1, 0.5, 0x80000000, NAN, INF, "0"]:
		_check(_make(NODES, EDGES, layers, bad) == null, "invalid distance")
	for bad in [-2, 3, 0.2, NAN, "0"]:
		_check(_make(NODES, EDGES, layers, 0, bad) == null, "invalid default policy")
		_check(_make(NODES, EDGES, layers, 0, -1, bad) == null, "invalid override policy")
	for bad in [[], [EDGES[0]], EDGES + [EDGES[0]], EDGES + [{"from_node": "A", "to_node": "A"}],
			[{"from_node": "H", "to_node": "missing"}], [null]]:
		_check(_make(NODES, bad, layers) == null, "invalid graph")
	for bad in [{}, {"A": {}}, {"A": {"edgar_layer": 0, "is_corridor_room": 2}},
			{"A": {"edgar_layer": 2, "is_corridor_room": false}}, {"A": NODES.A, "B": NODES.A}]:
		_check(_make(bad, [], layers) == null, "invalid node or disconnected graph")
	for patch in [{"boundary": []}, {"boundary": [Vector2(NAN, 1), Vector2(2, 1), Vector2.ZERO, Vector2(0, 1)]},
			{"doors": [[Vector2.ONE]]}, {"doors": [[Vector2.ZERO, Vector2.ONE]]},
			{"doors": [[Vector2(1, 1), Vector2(1, 2)]]}, {"doors": [[Vector2(0, 0.5), Vector2(0, 1)]]},
			{"transformations": []}, {"transformations": [8]}, {"transformations": [1.25]}]:
		var link := _link(4)
		link.merge(patch, true)
		_check(_make({"A": NODES.A}, [], [{"room": link}]) == null, "invalid geometry %s" % patch)
	var good: Variant = _make(NODES, EDGES, layers)
	for bad in [-2147483649, 0x100000000, null, INF, 0.1, "1"]:
		_check(good.generate_layout_with_seed_injection(bad).is_empty(), "invalid seed")
	_check(_paired(good.generate_layout_with_seed_injection(1)), "recovery after rejection")


func _worker(generator: RefCounted, offset: int, expected: Array) -> bool:
	for i in 32:
		var value := (i + offset) % expected.size()
		if generator.generate_layout_with_seed_injection(value) != expected[value]:
			return false
	return true


func _lifetimes() -> void:
	var generator: Variant = _make(NODES, EDGES, _layers())
	var expected := []
	for value in 8:
		expected.append(generator.generate_layout_with_seed_injection(value))
	var threads: Array[Thread] = []
	for i in 4:
		var thread := Thread.new()
		threads.append(thread)
		_check(thread.start(_worker.bind(generator, i, expected)) == OK, "worker started")
	for thread in threads:
		_check(thread.wait_to_finish() == true, "atomic seed and generation")
	for i in 100:
		generator = _make(NODES, EDGES, _layers())
		_check(_paired(generator.generate_layout()), "repeated generation")
		var reference: WeakRef = weakref(generator)
		generator = null
		_check(reference.get_ref() == null, "generator released")
