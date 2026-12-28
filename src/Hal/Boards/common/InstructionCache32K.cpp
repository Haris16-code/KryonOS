// Used by boards: lcdwiki-es3c28p, guition-jc8048w550c
// The part of board_configs/scripts/icache_32k.py that runs on the board
#if defined(BOARD_ICACHE_32K)

#include <Arduino.h>
#include <soc/soc_memory_layout.h>

static const uint32_t CACHE_32K = 32 * 1024;

SOC_RESERVE_MEMORY_REGION(0x40374000, 0x40378000, instruction_cache); // or the heap would give it away

extern "C" {
extern int _iram_start; // where the linker put the code that is always in memory

void __real_rom_config_instruction_cache_mode(uint32_t bytes, uint8_t ways, uint8_t lineBytes);

// The start-up code calls this with the 16 KB its libraries were built for, before anything else uses the cache.
void IRAM_ATTR __wrap_rom_config_instruction_cache_mode(uint32_t bytes, uint8_t ways, uint8_t lineBytes) {
    if ((uint32_t)&_iram_start >= 0x40378000) bytes = CACHE_32K;
    __real_rom_config_instruction_cache_mode(bytes, ways, lineBytes);
}
}

#endif // BOARD_ICACHE_32K
