#ifndef BOARD_FEATURE_OVERRIDES_H
#define BOARD_FEATURE_OVERRIDES_H

// Centralized per-board feature override flags.
// Define KRYONOS_DISABLE_* macros here for boards with tight Flash/RAM budgets
// instead of scattering -D flags across board .ini files.

#if defined(TARGET_CYD_35C)
#  ifndef KRYONOS_DISABLE_J2ME
#    define KRYONOS_DISABLE_J2ME 1
#  endif
#  ifndef KRYONOS_DISABLE_LOCAL_AI
#    define KRYONOS_DISABLE_LOCAL_AI 1
#  endif
#  ifndef KRYONOS_DISABLE_BUILTIN_SOUNDS
#    define KRYONOS_DISABLE_BUILTIN_SOUNDS 1
#  endif
#  ifndef KRYONOS_DISABLE_OTA
#    define KRYONOS_DISABLE_OTA 1
#  endif
#endif

#endif // BOARD_FEATURE_OVERRIDES_H
