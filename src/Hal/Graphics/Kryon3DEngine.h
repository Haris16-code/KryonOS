#ifndef KRYON_3D_ENGINE_H
#define KRYON_3D_ENGINE_H

#include <Arduino.h>
#include <TFT_eSPI.h>
#include <stdint.h>

namespace Kryon3D {

struct Texture3D {
    bool used;
    int width;
    int height;
    uint16_t* pixels; // PSRAM RGB565
};

struct Mesh3D {
    bool used;
    int vertCount;
    int idxCount;
    int frameCount;
    float* verts;      // frameCount * vertCount * 3 (x,y,z)
    float* uvs;        // vertCount * 2 (u,v) or nullptr
    uint16_t* indices; // idxCount (triangles: 3 indices per tri)
};

struct PointLight3D {
    bool enabled;
    float x, y, z;
    uint16_t color;
    float radius;
    float intensity;
};

class Kryon3DEngine {
public:
    static Kryon3DEngine& getInstance(); // created when an app uses it
    static bool isUsed() { return s_instance != nullptr; }
    static void release();               // after the app, with its textures and meshes

    void setTarget(TFT_eSprite* sprite, int width, int height);
    void releaseTarget();

    // Depth buffer & clipping
    bool enableZBuffer(bool enable);
    void clearZBuffer();
    bool isZBufferEnabled() const { return m_zbufEnabled && m_zbuf != nullptr; }
    void setClipPlanes(float nearZ, float farZ);

    // Camera, Lighting & Fog
    void setCamera(float px, float py, float pz, float tx, float ty, float tz, float fov);
    void setLight(float dx, float dy, float dz, float ambient, float diffuse);
    void setFog(bool enable, uint16_t color, float nearZ, float farZ);
    void setShadingMode(int mode) { m_shadingMode = mode ? 1 : 0; }
    void setPointLight(int idx, float x, float y, float z, uint16_t color, float radius, float intensity);

    // Textures
    int  loadTexture(const char* path);
    int  createTexture(int w, int h, const uint16_t* rgb565);
    void freeTexture(int texId);
    void bindTexture(int texId, int32_t transparentKey = -1);

    // 3D Primitives
    void drawLine3D(float x0, float y0, float z0, float x1, float y1, float z1, uint16_t color);
    void drawTriangle3D(float x0, float y0, float z0, float x1, float y1, float z1, float x2, float y2, float z2, uint16_t color);
    void fillTriangle3D(float x0, float y0, float z0, float x1, float y1, float z1, float x2, float y2, float z2, uint16_t color);
    void fillTexturedTriangle3D(float x0, float y0, float z0, float u0, float v0,
                                float x1, float y1, float z1, float u1, float v1,
                                float x2, float y2, float z2, float u2, float v2);
    void drawCube3D(float cx, float cy, float cz, float sx, float sy, float sz,
                    float rx, float ry, float rz, uint16_t color, uint8_t faceMask = 0x3F);
    void drawTexturedCube3D(float cx, float cy, float cz, float sx, float sy, float sz,
                            float rx, float ry, float rz, int texId, uint8_t faceMask = 0x3F);
    void drawBillboard3D(float x, float y, float z, float radius, uint16_t color);

    // Cached Meshes & Keyframe Animation
    int  createMesh(const float* verts, int vertCount, const float* uvs,
                    const uint16_t* indices, int idxCount, int frameCount = 1);
    void drawModel(int meshId, float x, float y, float z, float rx, float ry, float rz,
                   float scale, int texId = -1, int frameA = 0, int frameB = 0, float lerp = 0.0f);
    void freeMesh(int meshId);

    // Skybox & Raycasting
    void drawSkyGradient(uint16_t topCol, uint16_t midCol, uint16_t botCol);
    void drawSkybox(int texId);
    float raycastAABB(float ox, float oy, float oz, float dx, float dy, float dz,
                      float minX, float minY, float minZ, float maxX, float maxY, float maxZ);

    int getWidth() const { return m_w; }
    int getHeight() const { return m_h; }

private:
    static Kryon3DEngine* s_instance;
    Kryon3DEngine();
    ~Kryon3DEngine();

    struct ViewVert {
        float vx, vy, vz;
        float u, v;
        float shade;
    };

    void updateCameraBasis();
    void worldToView(float wx, float wy, float wz, float& vx, float& vy, float& vz) const;
    bool projectView(float vx, float vy, float vz, float& sx, float& sy) const;
    int  clipTriNear(const ViewVert in[3], ViewVert out[4]) const;
    void rasterizeTri(const ViewVert& v0, const ViewVert& v1, const ViewVert& v2,
                      uint16_t flatColor, const Texture3D* tex, int32_t transKey);
    float computeShade(float wx, float wy, float wz, float nx, float ny, float nz) const;
    uint16_t shadeAndFogColor(uint16_t col, float shade, float depth) const;

    TFT_eSprite* m_sprite;
    uint16_t*    m_fb;
    int          m_w, m_h;
    uint16_t*    m_zbuf;
    bool         m_zbufEnabled;

    float m_camX, m_camY, m_camZ;
    float m_tgtX, m_tgtY, m_tgtZ;
    float m_fov;
    float m_nearZ, m_farZ;
    float m_fx, m_fy, m_fz;
    float m_rx, m_ry, m_rz;
    float m_ux, m_uy, m_uz;
    float m_fovScale;

    float m_lDirX, m_lDirY, m_lDirZ;
    float m_lAmb, m_lDiff;
    int   m_shadingMode;
    PointLight3D m_pointLights[4];

    bool     m_fogEnabled;
    uint16_t m_fogCol;
    float    m_fogNear, m_fogFar;

    static const int MAX_TEXTURES = 32;
    static const int MAX_MESHES   = 24;
    Texture3D m_textures[MAX_TEXTURES];
    Mesh3D    m_meshes[MAX_MESHES];
    int       m_boundTexId;
    int32_t   m_transKey;
};

} // namespace Kryon3D

#endif // KRYON_3D_ENGINE_H
