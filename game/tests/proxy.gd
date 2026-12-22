# SPDX-FileCopyrightText: 2026 RickyYCheng
# SPDX-License-Identifier: MIT

extends RefCounted

static var requests: Array[String] = []


static func get_lnk(name: String) -> Dictionary:
	requests.append(name)
	return {
		"boundary": PackedVector2Array([Vector2.ZERO, Vector2(3, 0), Vector2(3, 3), Vector2(0, 3)]),
		"doors": [[Vector2(0, 1), Vector2(0, 2)], [Vector2(3, 1), Vector2(3, 2)]],
	}
