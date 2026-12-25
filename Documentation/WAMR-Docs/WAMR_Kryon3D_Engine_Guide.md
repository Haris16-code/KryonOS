# WAMR Kryon3D Engine Guide

Use KryonOS's 3D framebuffer and projection pipeline from C/C++/Rust `.wasm` or `.aot` apps.

---

## API Overview (`sdk/kryon_wasm.h`)

- `int32_t kryon_begin3D(int32_t w, int32_t h)` — Allocates a 16-bit 3D framebuffer sprite.
- `void kryon_clear3D(uint32_t color)` — Clears the 3D buffer.
- `void kryon_setCamera3D(float px, float py, float pz, float tx, float ty, float tz, float fov)` — Sets camera position, look-at target, and vertical FOV.
- `void kryon_setLight3D(float dx, float dy, float dz, float ambient, float diffuse)` — Configures directional lighting.
- `void kryon_setFog3D(int32_t enable, uint32_t color, float nearZ, float farZ)` — Configures depth fog.
- `void kryon_drawLine3D(float x0, float y0, float z0, float x1, float y1, float z1, uint32_t color)`
- `void kryon_drawTriangle3D(float x0, float y0, float z0, float x1, float y1, float z1, float x2, float y2, float z2, uint32_t color)` — Wireframe 3D triangle.
- `void kryon_fillTriangle3D(float x0, float y0, float z0, float x1, float y1, float z1, float x2, float y2, float z2, uint32_t color)` — Filled 3D triangle.
- `void kryon_drawCube3D(float cx, float cy, float cz, float size, float rx, float ry, float rz, uint32_t color)` — Rotated 3D wireframe cube.
- `void kryon_drawBillboard3D(float x, float y, float z, float radius, uint32_t color)` — Perspective-scaled 3D billboard.
- `int32_t kryon_getWidth3D(void)` / `kryon_getHeight3D(void)` — Query 3D framebuffer dimensions.
- `void kryon_end3D(int32_t x, int32_t y)` — Pushes the rendered 3D framebuffer to `(x, y)` on the display.

### Advanced 3D Pipeline (Shared C++ `Kryon3DEngine`)
- **Depth Buffer & Clipping:**
  - `int32_t kryon_enableZBuffer3D(int32_t enable)` — Allocates/enables 16-bit Z-buffer in PSRAM (`clear3D()` clears it automatically).
  - `void kryon_setClipPlanes3D(float nearZ, float farZ)` — Sets view-space near/far clipping planes.
- **UV Textures:**
  - `int32_t kryon_loadTexture3D(const char* path)` — Loads PNG texture into PSRAM, returns `texId` (`>= 0`).
  - `int32_t kryon_createTexture3D(int32_t w, int32_t h, const uint16_t* rgb565)` / `void kryon_freeTexture3D(int32_t texId)`
  - `void kryon_bindTexture3D(int32_t texId, int32_t transparentKey)` — Binds texture (`-1` color key = opaque).
  - `void kryon_fillTexturedTriangle3D(x0,y0,z0,u0,v0, x1,y1,z1,u1,v1, x2,y2,z2,u2,v2)`
  - `void kryon_drawTexturedCube3D(cx,cy,cz, sx,sy,sz, rx,ry,rz, texId, faceMask)`
- **Shading & Point Lights:**
  - `void kryon_setShadingMode3D(int32_t mode)` (`0` = Flat, `1` = Gouraud).
  - `void kryon_setPointLight3D(int32_t idx, float x, float y, float z, uint32_t color, float radius, float intensity)` (`idx` `0..3`).
- **Cached Meshes & Keyframe Animation:**
  - `int32_t kryon_createMesh3D(verts, vertCount, uvs, indices, idxCount, frameCount)`
  - `void kryon_drawModel3D(meshId, x,y,z, rx,ry,rz, scale, texId, frameA, frameB, lerp)`
  - `void kryon_freeMesh3D(int32_t meshId)`
- **Skybox & Raycasting:**
  - `void kryon_drawSkybox3D(int32_t texId)` / `void kryon_drawSkyGradient3D(topCol, midCol, botCol)`
  - `float kryon_raycastAABB3D(ox,oy,oz, dx,dy,dz, minX,minY,minZ, maxX,maxY,maxZ)` — Returns hit distance (`< 0` if miss).

### 3D Vector & Matrix Math Helpers
- `float kryon_mathVec3Distance(x0, y0, z0, x1, y1, z1)`
- `float kryon_mathDot3(x0, y0, z0, x1, y1, z1)`
- `void kryon_mathCross3(x0, y0, z0, x1, y1, z1, float* outVec3)`
- `void kryon_mathMat4Identity(float* outMat16)`
- `void kryon_mathMat4Multiply(const float* a16, const float* b16, float* outMat16)`

---

## Example: Spinning 3D Triangle

```c
#include "kryon_wasm.h"

int main(void) {
    kryon_begin3D(240, 240);
    float angle = 0.0f;

    while (!kryon_shouldExit()) {
        kryon_clear3D(0x0000);
        kryon_setCamera3D(kryon_mathSin(angle) * 3.0f, 1.0f, kryon_mathCos(angle) * 3.0f,
                          0.0f, 0.0f, 0.0f, 60.0f);

        kryon_fillTriangle3D(-1.0f, -0.5f, 0.0f,
                              1.0f, -0.5f, 0.0f,
                              0.0f,  1.0f, 0.0f, 0x07FF);

        kryon_end3D(0, 0);
        angle += 0.05f;
        kryon_delay(16);
    }
    return 0;
}
```
