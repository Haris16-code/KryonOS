#ifndef SD_CARD_H
#define SD_CARD_H

// SD_CARD is the object for the files on the SD card. The card of most boards is on an SPI bus, that of boards
// built with BOARD_SD_MMC on the SDMMC bus. Both objects have the same functions for files and sizes.
#include <SD.h>

#if defined(BOARD_SD_MMC)
#include <SD_MMC.h>
#define SD_CARD SD_MMC
#else
#define SD_CARD SD
#endif

#endif // SD_CARD_H
