#ifndef L2D_LOADER_3D_H
#define L2D_LOADER_3D_H

#include <stdint.h>

#define L2D_MAX_SPAWNS 48

typedef struct {
    float x, y, z;
} L2dVec3;

typedef struct {
    char     worldModel[64];
    char     worldTex[64];
    char     skyTex[64];
    float    worldScale;
    L2dVec3  start;
    L2dVec3  finish;
    L2dVec3  spawns[L2D_MAX_SPAWNS];
    int32_t  spawnCount;
    int32_t  enemyCount;
    int32_t  frequencyMs;
} L2dLevel;

typedef struct {
    int32_t pricePistol;
    int32_t priceDualPistol;
    int32_t priceShotgun;
    int32_t priceM16;
    int32_t priceUzi;
    int32_t priceMedkit;
    int32_t lifeZombie;
    int32_t lifeBigZombie;
} L2dSettings;

int32_t l2d_load_3d_mesh(const char *path, float scale, int32_t flipY);
int32_t l2d_load_level(int32_t levelNum, L2dLevel *out);
void    l2d_load_settings(L2dSettings *out);

#endif
