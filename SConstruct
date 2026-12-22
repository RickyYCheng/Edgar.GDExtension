#!/usr/bin/env python
# SPDX-License-Identifier: MIT

# The solver uses exceptions for invalid geometry. The Godot adapter catches
# them before returning to the engine.
ARGUMENTS["disable_exceptions"] = "no"
ARGUMENTS.setdefault("build_profile", File("build_profile.json").abspath)
env = SConscript("godot-cpp/SConstruct")
env.Append(CPPPATH=["third_party/edgar/include"])

core = Glob("third_party/edgar/src/core/*.cpp")
bindings = Glob("src/*.cpp")
platform = env["platform"]
config = "release" if env["target"] == "template_release" else "debug"
arch = "" if platform == "macos" else "." + env["arch"]
prefix = "" if platform == "windows" else "lib"
name = "game/edgar.godot.gdextension/bin/{}edgar.{}.{}{}".format(prefix, platform, config, arch)
env["SHLIBPREFIX"] = ""
if platform == "macos":
    env["SHLIBSUFFIX"] = ".dylib"

extension = env.SharedLibrary(name + env["SHLIBSUFFIX"], bindings + core)
Default(extension)

# A native test for the limit-room geometry, independent of the engine.
parts = env.SharedObject(["third_party/edgar/src/core/geometry.cpp",
                          "third_party/edgar/src/core/partitioning.cpp"])
geometry = env.Program("bin/geometry", ["tests/geometry.cpp"] + parts, LIBS=[])
Alias("geometry", geometry)
