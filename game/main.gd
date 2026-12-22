# SPDX-FileCopyrightText: 2026 RickyYCheng
# SPDX-License-Identifier: MIT

extends Node


func _ready() -> void:
	var nodes := {
		"Entry": {"edgar_layer": 0, "is_corridor_room": false},
		"Hall": {"edgar_layer": 1, "is_corridor_room": true},
		"Vault": {"edgar_layer": 0, "is_corridor_room": false},
	}
	var edges := [
		{"from_node": "Entry", "to_node": "Hall"},
		{"from_node": "Hall", "to_node": "Vault"},
	]
	var layers := [{"library": _room(6), "forge": _room(4)}, {"passage": _room(2)}]
	var generator: Variant = ClassDB.class_call_static(&"EdgarNativeGenerator", &"cons", nodes, edges, layers)
	if generator == null:
		push_error("Invalid graph or unavailable GDExtension.")
		get_tree().quit(1)
		return
	var layout: Dictionary = generator.generate_layout_with_seed_injection(7)
	if layout.is_empty():
		push_error("Could not place all rooms.")
		get_tree().quit(1)
		return
	for room in layout.rooms:
		print("%s uses %s at %s with %d doors" % [room.room, room.template, room.position, room.doors.size()])
	get_tree().quit()


func _room(width: int) -> Dictionary:
	return {
		"boundary": [Vector2i.ZERO, Vector2i(width, 0), Vector2i(width, 3), Vector2i(0, 3)],
		"doors": [[Vector2i(0, 1), Vector2i(0, 2)], [Vector2i(width, 1), Vector2i(width, 2)]],
	}
