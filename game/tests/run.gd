# SPDX-FileCopyrightText: 2026 RickyYCheng
# SPDX-License-Identifier: MIT

extends SceneTree

class GraphProvider extends Resource:
	var data: Variant

	func get_edgar_graph_data() -> Variant:
		return data


const GENERATOR := &"EdgarNativeGenerator"
const PROXY_PATH := "Edgar/kernel/edgar_kernel_proxy"
const PROXY := preload("proxy.gd")
const ROOM := "res://tests/room.tscn"
const INHERITED := "res://tests/inherited_room.tscn"
const NODES := {
	"A": {"edgar_layer": 0, "is_corridor_room": false},
	"Ω": {"edgar_layer": 0.0, "is_corridor_room": 0.0, "repeat_mode": 2.0},
	"H": {"edgar_layer": 1.0, "is_corridor_room": 1.0},
}
const EDGES := [{"from_node": "A", "to_node": "H"}, {"from_node": "H", "to_node": "Ω"}]
var checks := 0
var failures := 0


func _initialize() -> void:
	_run.call_deferred()


func _run() -> void:
	_check(ClassDB.class_exists(&"EdgarNativeKernel"), "native kernel registration")
	_check(ClassDB.is_parent_class(GENERATOR, &"RefCounted"), "generator lifetime")
	if not failures:
		_contract()
		_seed_and_repeat()
		_geometry()
		_resources()
		_graph_provider()
		_invalid()
		_lifetimes()
		await _stepping()
		_stop_conditions()
		_competing_starts()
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
	# Internal ClassDB entries must leave script class names available to the host.
	for id in [&"EdgarNativeKernel", GENERATOR]:
		var script := GDScript.new()
		script.source_code = "class_name %s\nextends RefCounted\n" % id
		_check(script.reload() == OK and script.get_global_name() == id, "host can declare " + id)
	var methods := {&"cons": 6, &"inject_seed": 1, &"generate_layout": 0, &"generate_layout_with_seed_injection": 1,
			&"begin_generation": 1, &"step_generation": 2, &"cancel_generation": 0, &"is_generating": 0}
	for method in ClassDB.class_get_method_list(GENERATOR, true):
		if methods.has(method.name):
			_check(method.args.size() == methods[method.name], method.name)
			_check(bool(method.flags & METHOD_FLAG_STATIC) == (method.name == &"cons"), method.name)
			if method.name == &"step_generation":
				_check(method.default_args == [64, 2], "default slice budgets")
			elif method.name == &"begin_generation":
				_check(method.default_args == [null], "optional seed")
			methods.erase(method.name)
	_check(methods.is_empty(), "required factory and instance methods")
	var generator: Variant = ClassDB.class_call_static(GENERATOR, &"cons", NODES, EDGES, _layers())
	_check(generator != null and generator.get_class() == GENERATOR, "three-argument factory")
	if generator == null:
		return
	var layout: Dictionary = generator.generate_layout_with_seed_injection(42)
	_check(_paired(layout), "contract layout")
	if layout.is_empty():
		return
	var room: Dictionary = layout.rooms[0]
	_check(layout.rooms.get_typed_builtin() == TYPE_DICTIONARY and room.doors.get_typed_builtin() == TYPE_DICTIONARY,
			"room and door arrays preserve their element type")
	_check(room.keys() == ["room", "position", "outline", "is_corridor", "transformation", "doors", "template"],
			"stable field order for Variant serialization")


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
	for flag in ["yes", false, 0, 0.0, 2]:
		level.set_meta("is_edgar_graph", flag)
		_check(not ClassDB.class_call_static(GENERATOR, &"resource_valid", level), "invalid graph flag %s" % flag)
	level.set_meta("is_edgar_graph", true)
	level.set_meta("nodes", {"A": NODES.A})
	level.set_meta("edges", [])
	level.set_meta("layers", [PackedStringArray([ROOM])])
	var generator: Variant = _resource(level)
	_check(generator != null and generator.generate_layout().rooms[0].template == ROOM, "root scene metadata")
	var scene_uid := ResourceUID.id_to_text(ResourceLoader.get_resource_uid(INHERITED))
	_check(scene_uid.begins_with("uid://"), "inherited scene UID")
	for reference in [INHERITED, scene_uid]:
		level.set_meta("layers", [[reference]])
		generator = _resource(level)
		_check(generator != null and generator.generate_layout().rooms[0].template == reference, "inherited scene metadata")
	level.set_meta("layers", [[ROOM, ROOM]])
	_check(_resource(level) == null, "duplicate template")
	level.set_meta("layers", [["res://tests/missing.tscn"]])
	_check(_resource(level) == null, "missing template")
	level.set_meta("layers", [["virtual"], ["virtual"]])
	var proxy_path := "res://tests/proxy.gd"
	for reference in [proxy_path, ResourceUID.id_to_text(ResourceLoader.get_resource_uid(proxy_path))]:
		PROXY.requests.clear()
		ProjectSettings.set_setting(PROXY_PATH, reference)
		generator = _resource(level)
		_check(generator != null and generator.generate_layout().rooms[0].template == "virtual", "static proxy")
		_check(PROXY.requests == ["virtual"], "per-resource proxy cache")
	ProjectSettings.set_setting(PROXY_PATH, null)


func _graph_provider() -> void:
	var graph := GraphProvider.new()
	graph.data = {"nodes": {"Z": {}, "A": {}}, "edges": [{"from_node": "Z", "to_node": "A"}],
			"layers": [[ROOM, INHERITED]], "room_template_repeat_mode_default": 2}
	_check(ClassDB.class_call_static(GENERATOR, &"resource_valid", graph), "graph data provider")
	var generator: Variant = _resource(graph)
	var original: Dictionary = generator.generate_layout_with_seed_injection(3) if generator else {}
	_check(not original.is_empty() and original.rooms[0].room == "Z", "procedural room order and node defaults")
	graph.take_over_path("res://tests/provider.edgar-graph")
	generator = _resource(graph)
	var sorted: Dictionary = generator.generate_layout_with_seed_injection(3) if generator else {}
	_check(not sorted.is_empty() and sorted.rooms[0].room == "A", "file graph room order")
	_check(graph.data.nodes.keys() == ["Z", "A"] and graph.data.nodes.A.is_empty(), "provider data is read-only")
	for field in ["minimum_room_distance", "room_template_repeat_mode_default", "room_template_repeat_mode_override"]:
		var invalid := GraphProvider.new()
		invalid.data = graph.data.duplicate()
		invalid.data[field] = -2
		_check(_resource(invalid) == null, "provider option " + field)
	graph.set_meta("is_edgar_graph", true)
	for field in graph.data:
		graph.set_meta(field, graph.data[field])
	for bad in [null, 42, {}, {"nodes": {}, "edges": [], "layers": "invalid"}]:
		graph.data = bad
		_check(_resource(graph) == null, "invalid provider data cannot fall back to metadata")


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
	var defaults: Variant = _make({"A": {}}, [], layers)
	var explicit: Variant = _make({"A": NODES.A}, [], layers)
	_check(defaults != null and defaults.generate_layout_with_seed_injection(7) == explicit.generate_layout_with_seed_injection(7),
			"missing fields use the editor defaults")
	for bad in [{}, {"A": {"edgar_layer": null}}, {"A": {"is_corridor_room": null}},
			{"A": {"edgar_layer": 0, "is_corridor_room": 2}},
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


func _check_step(result: Dictionary, status: String) -> void:
	_check(result.status is String and result.status == status, "step status %s" % status)
	_check(result.done is bool and result.done == (status not in ["running", "invalid_budget"]), "step completion")
	_check(result.iterations is int and result.iterations >= 0 and result.elapsed_ms is int and result.elapsed_ms >= 0,
			"nonnegative cumulative counters")
	_check(result.layout is Dictionary and result.layout.is_empty() == (status != "success"), "only success returns rooms")
	_check(result.error is String, "error detail")


func _stepping() -> void:
	var generator: Variant = _make(NODES, EDGES, _layers())
	var peer: Variant = _make(NODES, EDGES, _layers())
	var expected: Dictionary = peer.generate_layout_with_seed_injection(-1)
	_check_step(generator.step_generation(0, -1), "idle")
	for bad in [-2147483649, 0x100000000, INF, 1.25, "7"]:
		_check(not generator.begin_generation(bad) and not generator.is_generating(), "invalid initial seed")
	_check(generator.begin_generation(0xffffffff) and generator.is_generating(), "begin seeded search")
	var first: Dictionary = generator.step_generation(1, 0)
	_check_step(first, "running")
	_check(first.iterations == 1, "single iteration")
	_check(not generator.begin_generation(10), "reject reentry")
	generator.inject_seed(11)
	_check(generator.generate_layout().is_empty() and generator.generate_layout_with_seed_injection(12).is_empty(),
			"reject synchronous generation while busy")
	for pair in [[0, 0], [-1, 2], [1, -1], [0x80000000, 1], [1, 0x80000000], [0x100000001, 0], [1, 0x100000001]]:
		var rejected: Dictionary = generator.step_generation(pair[0], pair[1])
		_check_step(rejected, "invalid_budget")
		_check(generator.is_generating() and rejected.iterations == first.iterations and rejected.elapsed_ms == first.elapsed_ms,
				"rejected budgets preserve the search")

	await create_timer(0.03).timeout
	var previous := first
	for tick in 16:
		await process_frame
		var start := Time.get_ticks_msec()
		var step: Dictionary = generator.step_generation(1, 0)
		var duration := Time.get_ticks_msec() - start
		_check(step.iterations >= previous.iterations and step.iterations <= previous.iterations + 1, "budget per call")
		_check(step.elapsed_ms >= previous.elapsed_ms and step.elapsed_ms <= previous.elapsed_ms + duration + 1,
				"waiting between frames does not count")
		_check_step(step, "success" if step.done else "running")
		previous = step
		if step.done:
			break
	_check(previous.layout == expected and not generator.is_generating(), "stepping replays a synchronous layout")
	_check_step(generator.step_generation(), "idle")
	_check(generator.begin_generation(), "continue the random stream")
	var next: Dictionary = generator.step_generation(0x7fffffff, 0x7fffffff)
	_check_step(next, "success")
	_check(next.layout == peer.generate_layout() and generator.generate_layout() == peer.generate_layout(),
			"consecutive stepped and synchronous results share the same sequence")

	_check(generator.begin_generation(3), "begin cancellable search")
	var before: Dictionary = generator.step_generation(1)
	generator.cancel_generation()
	generator.cancel_generation()
	_check(not generator.is_generating(), "cancel releases the search immediately")
	var cancelled: Dictionary = generator.step_generation()
	_check_step(cancelled, "cancelled")
	_check(cancelled.iterations == before.iterations and cancelled.elapsed_ms == before.elapsed_ms, "cancel counters")
	_check_step(generator.step_generation(), "idle")
	_check(generator.begin_generation(4), "restart after cancellation")
	generator.cancel_generation()
	_check(generator.begin_generation(-1), "begin supersedes an unread cancellation")
	_check(generator.step_generation().layout == expected, "default step budgets")
	_check(generator.begin_generation(5), "cancel before first step")
	generator.cancel_generation()
	_check(generator.generate_layout_with_seed_injection(-1) == expected, "synchronous restart after cancellation")
	_check_step(generator.step_generation(), "idle")


func _stop_conditions() -> void:
	# The second cycle cannot close with horizontal doors alone.
	var square := _link(3)
	square.doors.append([Vector2i(1, 0), Vector2i(2, 0)])
	square.doors.append([Vector2i(1, 3), Vector2i(2, 3)])
	var nodes := {}
	var edges := []
	for id in 7:
		nodes[str(id)] = {"edgar_layer": int(id >= 4), "is_corridor_room": false}
	for pair in [[0, 1], [1, 2], [2, 3], [3, 0], [3, 4], [4, 5], [5, 6], [6, 3]]:
		edges.append({"from_node": str(pair[0]), "to_node": str(pair[1])})
	var generator: Variant = _make(nodes, edges, [{"square": square}, {"horizontal": _link(3)}])
	_check(generator.begin_generation(1), "begin bounded search")
	var slice: Dictionary = generator.step_generation(0x7fffffff, 1)
	if not slice.done:
		_check_step(slice, "running")
		_check(generator.is_generating(), "per-step time budget yields")
		slice = generator.step_generation(0x7fffffff, 0)
	_check_step(slice, "iteration_limit")
	_check(slice.iterations == 12001 and not generator.is_generating(), "total search limit")

	_check(generator.begin_generation(1), "restart at iteration limit")
	var boundary: Dictionary = generator.step_generation(12000, 0)
	_check_step(boundary, "running")
	_check(boundary.iterations == 12000, "inclusive slice budget")
	var excess: Dictionary = generator.step_generation(1, 0)
	_check_step(excess, "iteration_limit")
	_check(excess.iterations == 12001, "first excess perturbation ends search")

	var incompatible := _link(4)
	incompatible.doors.resize(1)
	generator = _make({"A": NODES.A, "H": NODES.A}, [EDGES[0]], [{"left_only": incompatible}])
	_check(generator.begin_generation(), "begin incompatible search")
	_check_step(generator.step_generation(), "no_solution")
	_check(not generator.is_generating(), "incompatible doors end the search")

	# Both rooms can attach separately, but a single opening cannot serve both.
	generator = _make(NODES, EDGES, [{"room": _link(4)}, {"dead_end": incompatible}])
	_check(generator.begin_generation(1), "begin single-opening corridor")
	var blocked: Dictionary = generator.step_generation(1, 0)
	_check_step(blocked, "no_solution")
	_check(blocked.iterations == 0, "reject an unusable corridor before searching")

	# Finish one greedy chain before the next overflows the coordinate range.
	nodes.clear()
	edges.clear()
	for id in 12:
		nodes[str(id)] = {"edgar_layer": int(id >= 8), "is_corridor_room": false}
		if id:
			edges.append({"from_node": str(id - 1), "to_node": str(id)})
	generator = _make(nodes, edges, [{"room": _link(3)}, {"wide": _link(1 << 30)}])
	_check(generator.begin_generation(1), "begin a search with extreme coordinates")
	var failed: Dictionary = generator.step_generation(64, 0)
	_check_step(failed, "error")
	_check(failed.iterations == 2 and not failed.error.is_empty(), "exception preserves progress")
	_check(not generator.is_generating() and generator.begin_generation(2), "failure releases the search")
	generator.cancel_generation()


func _competing_starts() -> void:
	var generator: Variant = _make(NODES, EDGES, _layers())
	var threads: Array[Thread] = []
	for i in 4:
		var thread := Thread.new()
		threads.append(thread)
		_check(thread.start(generator.begin_generation.bind(i)) == OK, "start competing worker")
	var winners := []
	for i in threads.size():
		if threads[i].wait_to_finish():
			winners.append(i)
	_check(winners.size() == 1, "exactly one worker owns the search")
	if winners.size() == 1:
		var result: Dictionary = generator.step_generation(64, 0)
		_check(result.layout == generator.generate_layout_with_seed_injection(winners[0]), "losing calls cannot reseed")
	_check(generator.begin_generation(), "begin unfinished search")
	generator.step_generation(1, 0)
	var reference: WeakRef = weakref(generator)
	generator = null
	_check(reference.get_ref() == null, "unfinished searches release their generator")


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
