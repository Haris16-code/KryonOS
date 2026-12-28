# Gives an ESP32-S3 its full instruction cache of 32 KB: "extra_scripts = pre:src/Hal/Boards/board_configs/icache_32k.py"
#
# The Arduino core's libraries are built for 16 KB, less than the main loop of the JavaScript interpreter alone. The
# other 16 KB are ordinary memory then, with code of the system in it. For the larger cache that code has to start
# 16 KB later, so the core's memory map is changed for this build. InstructionCache32K.cpp does the rest.
Import("env")
import os
import sys

CORE = env.PioPlatform().get_package_dir("framework-arduinoespressif32")
if not CORE:
    env.PioPlatform().install_package("framework-arduinoespressif32")
    CORE = env.PioPlatform().get_package_dir("framework-arduinoespressif32")
if not CORE:
    sys.exit("icache_32k.py: framework-arduinoespressif32 package directory not found.")
ORIGIN = "org = (0x40370000 + 0x4000), len = "
LENGTH = "+ 0x8000 - 0x4000)"

with open(os.path.join(CORE, "tools", "sdk", "esp32s3", "ld", "memory.ld")) as file:
    memory_map = file.read()
if memory_map.count(ORIGIN) != 1 or memory_map.count(LENGTH) != 1:
    sys.exit("icache_32k.py does not know the memory map of this Arduino core. Remove it from the board's extra_scripts.")
memory_map = memory_map.replace(ORIGIN, ORIGIN.replace("0x4000", "0x8000")).replace(LENGTH, "+ 0x8000 - 0x8000)")

folder = os.path.join(env.subst("$BUILD_DIR"), "memory_map")
os.makedirs(folder, exist_ok=True)
with open(os.path.join(folder, "memory.ld"), "w") as file:
    file.write(memory_map)

env.Prepend(LIBPATH=[folder])  # the linker takes the first memory.ld it finds
env.Append(
    CPPDEFINES=["BOARD_ICACHE_32K"],
    LINKFLAGS=["-Wl,--wrap=rom_config_instruction_cache_mode"],
)
