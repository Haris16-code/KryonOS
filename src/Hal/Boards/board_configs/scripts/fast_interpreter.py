# Compiles the JavaScript interpreter for speed: "extra_scripts = pre:src/Hal/Boards/board_configs/fast_interpreter.py"
#
# The Arduino core compiles everything for size and without jump tables. Without these, the interpreter compares its
# way through the list of byte codes for every single step of an app. The flags of the core protect code that has to
# run while the flash cannot be read. The interpreter is itself in the flash and never does.
Import("env")

SLOW = ("-Os", "-fno-jump-tables", "-fno-tree-switch-conversion")
FAST = ["-O2", "-fjump-tables", "-ftree-switch-conversion"]


def compile_for_speed(env, node):
    flags = [flag for flag in env["CCFLAGS"] if flag not in SLOW]
    return env.Object(node, CCFLAGS=flags + FAST)


env.AddBuildMiddleware(compile_for_speed, "*duktape.c")
