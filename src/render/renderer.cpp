#include <functional>
#include "stardraft/renderer.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <chrono>
#include <future>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>
#include <map>
#include <tuple>
#include <unordered_map>
#include <vector>

#include "stardraft/game_data.h"
#include "stardraft/sprites.h"
#include "stardraft/terrain.h"
#include "stardraft/tileset.h"

#define STB_EASY_FONT_IMPLEMENTATION
#include <stb_easy_font.h>

// The shaders in each format: DXIL (Direct3D 12, made by the build on Windows), SPIR-V (Vulkan) and MSL (Metal), the
// last two from shaders/gen (tools/gen_shaders.py).
#ifdef STARDRAFT_SHADERS_DXIL
#include "shaders/downsample_ps.h"
#include "shaders/downsample_vs.h"
#include "shaders/palette_ps.h"
#include "shaders/palette_vs.h"
#include "shaders/recolor_ps.h"
#include "shaders/recolor_vs.h"
#include "shaders/solid_ps.h"
#include "shaders/solid_vs.h"
#include "shaders/sprite_ps.h"
#include "shaders/sprite_vs.h"
#include "shaders/terrain_ps.h"
#include "shaders/terrain_vs.h"
#endif
#include "gen/downsample_ps_msl.h"
#include "gen/downsample_ps_spirv.h"
#include "gen/downsample_vs_msl.h"
#include "gen/downsample_vs_spirv.h"
#include "gen/palette_ps_msl.h"
#include "gen/palette_ps_spirv.h"
#include "gen/palette_vs_msl.h"
#include "gen/palette_vs_spirv.h"
#include "gen/solid_ps_msl.h"
#include "gen/solid_ps_spirv.h"
#include "gen/solid_vs_msl.h"
#include "gen/solid_vs_spirv.h"
#include "gen/sprite_ps_msl.h"
#include "gen/sprite_ps_spirv.h"
#include "gen/sprite_vs_msl.h"
#include "gen/sprite_vs_spirv.h"
#include "gen/terrain_ps_msl.h"
#include "gen/terrain_ps_spirv.h"
#include "gen/terrain_vs_msl.h"
#include "gen/terrain_vs_spirv.h"

namespace stardraft::render {

int textWidth(const std::string& text) { return stb_easy_font_width(const_cast<char*>(text.c_str())); }

namespace {

struct ShaderCode {
    const unsigned char *dxil = nullptr, *spirv = nullptr, *msl = nullptr;
    size_t dxilSize = 0, spirvSize = 0, mslSize = 0;
};
#ifdef STARDRAFT_SHADERS_DXIL
#define STARDRAFT_DXIL(n) g_##n, g_##n##_spirv, g_##n##_msl, sizeof g_##n
#else
#define STARDRAFT_DXIL(n) nullptr, g_##n##_spirv, g_##n##_msl, 0
#endif
#define STARDRAFT_SHADER(n) ShaderCode{STARDRAFT_DXIL(n), g_##n##_spirv_size, g_##n##_msl_size}

using Clock = std::chrono::steady_clock;
double msSince(Clock::time_point t) { return std::chrono::duration<double, std::milli>(Clock::now() - t).count(); }

// Uniform blocks (16-byte aligned like the HLSL cbuffers).
struct TerrainUniforms {
    float camera[2], zoom, maxLod;
    float viewport[2], mapTiles[2];
    float atlasSize[2], tileTexels, atlasCols;
    float effect, fade, bend[2];
    float layers[4];
    float largeOffset[2], smallOffset[2];
    float largeSize, smallSize, glint, phase;
    float maskSize[2], maskTexels, maskCols;
};
static_assert(sizeof(TerrainUniforms) == 128);

// Moving water and lava in HD art (docs/dev/notes/moving-water.md says which values are read, measured and estimated).
// The game bends its screen by a part of the screen's size; here it is map pixels, so that the zoom changes nothing.
namespace liquid {
// Measured in the game at 2560 x 1440 and 60 pictures a second (docs/dev/notes/moving-water.md); its shaders have the rest.
constexpr float kScreenW = 2560 / 3.0f, kScreenH = 480;  // the map pixels that the game's screen shows (16:9)
constexpr float kBendX = 0.019f * kScreenW, kBendY = 0.029f * kScreenH;
constexpr float kLargeSize = 160, kSmallSize = 32;     // map pixels that one picture of the ripples covers
constexpr double kFramesPerSecond = 10;                // of the ripples' pictures
constexpr double kClock = 0.96;                        // the shaders' time in one second (16 ms for each 1/60 s)
constexpr float kGlint = 0.08f;                        // the mean of the game's light, which is stronger in the middle of its screen
constexpr float kNoiseSize = 64;                       // lava: map pixels that the noise covers
constexpr float kHeatX = 1.9f / 3, kHeatY = 0.5f / 3;  // (1.9 and 0.5 pixels of that screen)
}  // namespace liquid
struct SpriteUniforms {
    float camera[2], zoom, firstInstance;
    float viewport[2], pad[2];
};
struct SolidUniforms {
    float viewport[2], firstRect, pad;
};
struct GpuInstance {
    float pos[2], size[2], uv[4], color[4], depth, flags, level, pad;
    float warpUv[4], warpLim[4];  // the warp texture (draw function 12): its uv at the quad's corners, its frame's uv
};
static_assert(sizeof(GpuInstance) == 96, "sprite.hlsl reads instances 96 bytes apart");
struct SpriteFragUniforms {
    float targetSize[2], zoom, sdArt;
};
struct GpuRect {
    float rect[4], color[4], line[4];  // line[0]: thickness, 0 for a rectangle
};

// Player colours (StarCraft defaults, players 1-12; an owner past them has the last's); setPlayerColors gives a map's
// own.
constexpr int kPlayerColors = 12;
float kPlayerRgb[kPlayerColors][3] = {{0.957f, 0.016f, 0.016f}, {0.047f, 0.282f, 0.8f},   {0.173f, 0.706f, 0.58f},
                                 {0.533f, 0.251f, 0.612f}, {0.973f, 0.549f, 0.078f}, {0.439f, 0.188f, 0.078f},
                                 {0.8f, 0.878f, 0.816f},   {0.988f, 0.988f, 0.22f},  {0.031f, 0.502f, 0.031f},
                                 {0.988f, 0.988f, 0.486f}, {0.925f, 0.769f, 0.69f},  {0.251f, 0.408f, 0.831f}};

struct ImageTex {
    bool loaded = false, failed = false;
    bool queued = false;  // (its HD art is with the renderer's worker)
    bool team = false;  // (SD: it has player color pixels)
    SDL_GPUTexture* diffuse = nullptr;
    SDL_GPUTexture* mask = nullptr;
    float texW = 0, texH = 0;      // texels
    float boxW = 0, boxH = 0;      // frame box, map pixels
    float worldPerTexel = 1;       // map pixels per texel
    struct Frame {
        float u0, v0, u1, v1;      // texels
        float x, y, w, h;          // inside the box, map pixels
        int page = -1;             // (SD: its atlas page; -1 not there yet)
        bool team = false;         // (SD: it has player color pixels)
    };
    std::vector<Frame> frames;
    // SD: each frame goes to the shared atlas pages when a scene first draws it (atlasFrame), not the whole GRP at
    // once (Cosmonarchy's images have hundreds of frames: a map with all its units had 393 million pixels of them).
    bool sd = false;
    int row = -1;  // (sd) the color row of its player color pixels' own shades; -1 the grey ramp, tinted
    int glow = -1;  // (sd) the glow its pixels bake in (SpriteDraw::glowLook); -1 the image's own (UnitSprites::glowColor)
};

// An SD atlas page: frames on shelves, each with a clear pixel around it.
struct AtlasPage {
    SDL_GPUTexture* diffuse = nullptr;
    SDL_GPUTexture* mask = nullptr;  // R8: 255 where the player color tints
    uint32_t x = 0, y = 0, shelf = 0;
};
constexpr uint32_t kAtlasPage = 4096;
constexpr size_t kAtlasPages = 12;  // (12 pages: 960 MB; past it all frames go and come again as they are drawn)

uint32_t mipCount(uint32_t w, uint32_t h) {
    uint32_t n = 1;
    while ((w | h) >> n) ++n;
    return n;
}

}  // namespace

struct Renderer::Impl {
    SDL_Window* window = nullptr;
    SDL_GPUDevice* device = nullptr;
    std::string skipped;           // setSkippedDrivers
    std::string knownCards, cards; // setKnownD3d12Cards, d3d12Cards
    const char* tried = "";        // driverTried
    std::string preferred;         // setPreferredDriver
    void (*tryHook)(const char*) = nullptr;  // setTryHook
    SDL_GPUTextureFormat colorFormat = SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM;
    bool pipelinesReady = false;  // made for colorFormat
    SDL_GPUTexture* offscreen = nullptr;
    int offscreenW = 0, offscreenH = 0;
    SDL_GPUTexture* depth = nullptr;
    uint32_t depthW = 0, depthH = 0;
    // The picture before the sprites that bend what is under them (cloaks, the EMP shockwave): made only for a scene
    // that has such sprites; those sprites then read it.
    SDL_GPUTexture* backdrop = nullptr;
    uint32_t backdropW = 0, backdropH = 0;
    SDL_GPUTextureFormat backdropFormat = SDL_GPU_TEXTUREFORMAT_INVALID;

    SDL_GPUGraphicsPipeline* terrainPipe = nullptr;
    SDL_GPUGraphicsPipeline* terrainBlendPipe = nullptr;  // the terrain at a constant alpha (setTerrainOverlay)
    SDL_GPUGraphicsPipeline* spritePipe = nullptr;
    SDL_GPUGraphicsPipeline* glowPipe = nullptr;  // sprites added onto what is drawn (glows)
    SDL_GPUGraphicsPipeline* solidPipe = nullptr;
    SDL_GPUGraphicsPipeline* lightPipe = nullptr;  // solidPipe times what is there (setLight)
    float light[3] = {1, 1, 1};
    SDL_GPUGraphicsPipeline* downPipe = nullptr;  // RGBA8 target, no depth
    SDL_GPUGraphicsPipeline* palettePipe = nullptr;  // the SD atlas from its palette indices (cycleSdAtlas)
    SDL_GPUGraphicsPipeline* gradePipe = nullptr;  // setColorGrade (Direct3D 12 only): the target's format, no depth
    SDL_GPUTexture* gradeSource = nullptr;         // (a copy of the target that the pass reads)
    uint32_t gradeW = 0, gradeH = 0;
    struct GradeUniforms {
        float rgbGamma[16][4];
        float sat[16];
        float count, pad[3];
    } grade{};
    SDL_GPUSampler* pointClamp = nullptr;
    SDL_GPUSampler* linearClamp = nullptr;
    SDL_GPUSampler* linearMip = nullptr;
    SDL_GPUSampler* linearRepeat = nullptr;  // the ripples' pictures
    SDL_GPUTexture* blackTex = nullptr;

    // Terrain
    SDL_GPUTexture* tileIndex = nullptr;
    // The terrain over the terrain (setTerrainOverlay): its megatiles on the tile index's grid, its texture, its rects.
    std::vector<uint16_t> overlayMegas;
    std::vector<Renderer::TerrainOverlayRect> overlayRects;
    SDL_GPUTexture* overlayIndex = nullptr;
    uint16_t overlayW = 0, overlayH = 0;  // (the grid the megatiles are of)
    uint16_t overlayIndexW = 0, overlayIndexH = 0;  // (the texture's size)
    bool overlayDirty = false;
    SDL_GPUTransferBuffer* overlayUpload = nullptr;
    uint32_t overlayUploadCap = 0;
    uint16_t mapW = 0, mapH = 0;  // the tile index's grid (the map, or a larger grid: updateTerrainExtended)
    int originX = 0, originY = 0;  // ... the map's tile (0, 0) in it
    uint16_t realW = 0, realH = 0;  // ... the map's own size (the previews' indices, the sprites' depth)
    uint16_t tileIndexW = 0, tileIndexH = 0;  // size the tile index texture was created at
    SDL_GPUTexture* hdAtlas = nullptr;
    SDL_GPUTexture* hdDown = nullptr;  // HD atlas box-filtered to 32 px tiles, mipmapped
    float hdDownW = 0, hdDownH = 0;
    float hdAtlasW = 0, hdAtlasH = 0, hdTile = 0, hdCols = 1;
    SDL_GPUTexture* sdAtlas = nullptr;
    float sdAtlasW = 0, sdAtlasH = 0, sdCols = 1;
    // Moving water and lava. SD: the palette's colors go round (stardraft/tileset.h, paletteCycles): the atlas is drawn
    // again from its palette indices at each step. sdIndices: made at the first step.
    SDL_GPUTexture* sdIndices = nullptr;
    uint64_t sdStep = 0;            // the step that the SD atlas shows
    std::vector<uint8_t> sdMoves;   // each megatile: it has a color that goes round
    std::vector<uint8_t> sdIndexPixels() const;
    void cycleSdAtlas(SDL_GPUCommandBuffer* cmd, uint64_t step);
    // HD: the terrain shader bends what a liquid shows. Its files are read on a worker when a frame first moves.
    TerrainEffect liquid;           // (its pictures go when they are on the GPU; maskOf stays)
    enum class LiquidState { None, Reading, Ready } liquidState = LiquidState::None;
    std::future<std::shared_ptr<TerrainEffect>> liquidReading;
    SDL_GPUTexture *maskIndex = nullptr, *maskAtlas = nullptr, *ripplesLarge = nullptr, *ripplesSmall = nullptr;
    float maskW = 0, maskH = 0, maskCols = 1;
    int largeFrames = 1, smallFrames = 1;
    SDL_GPUTexture *noIndex = nullptr, *noRipples = nullptr;  // (bound when nothing moves: never read)
    void takeLiquid(bool wanted, bool wait);
    void freeLiquid();
    bool finishLiquid(TerrainEffect& e);
    SDL_GPUTexture* uploadLayers(SDL_GPUTextureFormat format, int size, const std::vector<Bytes>& layers);
    bool movesInView(const Camera& cam, uint32_t w, uint32_t h) const;
    std::vector<uint16_t> pendingTerrain;  // what the tile index shows: baseTerrain with the preview's cells
    bool terrainDirty = false;  // the tile index needs pendingTerrain: all of it (terrainAll), else terrainBox's tiles
    bool terrainAll = true;
    int terrainBox[4] = {};  // (left, top, right, bottom: tiles, right and bottom past the box)
    std::vector<uint16_t> baseTerrain;                      // megatile per map tile, from updateTerrain
    std::vector<std::pair<int, uint16_t>> terrainPreview;  // (tile, megatile) shown instead
    std::vector<std::pair<int, uint16_t>> previewNext;     // (setTerrainPreview's: its memory kept)
    void applyTerrainPreview();
    void terrainCellChanged(int i) {
        const int x = mapW ? i % mapW : 0, y = mapW ? i / mapW : 0;
        if (!terrainDirty) terrainDirty = true, terrainAll = false, terrainBox[0] = x, terrainBox[1] = y, terrainBox[2] = x + 1, terrainBox[3] = y + 1;
        else if (!terrainAll)
            terrainBox[0] = std::min(terrainBox[0], x), terrainBox[1] = std::min(terrainBox[1], y), terrainBox[2] = std::max(terrainBox[2], x + 1),
            terrainBox[3] = std::max(terrainBox[3], y + 1);
    }

    // Sources
    const GameData* data = nullptr;
    UnitSprites* unitSprites = nullptr;
    const Tileset* tileset = nullptr;
    uint16_t era = 0xFFFF, loadedEra = 0xFFFF;
    // (the tileset the atlases were made from: another one of the same era, as a mod's, or one loaded again, makes them
    // again; its address and size, since the editor loads a new tileset into the same object)
    const Tileset* loadedTileset = nullptr;
    size_t loadedTilesetSize = 0;
    GraphicsQuality quality = GraphicsQuality::HD2, loadedQuality = GraphicsQuality::SD;
    bool carbot = false, loadedCarbot = false;
    bool tilesetDirty = true;

    // The images by id: images.dat's, and UnitSprites::extraImage's (from kExtraImages). (A deque: an image's place
    // stays when more come, as draw keeps pointers to them while it asks for others.)
    std::deque<ImageTex> images, extraImages;
    ImageTex& imageSlot(int id) {
        std::deque<ImageTex>& list = id >= UnitSprites::kExtraImages ? extraImages : images;
        const size_t at = size_t(id >= UnitSprites::kExtraImages ? id - UnitSprites::kExtraImages : id);
        if (at >= list.size()) list.resize(at + 1);
        return list[at];
    }
    int imagesResident = 0;  // (the images with a texture or SD frames: Stats)
    // The HD images are read and decoded on a worker (a big one, the creep edges, took 58 ms of a map's first frame):
    // the frame asks for an image, it comes in a later frame (uploaded at the frame's start, takeImages). The images'
    // generation: a change of the art (freeImages) drops what the worker made before it.
    struct ImageJob {
        int id = 0;
        uint64_t generation = 0;
        const GameData* data = nullptr;  // (the job's own: the renderer's may change while it runs)
        GraphicsQuality quality = GraphicsQuality::HD2;
        bool carbot = false;
        std::string extraPath;  // (UnitSprites::extraImage: its GRP's path; its SD frames copied)
        Grp extraSd;
    };
    struct ImageMade {
        int id = 0;
        uint64_t generation = 0;
        bool hd = false;
        AnimImage art;
    };
    std::thread imageWorker;
    std::mutex imageJobsLock;
    std::condition_variable imageJobsReady;
    std::deque<ImageJob> imageJobs;
    std::vector<ImageMade> imagesMade;
    bool imageWorkerStop = false;
    uint64_t imageGeneration = 1;
    bool imagesOffThread() const { return loadBudgetMs < 1e6 && artQuality() != GraphicsQuality::SD && data; }
    void queueImage(int id, ImageTex& t);
    void takeImages(Clock::time_point frameStart);
    void finishImage(ImageTex& t, bool hd, AnimImage& a, int id, int row);
    void stopImageWorker() {
        {
            std::lock_guard<std::mutex> lock(imageJobsLock);
            imageWorkerStop = true, imageJobs.clear();
        }
        imageJobsReady.notify_all();
        if (imageWorker.joinable()) imageWorker.join();
        imageWorkerStop = false, imagesMade.clear();
    }
    ~Impl() { stopImageWorker(); }
    // (setExactTeamColors: an image in a color row's shades; the key: the image's id << 16 | the row)
    std::unordered_map<uint64_t, ImageTex> teamImages;
    std::unordered_map<uint64_t, ImageTex> glowImages;  // (SD: an image with another glow than its own, SpriteDraw::glowLook)
    // The frame's lists, kept from frame to frame (their memory too).
    struct Raw {
        SDL_GPUTexture* diffuse;
        SDL_GPUTexture* mask;
        SDL_GPUTexture* warp;  // the Warp Texture image (draw function 12), bound in the team mask's place
        int order;  // 0 the terrain's (creep edges), 1 the others, 2 glows, 3 those that bend what is under them
        GpuInstance in;
    };
    struct Batch { SDL_GPUTexture* diffuse; SDL_GPUTexture* mask; SDL_GPUTexture* warp; uint32_t first, count; int order; };
    std::vector<Raw> raw;
    std::vector<uint32_t> rawOrder;  // (raw's indexes by batch)
    std::vector<Batch> batches;
    std::vector<GpuRect> rects, underRects;
    uint16_t exactTeam = 0;  // (a bit per owner)
    // setColorMap: the change of the SD art's colors, and its key; colorDirty: the art's colors again (recolorArt). The
    // sprites' frames keep each pixel's color as an id into srcColors (a few hundred: the palette's, the glows'), so a
    // change only looks up outColors again and uploads the pixels; the tiles are drawn again from their palette indices.
    std::function<void(uint8_t&, uint8_t&, uint8_t&)> colorMap;
    uint64_t colorKey = 0;
    bool colorDirty = false;
    std::vector<Rgb> srcColors, outColors;
    std::unordered_map<uint32_t, uint16_t> srcIds;
    static constexpr uint16_t kNoColor = 0xFFFF;  // (a transparent pixel)
    uint16_t colorId(const Rgb& c) {
        const uint32_t k = uint32_t(c.r) | uint32_t(c.g) << 8 | uint32_t(c.b) << 16;
        auto it = srcIds.find(k);
        if (it != srcIds.end()) return it->second;
        if (srcColors.size() >= kNoColor) return 0;  // (never: SD art has a few hundred colors)
        Rgb m = c;
        if (colorMap) colorMap(m.r, m.g, m.b);
        srcColors.push_back(c), outColors.push_back(m);
        return srcIds.emplace(k, uint16_t(srcColors.size() - 1)).first->second;
    }
    void putColor(uint8_t* d, uint16_t id) const {
        if (id == kNoColor) return void(d[0] = d[1] = d[2] = d[3] = 0);
        const Rgb& c = outColors[id];
        d[0] = c.r, d[1] = c.g, d[2] = c.b, d[3] = 255;
    }
    void recolorArt();
    std::vector<AtlasPage> pages;
    bool pagesFull = false;  // (the next frame starts them again)
    struct PageUpload {
        int page;
        uint32_t x, y, w, h;
        std::vector<uint8_t> rgba, mask;
        std::vector<uint16_t> ids;  // (its pixels' colors: colorId)
    };
    std::vector<std::vector<PageUpload>> placed;  // each page's frames (their ids and masks, no rgba): recolorArt uploads them again
    std::vector<PageUpload> pageUploads;  // (sent in the frame's own copy pass)
    double loadBudgetMs = 30;
    double frameBudgetMs = 30;  // (this frame's: a map's first frame has less, its terrain shows at once)

    // Dynamic buffers
    SDL_GPUBuffer* instanceBuf = nullptr;
    uint32_t instanceCap = 0;
    SDL_GPUBuffer* rectBuf = nullptr;
    uint32_t rectCap = 0;
    SDL_GPUBuffer* underBuf = nullptr;  // (Scene::underRects)
    uint32_t underCap = 0;
    SDL_GPUTransferBuffer* uploadBuf = nullptr;
    uint32_t uploadCap = 0;

    Stats stats;
    std::string error;

    bool createDevice(std::string& err);
    SDL_GPUShaderFormat shaderFormat = SDL_GPU_SHADERFORMAT_INVALID;  // the one the device takes
    bool bcTextures = true;  // HD and HD2 art (BC1, BC3); without them all art is SD
    GraphicsQuality artQuality() const { return bcTextures ? quality : GraphicsQuality::SD; }
    SDL_GPUShader* shader(const ShaderCode& code, SDL_GPUShaderStage stage, const char* entry, uint32_t samplers,
                          uint32_t storageBuffers, uint32_t uniforms);
    bool createPipelines(std::string& err);
    // (`layers`: above 0, an array of that many pictures)
    SDL_GPUTexture* createTexture(SDL_GPUTextureFormat fmt, uint32_t w, uint32_t h, uint32_t levels, SDL_GPUTextureUsageFlags usage, uint32_t layers = 0);
    // Upload `bytes` into mip 0 of `tex` via a temporary transfer buffer in its own command buffer.
    bool uploadTexture(SDL_GPUTexture* tex, uint32_t w, uint32_t h, const void* bytes, size_t size, bool genMips);
    void reloadTileset();
    void buildSdAtlas();
    void uploadSdAtlas();
    bool buildHdAtlas();
    // The HD megatiles are read on a worker (76 ms for a 256 x 256 map's tileset, in its first frame before): the SD
    // atlas draws until they are there; then the HD atlas is made from them (finishHdAtlas, at the start of a frame).
    std::future<std::shared_ptr<const HdTiles>> hdReading;
    std::string hdReadError;
    bool finishHdAtlas(const HdTiles& tiles);
    void takeHdTiles(bool wait);
    void ensureDepth(uint32_t w, uint32_t h);
    bool ensureBackdrop(uint32_t w, uint32_t h);
    bool ensureBuffer(SDL_GPUBuffer*& buf, uint32_t& cap, uint32_t bytes);
    bool ensureUpload(uint32_t bytes);
    ImageTex* image(int id, Clock::time_point frameStart, bool& pending);
    void loadImage(int id, ImageTex& t, int row = -1);
    void freeImages();
    bool atlasFrame(ImageTex& t, int id, size_t frame);
    void freePages();
    void sendPageUploads(SDL_GPUCommandBuffer* cmd);
    bool draw(SDL_GPUCommandBuffer* cmd, SDL_GPUTexture* target, uint32_t w, uint32_t h, const Scene& scene);
};

// --- Setup -------------------------------------------------------------------------------------

Renderer::Renderer() : impl_(std::make_unique<Impl>()) {}
Renderer::~Renderer() { shutdown(); }

// The properties of each try: what the shaders ask of the device.
static SDL_PropertiesID deviceProperties() {
    SDL_PropertiesID props = SDL_CreateProperties();
    SDL_SetBooleanProperty(props, SDL_PROP_GPU_DEVICE_CREATE_DEBUGMODE_BOOLEAN, false);  // (its default is true)
    // The map view uses none of these: GPUs without them can run it too. (Depth clamping stays: the pipelines leave
    // enable_depth_clip off, which asks for it.)
    SDL_SetBooleanProperty(props, SDL_PROP_GPU_DEVICE_CREATE_FEATURE_CLIP_DISTANCE_BOOLEAN, false);
    SDL_SetBooleanProperty(props, SDL_PROP_GPU_DEVICE_CREATE_FEATURE_INDIRECT_DRAW_FIRST_INSTANCE_BOOLEAN, false);
    SDL_SetBooleanProperty(props, SDL_PROP_GPU_DEVICE_CREATE_FEATURE_ANISOTROPY_BOOLEAN, false);
    SDL_SetBooleanProperty(props, SDL_PROP_GPU_DEVICE_CREATE_METAL_ALLOW_MACFAMILY1_BOOLEAN, true);  // (no sRGB targets)
    return props;
}

#ifdef STARDRAFT_SHADERS_DXIL
bool allCardsHaveD3d12FeatureLevel12(const std::string& known, std::string& cards, bool ask12, bool& oldGeforce);  // (d3d12_probe.cpp)
#endif

bool Renderer::Impl::createDevice(std::string& err) {
    // Windows: Direct3D 12 when every video card has it at feature level 12_0 (it uses about a third of Vulkan's video
    // memory, and that memory does not grow as maps open and close), else Vulkan first: an old video card's Direct3D 12
    // (feature level 11_0, as the GeForce GTX 770's) stopped the whole computer (0.8.5). An old GeForce starts with WARP:
    // Vulkan stopped the GTX 750 Ti too (0.9.9.1); Program options > Graphics can choose Vulkan. Then the other, then Direct3D
    // 12 on WARP (the software device of Windows: slow, but the program starts on video cards that have neither).
    // setPreferredDriver (Program options) goes first; the skipped drivers go only when no other is left (a start that
    // a driver stopped: main_sdl.cpp's gpu-skip.txt). STARDRAFT_GPU_DRIVER "direct3d12", "vulkan" or "warp" asks for
    // only that one. Elsewhere SDL picks Metal or Vulkan.
#ifdef STARDRAFT_SHADERS_DXIL
    const char* asked = std::getenv("STARDRAFT_GPU_DRIVER");
    std::string only = asked ? asked : "";
    if (only != "direct3d12" && only != "vulkan" && only != "warp") only.clear();
    // SDL gives the reason a driver cannot be used only as a warning in its log: the error says which they were.
    struct Reasons {
        SDL_LogOutputFunction next = nullptr;
        void* nextData = nullptr;
        SDL_LogPriority shown = SDL_GetLogPriority(SDL_LOG_CATEGORY_GPU);  // (the log shows what it showed before)
        std::string text;
    } reasons;
    SDL_GetLogOutputFunction(&reasons.next, &reasons.nextData);
    if (reasons.shown > SDL_LOG_PRIORITY_WARN) SDL_SetLogPriority(SDL_LOG_CATEGORY_GPU, SDL_LOG_PRIORITY_WARN);
    SDL_SetLogOutputFunction(
        [](void* data, int category, SDL_LogPriority priority, const char* message) {
            auto& r = *static_cast<Reasons*>(data);
            if (category == SDL_LOG_CATEGORY_GPU && priority >= SDL_LOG_PRIORITY_WARN) r.text += std::string(r.text.empty() ? "" : ", ") + message;
            if (category != SDL_LOG_CATEGORY_GPU || priority >= r.shown) r.next(r.nextData, category, priority, message);
        },
        &reasons);
    std::string errors;
    std::vector<const char*> order = {"vulkan", "direct3d12", "warp"};
    // (the probe opens each card's Direct3D 12 driver: as a try, its start is marked first, so a start that it stops
    // leaves Direct3D 12 out the next time; when it is left out already, only Direct3D 11 is asked)
    const bool d3d12Skipped = ("," + skipped + ",").find(",direct3d12,") != std::string::npos;
    if (preferred.empty() && only.empty()) {
        if (tryHook && !d3d12Skipped) tryHook("direct3d12");
        bool oldGeforce = false;
        if (allCardsHaveD3d12FeatureLevel12(knownCards, cards, !d3d12Skipped, oldGeforce)) std::swap(order[0], order[1]);
        // (an old GeForce: its Vulkan and its Direct3D 12 both stop the whole computer. Slow, but it starts)
        else if (oldGeforce) order = {"warp", "vulkan", "direct3d12"};
        // (an old video card whose Vulkan stopped a start: the software device, before its Direct3D 12 can stop it too)
        else if (("," + skipped + ",").find(",vulkan,") != std::string::npos) std::swap(order[1], order[2]);
    }
    for (size_t i = 1; i < order.size(); ++i)  // (the chosen one first)
        if (preferred == order[i]) std::rotate(order.begin(), order.begin() + std::ptrdiff_t(i), order.begin() + std::ptrdiff_t(i + 1));
    std::vector<const char*> tries;
    for (const char* d : order)
        if (!only.empty() || ("," + skipped + ",").find(std::string(",") + d + ",") == std::string::npos) tries.push_back(d);
    if (tries.empty()) tries = order;
    for (const char* driver : tries) {
        if (!only.empty() && only != driver) continue;
        if (tryHook) tryHook(driver);
        const bool vulkan = std::string(driver) == "vulkan";
        SDL_SetHint("STARDRAFT_D3D12_WARP", std::string(driver) == "warp" ? "1" : "0");  // (cmake/patch_sdl.cmake)
        // (an earlier start made the device on these cards and drivers: SDL does not make one only to see that it can)
        const bool known = std::string(driver) == "direct3d12" && !knownCards.empty() && cards == knownCards;
        SDL_SetHint("STARDRAFT_D3D12_KNOWN", known ? "1" : "0");
        SDL_PropertiesID props = deviceProperties();
        SDL_SetBooleanProperty(props, SDL_PROP_GPU_DEVICE_CREATE_SHADERS_DXIL_BOOLEAN, !vulkan);
        SDL_SetBooleanProperty(props, SDL_PROP_GPU_DEVICE_CREATE_SHADERS_SPIRV_BOOLEAN, vulkan);
        SDL_SetStringProperty(props, SDL_PROP_GPU_DEVICE_CREATE_NAME_STRING, vulkan ? "vulkan" : "direct3d12");
        reasons.text.clear();
        device = SDL_CreateGPUDeviceWithProperties(props);
        SDL_DestroyProperties(props);
        if (device) {
            tried = driver;
            break;
        }
        errors += std::string(errors.empty() ? "" : "; ") + driver + ": " + (reasons.text.empty() ? SDL_GetError() : reasons.text);
    }
    SDL_SetLogOutputFunction(reasons.next, reasons.nextData);
    SDL_SetLogPriority(SDL_LOG_CATEGORY_GPU, reasons.shown);
    SDL_ResetHint("STARDRAFT_D3D12_WARP");
    SDL_ResetHint("STARDRAFT_D3D12_KNOWN");
    if (!device) {
        err = "SDL_CreateGPUDevice: " + errors;
        return false;
    }
#else
    SDL_PropertiesID props = deviceProperties();
    SDL_SetBooleanProperty(props, SDL_PROP_GPU_DEVICE_CREATE_SHADERS_SPIRV_BOOLEAN, true);
    SDL_SetBooleanProperty(props, SDL_PROP_GPU_DEVICE_CREATE_SHADERS_MSL_BOOLEAN, true);
    device = SDL_CreateGPUDeviceWithProperties(props);
    SDL_DestroyProperties(props);
    if (!device) {
        err = std::string("SDL_CreateGPUDevice: ") + SDL_GetError();
        return false;
    }
    tried = SDL_GetGPUDeviceDriver(device);
#endif
    const SDL_GPUShaderFormat formats = SDL_GetGPUShaderFormats(device);
    shaderFormat = formats & SDL_GPU_SHADERFORMAT_DXIL    ? SDL_GPU_SHADERFORMAT_DXIL
                   : formats & SDL_GPU_SHADERFORMAT_SPIRV ? SDL_GPU_SHADERFORMAT_SPIRV
                                                          : SDL_GPU_SHADERFORMAT_MSL;
    bcTextures = SDL_GPUTextureSupportsFormat(device, SDL_GPU_TEXTUREFORMAT_BC1_RGBA_UNORM, SDL_GPU_TEXTURETYPE_2D, SDL_GPU_TEXTUREUSAGE_SAMPLER) &&
                 SDL_GPUTextureSupportsFormat(device, SDL_GPU_TEXTUREFORMAT_BC3_RGBA_UNORM, SDL_GPU_TEXTURETYPE_2D, SDL_GPU_TEXTUREUSAGE_SAMPLER);
    SDL_GPUSamplerCreateInfo s{};
    s.min_filter = s.mag_filter = SDL_GPU_FILTER_NEAREST;
    s.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_NEAREST;
    s.address_mode_u = s.address_mode_v = s.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    pointClamp = SDL_CreateGPUSampler(device, &s);
    s.min_filter = s.mag_filter = SDL_GPU_FILTER_LINEAR;
    linearClamp = SDL_CreateGPUSampler(device, &s);
    s.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_LINEAR;
    s.max_lod = 16;
    linearMip = SDL_CreateGPUSampler(device, &s);
    s.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_NEAREST, s.max_lod = 0;
    s.address_mode_u = s.address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_REPEAT;
    linearRepeat = SDL_CreateGPUSampler(device, &s);
    blackTex = createTexture(SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 1, 1, 1, SDL_GPU_TEXTUREUSAGE_SAMPLER);
    uint32_t black = 0;
    uploadTexture(blackTex, 1, 1, &black, 4, false);
    const uint16_t none = TerrainEffect::kNoMask;
    noIndex = createTexture(SDL_GPU_TEXTUREFORMAT_R16_UINT, 1, 1, 1, SDL_GPU_TEXTUREUSAGE_SAMPLER);
    uploadTexture(noIndex, 1, 1, &none, 2, false);
    noRipples = uploadLayers(SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 1, {Bytes(4, 0)});
    return pointClamp && linearClamp && linearMip && linearRepeat && blackTex && noIndex && noRipples;
}

SDL_GPUShader* Renderer::Impl::shader(const ShaderCode& code, SDL_GPUShaderStage stage, const char* entry, uint32_t samplers,
                                      uint32_t storageBuffers, uint32_t uniforms) {
    SDL_GPUShaderCreateInfo si{};
    if (shaderFormat == SDL_GPU_SHADERFORMAT_DXIL) si.code = code.dxil, si.code_size = code.dxilSize;
    else if (shaderFormat == SDL_GPU_SHADERFORMAT_SPIRV) si.code = code.spirv, si.code_size = code.spirvSize;
    else si.code = code.msl, si.code_size = code.mslSize;
    if (!si.code) return nullptr;
    si.entrypoint = entry;  // (the same name in each format)
    si.format = shaderFormat;
    si.stage = stage;
    si.num_samplers = samplers;
    si.num_storage_buffers = storageBuffers;
    si.num_uniform_buffers = uniforms;
    return SDL_CreateGPUShader(device, &si);
}

bool Renderer::Impl::createPipelines(std::string& err) {
    SDL_GPUShader* tvs = shader(STARDRAFT_SHADER(terrain_vs), SDL_GPU_SHADERSTAGE_VERTEX, "VSMain", 0, 0, 0);
    SDL_GPUShader* tps = shader(STARDRAFT_SHADER(terrain_ps), SDL_GPU_SHADERSTAGE_FRAGMENT, "PSMain", 7, 0, 1);
    SDL_GPUShader* svs = shader(STARDRAFT_SHADER(sprite_vs), SDL_GPU_SHADERSTAGE_VERTEX, "VSMain", 0, 1, 1);
    SDL_GPUShader* sps = shader(STARDRAFT_SHADER(sprite_ps), SDL_GPU_SHADERSTAGE_FRAGMENT, "PSMain", 3, 0, 1);
    SDL_GPUShader* rvs = shader(STARDRAFT_SHADER(solid_vs), SDL_GPU_SHADERSTAGE_VERTEX, "VSMain", 0, 1, 1);
    SDL_GPUShader* rps = shader(STARDRAFT_SHADER(solid_ps), SDL_GPU_SHADERSTAGE_FRAGMENT, "PSMain", 0, 0, 0);
    if (!tvs || !tps || !svs || !sps || !rvs || !rps) {
        err = std::string("shader creation failed: ") + SDL_GetError();
        return false;
    }
    SDL_GPUColorTargetDescription color{};
    color.format = colorFormat;
    SDL_GPUGraphicsPipelineCreateInfo pi{};
    pi.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    pi.target_info.color_target_descriptions = &color;
    pi.target_info.num_color_targets = 1;
    pi.target_info.has_depth_stencil_target = true;
    pi.target_info.depth_stencil_format = SDL_GPU_TEXTUREFORMAT_D16_UNORM;
    pi.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;

    pi.vertex_shader = tvs;
    pi.fragment_shader = tps;
    terrainPipe = SDL_CreateGPUGraphicsPipeline(device, &pi);
    {  // (the same shaders: the color times the blend constant, over what is there times one minus it)
        SDL_GPUColorTargetDescription blended = color;
        blended.blend_state.enable_blend = true;
        blended.blend_state.src_color_blendfactor = SDL_GPU_BLENDFACTOR_CONSTANT_COLOR;
        blended.blend_state.dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_CONSTANT_COLOR;
        blended.blend_state.color_blend_op = SDL_GPU_BLENDOP_ADD;
        blended.blend_state.src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
        blended.blend_state.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ZERO;
        blended.blend_state.alpha_blend_op = SDL_GPU_BLENDOP_ADD;
        SDL_GPUGraphicsPipelineCreateInfo bpi = pi;
        bpi.target_info.color_target_descriptions = &blended;
        terrainBlendPipe = SDL_CreateGPUGraphicsPipeline(device, &bpi);
    }

    SDL_GPUColorTargetBlendState blend{};
    blend.enable_blend = true;
    blend.src_color_blendfactor = SDL_GPU_BLENDFACTOR_SRC_ALPHA;
    blend.dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
    blend.color_blend_op = SDL_GPU_BLENDOP_ADD;
    blend.src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
    blend.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
    blend.alpha_blend_op = SDL_GPU_BLENDOP_ADD;
    color.blend_state = blend;

    pi.vertex_shader = svs;
    pi.fragment_shader = sps;
    pi.depth_stencil_state.enable_depth_test = true;
    pi.depth_stencil_state.enable_depth_write = true;
    pi.depth_stencil_state.compare_op = SDL_GPU_COMPAREOP_LESS_OR_EQUAL;
    spritePipe = SDL_CreateGPUGraphicsPipeline(device, &pi);
    // Glows: added to what is below (the game's remapped glow draw), depth-tested but not written.
    {
        SDL_GPUColorTargetBlendState add = blend;
        add.src_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
        add.dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
        add.src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ZERO;
        add.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
        color.blend_state = add;
        pi.depth_stencil_state.enable_depth_write = false;
        glowPipe = SDL_CreateGPUGraphicsPipeline(device, &pi);
        color.blend_state = blend;
        pi.depth_stencil_state.enable_depth_write = true;
    }

    pi.vertex_shader = rvs;
    pi.fragment_shader = rps;
    pi.depth_stencil_state = {};
    solidPipe = SDL_CreateGPUGraphicsPipeline(device, &pi);
    {  // setLight: 2 x the color x what is there, so a light of up to 2 fits in a color
        SDL_GPUColorTargetBlendState times = blend;
        times.src_color_blendfactor = SDL_GPU_BLENDFACTOR_DST_COLOR, times.dst_color_blendfactor = SDL_GPU_BLENDFACTOR_SRC_COLOR;
        times.src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ZERO, times.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
        color.blend_state = times;
        lightPipe = SDL_CreateGPUGraphicsPipeline(device, &pi);
        color.blend_state = blend;
    }

    for (auto* s : {tvs, tps, svs, sps, rvs, rps}) SDL_ReleaseGPUShader(device, s);

    SDL_GPUShader* dvs = shader(STARDRAFT_SHADER(downsample_vs), SDL_GPU_SHADERSTAGE_VERTEX, "VSMain", 0, 0, 0);
    SDL_GPUShader* dps = shader(STARDRAFT_SHADER(downsample_ps), SDL_GPU_SHADERSTAGE_FRAGMENT, "PSMain", 1, 0, 1);
    SDL_GPUColorTargetDescription rgba{};
    rgba.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    SDL_GPUGraphicsPipelineCreateInfo di{};
    di.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    di.target_info.color_target_descriptions = &rgba;
    di.target_info.num_color_targets = 1;
    di.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
    di.vertex_shader = dvs;
    di.fragment_shader = dps;
    downPipe = dvs && dps ? SDL_CreateGPUGraphicsPipeline(device, &di) : nullptr;
    if (dvs) SDL_ReleaseGPUShader(device, dvs);
    if (dps) SDL_ReleaseGPUShader(device, dps);
    dvs = shader(STARDRAFT_SHADER(palette_vs), SDL_GPU_SHADERSTAGE_VERTEX, "VSMain", 0, 0, 0);
    dps = shader(STARDRAFT_SHADER(palette_ps), SDL_GPU_SHADERSTAGE_FRAGMENT, "PSMain", 1, 0, 1);
    di.vertex_shader = dvs, di.fragment_shader = dps;
    palettePipe = dvs && dps ? SDL_CreateGPUGraphicsPipeline(device, &di) : nullptr;
    if (dvs) SDL_ReleaseGPUShader(device, dvs);
    if (dps) SDL_ReleaseGPUShader(device, dps);
#ifdef STARDRAFT_SHADERS_DXIL
    if (shaderFormat == SDL_GPU_SHADERFORMAT_DXIL) {  // (setColorGrade's pass: no SPIR-V or MSL of it)
        SDL_GPUShader* gvs = shader(ShaderCode{g_recolor_vs, nullptr, nullptr, sizeof g_recolor_vs, 0, 0}, SDL_GPU_SHADERSTAGE_VERTEX, "VSMain", 0, 0, 0);
        SDL_GPUShader* gps = shader(ShaderCode{g_recolor_ps, nullptr, nullptr, sizeof g_recolor_ps, 0, 0}, SDL_GPU_SHADERSTAGE_FRAGMENT, "PSMain", 1, 0, 1);
        SDL_GPUColorTargetDescription gc{};
        gc.format = colorFormat;
        SDL_GPUGraphicsPipelineCreateInfo gi = di;
        gi.target_info.color_target_descriptions = &gc;
        gi.vertex_shader = gvs, gi.fragment_shader = gps;
        gradePipe = gvs && gps ? SDL_CreateGPUGraphicsPipeline(device, &gi) : nullptr;  // (none: setColorGrade is false)
        if (gvs) SDL_ReleaseGPUShader(device, gvs);
        if (gps) SDL_ReleaseGPUShader(device, gps);
    }
#endif
    if (!terrainPipe || !spritePipe || !glowPipe || !solidPipe || !lightPipe || !downPipe || !palettePipe) {
        err = std::string("pipeline creation failed: ") + SDL_GetError();
        return false;
    }
    return true;
}

bool Renderer::init(SDL_Window* window, std::string& error) { return createDevice(error) && attach(window, error); }

// The device and the pipelines for the usual window format (B8G8R8A8: what Windows gives an SDR window); attach
// makes the pipelines again only when the window has another.
bool Renderer::createDevice(std::string& error) {
    Impl& r = *impl_;
    if (!r.createDevice(error)) return false;
    r.colorFormat = SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM;
    r.pipelinesReady = r.createPipelines(error);
    return true;
}

bool Renderer::attach(SDL_Window* window, std::string& error) {
    Impl& r = *impl_;
    r.window = window;
    if (!SDL_ClaimWindowForGPUDevice(r.device, window)) {
        error = std::string("SDL_ClaimWindowForGPUDevice: ") + SDL_GetError();
        return false;
    }
    SDL_SetGPUSwapchainParameters(r.device, window, SDL_GPU_SWAPCHAINCOMPOSITION_SDR, SDL_GPU_PRESENTMODE_VSYNC);
    const SDL_GPUTextureFormat format = SDL_GetGPUSwapchainTextureFormat(r.device, window);
    if (r.pipelinesReady && format == r.colorFormat) return true;
    for (SDL_GPUGraphicsPipeline*& p : {std::ref(r.terrainPipe), std::ref(r.terrainBlendPipe), std::ref(r.spritePipe), std::ref(r.glowPipe), std::ref(r.solidPipe), std::ref(r.lightPipe), std::ref(r.downPipe), std::ref(r.palettePipe), std::ref(r.gradePipe)})
        if (p) SDL_ReleaseGPUGraphicsPipeline(r.device, p), p = nullptr;
    r.colorFormat = format;
    return r.pipelinesReady = r.createPipelines(error);
}

bool Renderer::initOffscreen(int width, int height, std::string& error) {
    Impl& r = *impl_;
    if (!r.createDevice(error)) return false;
    r.colorFormat = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    r.offscreen = r.createTexture(r.colorFormat, width, height, 1, SDL_GPU_TEXTUREUSAGE_COLOR_TARGET);
    r.offscreenW = width, r.offscreenH = height;
    return r.offscreen && r.createPipelines(error);
}

void Renderer::Impl::freeImages() {
    auto release = [&](ImageTex& t) {
        if (t.diffuse) SDL_ReleaseGPUTexture(device, t.diffuse);
        if (t.mask) SDL_ReleaseGPUTexture(device, t.mask);
    };
    for (ImageTex& t : images) release(t);
    for (ImageTex& t : extraImages) release(t);
    for (auto& [key, t] : teamImages) release(t);
    for (auto& [key, t] : glowImages) release(t);
    images.clear(), extraImages.clear(), teamImages.clear(), glowImages.clear();
    imagesResident = 0;
    {  // (what the worker makes for the old art: dropped when it comes)
        std::lock_guard<std::mutex> lock(imageJobsLock);
        ++imageGeneration, imageJobs.clear(), imagesMade.clear();
    }
    freePages();
}

// The atlas pages go; the SD frames on them come again as they are drawn.
void Renderer::Impl::freePages() {
    for (AtlasPage& pg : pages) {
        if (pg.diffuse) SDL_ReleaseGPUTexture(device, pg.diffuse);
        if (pg.mask) SDL_ReleaseGPUTexture(device, pg.mask);
    }
    pages.clear(), pageUploads.clear(), placed.clear(), pagesFull = false;
    for (auto* list : {&images, &extraImages})
        for (ImageTex& t : *list)
            for (ImageTex::Frame& f : t.frames) f.page = -1;
    for (auto* list : {&teamImages, &glowImages})
        for (auto& [key, t] : *list)
            for (ImageTex::Frame& f : t.frames) f.page = -1;
}

// Frame `frame` of an SD image on a page (its pixels to the next copy pass); false if no page has room.
bool Renderer::Impl::atlasFrame(ImageTex& t, int id, size_t frame) {
    ImageTex::Frame& out = t.frames[frame];
    if (out.page >= 0) return true;
    const Grp* g = unitSprites ? unitSprites->grp(id) : nullptr;
    if (!g || frame >= g->frames.size() || !tileset) return false;
    const Grp::Frame& fr = g->frames[frame];
    const uint32_t w = uint32_t(fr.width) + 2, h = uint32_t(fr.height) + 2;  // (a clear pixel around it)
    if (w > kAtlasPage || h > kAtlasPage) return false;
    auto fits = [&](AtlasPage& pg) {
        if (pg.x + w > kAtlasPage) pg.y += pg.shelf, pg.x = 0, pg.shelf = 0;
        return pg.y + h <= kAtlasPage;
    };
    if (pages.empty() || !fits(pages.back())) {
        if (pages.size() >= kAtlasPages) {
            pagesFull = true;
            return false;
        }
        AtlasPage pg;
        pg.diffuse = createTexture(SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, kAtlasPage, kAtlasPage, 1, SDL_GPU_TEXTUREUSAGE_SAMPLER);
        pg.mask = createTexture(SDL_GPU_TEXTUREFORMAT_R8_UNORM, kAtlasPage, kAtlasPage, 1, SDL_GPU_TEXTUREUSAGE_SAMPLER);
        if (!pg.diffuse || !pg.mask) {
            if (pg.diffuse) SDL_ReleaseGPUTexture(device, pg.diffuse);
            if (pg.mask) SDL_ReleaseGPUTexture(device, pg.mask);
            return false;
        }
        pages.push_back(pg);
    }
    AtlasPage& pg = pages.back();
    PageUpload up{int(pages.size() - 1), pg.x, pg.y, w, h, std::vector<uint8_t>(size_t(w) * h * 4, 0), std::vector<uint8_t>(size_t(w) * h, 0),
                  std::vector<uint16_t>(size_t(w) * h, kNoColor)};
    pg.x += w, pg.shelf = std::max(pg.shelf, h);
    const std::string* extra = unitSprites->isNoPicture(id) ? nullptr : unitSprites->extraPath(id);  // (that one has the player's color)
    // A pixel's color follows from its palette index alone: each index of the frame is looked up once.
    struct IndexColor {
        uint16_t id = kNoColor;
        bool known = false, team = false;
    };
    std::array<IndexColor, 256> colors{};
    auto colorOf = [&](uint8_t idx) -> const IndexColor& {
        IndexColor& c = colors[idx];
        if (c.known) return c;
        bool team = !extra && idx >= 8 && idx < 16;
        // Team pixels: white player's ramp gives a neutral grey the shader can tint. Glows: their
        // colour over black from the tileset's remap table.
        Rgb glow{};
        const bool glowing = t.glow >= 0 ? unitSprites->glowColorOf(t.glow, idx, *tileset, glow) : unitSprites->glowColor(id, idx, *tileset, glow);
        if (glowing) team = false;
        c.id = colorId(glowing ? glow : tileset->palette[team ? unitSprites->remapRow(idx, t.row >= 0 ? t.row : 6) : idx]);
        c.known = true, c.team = team;
        return c;
    };
    for (int y = 0; y < fr.height; ++y)
        for (int x = 0; x < fr.width; ++x) {
            const uint8_t idx = fr.pixels[size_t(y) * fr.width + x];
            if (!idx) continue;
            const IndexColor& c = colorOf(idx);
            out.team = out.team || c.team;
            const size_t o = size_t(y + 1) * w + x + 1;
            up.ids[o] = c.id;
            putColor(&up.rgba[o * 4], c.id);
            if (c.team && t.row < 0) up.mask[o] = 255;  // (a row's own shades: nothing to tint)
        }
    out.u0 = float(up.x + 1), out.v0 = float(up.y + 1), out.u1 = out.u0 + fr.width, out.v1 = out.v0 + fr.height;
    out.page = up.page;
    if (placed.size() < pages.size()) placed.resize(pages.size());
    placed[size_t(up.page)].push_back({up.page, up.x, up.y, up.w, up.h, {}, up.mask, up.ids});
    pageUploads.push_back(std::move(up));
    return true;
}

// The frames that atlasFrame put on the pages since the last call, in one copy pass of `cmd`.
void Renderer::Impl::sendPageUploads(SDL_GPUCommandBuffer* cmd) {
    if (pageUploads.empty()) return;
    // (each block at a multiple of 512: Vulkan takes a copy only from a multiple of the texel's size, and D3D12 copies
    // without a detour from a multiple of 512)
    auto aligned = [](size_t n) { return (n + 511) & ~size_t(511); };
    size_t total = 0;
    for (const PageUpload& u : pageUploads) total += aligned(u.rgba.size()) + aligned(u.mask.size());
    SDL_GPUTransferBufferCreateInfo ti{};
    ti.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
    ti.size = uint32_t(total);
    SDL_GPUTransferBuffer* tb = SDL_CreateGPUTransferBuffer(device, &ti);
    if (!tb) return pageUploads.clear(), void(pagesFull = true);  // (no room: the pages start again at the next frame)
    uint8_t* p = static_cast<uint8_t*>(SDL_MapGPUTransferBuffer(device, tb, false));
    size_t at = 0;
    for (const PageUpload& u : pageUploads) {
        std::memcpy(p + at, u.rgba.data(), u.rgba.size()), at += aligned(u.rgba.size());
        std::memcpy(p + at, u.mask.data(), u.mask.size()), at += aligned(u.mask.size());
    }
    SDL_UnmapGPUTransferBuffer(device, tb);
    SDL_GPUCopyPass* copy = SDL_BeginGPUCopyPass(cmd);
    at = 0;
    for (const PageUpload& u : pageUploads) {
        for (int m = 0; m < 2; ++m) {
            SDL_GPUTextureTransferInfo src{};
            src.transfer_buffer = tb, src.offset = uint32_t(at), src.pixels_per_row = u.w, src.rows_per_layer = u.h;
            SDL_GPUTextureRegion dst{};
            dst.texture = m ? pages[size_t(u.page)].mask : pages[size_t(u.page)].diffuse;
            dst.x = u.x, dst.y = u.y, dst.w = u.w, dst.h = u.h, dst.d = 1;
            SDL_UploadToGPUTexture(copy, &src, &dst, false);
            at += aligned(m ? u.mask.size() : u.rgba.size());
        }
    }
    SDL_EndGPUCopyPass(copy);
    SDL_ReleaseGPUTransferBuffer(device, tb);
    pageUploads.clear();
}

void Renderer::shutdown() {
    Impl& r = *impl_;
    r.stopImageWorker();
    if (!r.device) return;
    if (r.hdReading.valid()) r.hdReading.wait();
    r.hdReading = {};
    SDL_WaitForGPUIdle(r.device);
    r.freeImages();
    r.freeLiquid();
    for (SDL_GPUTexture* t : {r.offscreen, r.depth, r.backdrop, r.blackTex, r.tileIndex, r.hdAtlas, r.hdDown, r.sdAtlas, r.sdIndices, r.noIndex, r.noRipples})
        if (t) SDL_ReleaseGPUTexture(r.device, t);
    for (SDL_GPUBuffer* b : {r.instanceBuf, r.rectBuf, r.underBuf})
        if (b) SDL_ReleaseGPUBuffer(r.device, b);
    if (r.uploadBuf) SDL_ReleaseGPUTransferBuffer(r.device, r.uploadBuf);
    for (SDL_GPUSampler* s : {r.pointClamp, r.linearClamp, r.linearMip, r.linearRepeat})
        if (s) SDL_ReleaseGPUSampler(r.device, s);
    if (r.gradeSource) SDL_ReleaseGPUTexture(r.device, r.gradeSource);
    for (SDL_GPUGraphicsPipeline* p : {r.terrainPipe, r.terrainBlendPipe, r.spritePipe, r.glowPipe, r.solidPipe, r.lightPipe, r.downPipe, r.palettePipe, r.gradePipe})
        if (p) SDL_ReleaseGPUGraphicsPipeline(r.device, p);
    if (r.overlayIndex) SDL_ReleaseGPUTexture(r.device, r.overlayIndex);
    if (r.overlayUpload) SDL_ReleaseGPUTransferBuffer(r.device, r.overlayUpload);
    if (r.window) SDL_ReleaseWindowFromGPUDevice(r.device, r.window);
    SDL_DestroyGPUDevice(r.device);
    impl_ = std::make_unique<Impl>();  // (all as new; a worker and its lock are not copied)
}

// --- Resources ---------------------------------------------------------------------------------

SDL_GPUTexture* Renderer::Impl::createTexture(SDL_GPUTextureFormat fmt, uint32_t w, uint32_t h, uint32_t levels,
                                              SDL_GPUTextureUsageFlags usage, uint32_t layers) {
    SDL_GPUTextureCreateInfo ti{};
    ti.type = layers ? SDL_GPU_TEXTURETYPE_2D_ARRAY : SDL_GPU_TEXTURETYPE_2D;
    ti.format = fmt;
    ti.usage = usage;
    ti.width = w;
    ti.height = h;
    ti.layer_count_or_depth = std::max(layers, 1u);
    ti.num_levels = levels;
    return SDL_CreateGPUTexture(device, &ti);
}

bool Renderer::Impl::uploadTexture(SDL_GPUTexture* tex, uint32_t w, uint32_t h, const void* bytes, size_t size, bool genMips) {
    if (!tex) return false;
    SDL_GPUTransferBufferCreateInfo ti{};
    ti.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
    ti.size = uint32_t(size);
    SDL_GPUTransferBuffer* tb = SDL_CreateGPUTransferBuffer(device, &ti);
    if (!tb) return false;
    void* p = SDL_MapGPUTransferBuffer(device, tb, false);
    std::memcpy(p, bytes, size);
    SDL_UnmapGPUTransferBuffer(device, tb);
    SDL_GPUCommandBuffer* cmd = SDL_AcquireGPUCommandBuffer(device);
    SDL_GPUCopyPass* copy = SDL_BeginGPUCopyPass(cmd);
    SDL_GPUTextureTransferInfo src{};
    src.transfer_buffer = tb;
    SDL_GPUTextureRegion dst{};
    dst.texture = tex;
    dst.w = w;
    dst.h = h;
    dst.d = 1;
    SDL_UploadToGPUTexture(copy, &src, &dst, false);
    SDL_EndGPUCopyPass(copy);
    if (genMips) SDL_GenerateMipmapsForGPUTexture(cmd, tex);
    SDL_SubmitGPUCommandBuffer(cmd);
    SDL_ReleaseGPUTransferBuffer(device, tb);
    return true;
}

void Renderer::Impl::buildSdAtlas() {
    if (sdAtlas) SDL_ReleaseGPUTexture(device, sdAtlas), sdAtlas = nullptr;
    if (sdIndices) SDL_ReleaseGPUTexture(device, sdIndices), sdIndices = nullptr;
    const Tileset& ts = *tileset;
    size_t n = ts.megatiles.size();
    uint32_t cols = uint32_t(std::ceil(std::sqrt(double(n))));
    uint32_t rows = uint32_t((n + cols - 1) / cols);
    uint32_t w = cols * 32, h = rows * 32;
    sdAtlas = createTexture(SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, w, h, mipCount(w, h),
                            SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COLOR_TARGET);
    sdAtlasW = float(w), sdAtlasH = float(h), sdCols = float(cols);
    uploadSdAtlas();
    // Which megatiles have a color that goes round.
    std::array<bool, 256> round{};
    for (const PaletteCycle& c : paletteCycles(era))
        for (int i = c.first; i <= c.last; ++i) round[size_t(i)] = true;
    std::vector<uint8_t> mini(ts.minitiles.size());
    for (size_t i = 0; i < mini.size(); ++i) mini[i] = std::any_of(ts.minitiles[i].begin(), ts.minitiles[i].end(), [&](uint8_t p) { return round[p]; });
    sdMoves.assign(n, 0);
    for (size_t m = 0; m < n; ++m)
        for (uint32_t ref : ts.megatiles[m]) sdMoves[m] |= (ref >> 1) < mini.size() && mini[ref >> 1];
}

// The palette index of each pixel of the SD atlas.
std::vector<uint8_t> Renderer::Impl::sdIndexPixels() const {
    const Tileset& ts = *tileset;
    const uint32_t w = uint32_t(sdAtlasW), h = uint32_t(sdAtlasH), cols = uint32_t(sdCols);
    std::vector<uint8_t> px(size_t(w) * h, 0);
    const size_t n = std::min(ts.megatiles.size(), size_t(cols) * (h / 32));  // (never more than the atlas has room for)
    for (size_t m = 0; m < n; ++m) {
        const uint32_t ox = uint32_t(m % cols) * 32, oy = uint32_t(m / cols) * 32;
        for (int k = 0; k < 16; ++k) {
            const uint32_t ref = ts.megatiles[m][k];
            const size_t mini = ref >> 1;
            if (mini >= ts.minitiles.size()) continue;
            const auto& src = ts.minitiles[mini];
            for (int y = 0; y < 8; ++y) {
                uint8_t* d = &px[size_t(oy + (k / 4) * 8 + y) * w + ox + (k % 4) * 8];
                for (int x = 0; x < 8; ++x) d[x] = src[y * 8 + (ref & 1 ? 7 - x : x)];
            }
        }
    }
    return px;
}

// The SD atlas in the palette after `step` steps of its cycling colors, and its mipmaps (0.1 ms of the GPU).
void Renderer::Impl::cycleSdAtlas(SDL_GPUCommandBuffer* cmd, uint64_t step) {
    if (step == sdStep || !sdAtlas || !tileset) return;
    if (!sdIndices) {
        const std::vector<uint8_t> px = sdIndexPixels();
        sdIndices = createTexture(SDL_GPU_TEXTUREFORMAT_R8_UINT, uint32_t(sdAtlasW), uint32_t(sdAtlasH), 1, SDL_GPU_TEXTUREUSAGE_SAMPLER);
        if (!uploadTexture(sdIndices, uint32_t(sdAtlasW), uint32_t(sdAtlasH), px.data(), px.size(), false)) return;
    }
    float colors[256][4];
    const std::array<Rgb, 256> palette = cycledPalette(tileset->palette, era, step);
    for (size_t i = 0; i < 256; ++i) {
        Rgb c = palette[i];
        if (colorMap) colorMap(c.r, c.g, c.b);
        colors[i][0] = float(c.r) / 255, colors[i][1] = float(c.g) / 255, colors[i][2] = float(c.b) / 255, colors[i][3] = 1;
    }
    SDL_GPUColorTargetInfo ct{};
    ct.texture = sdAtlas;
    ct.load_op = SDL_GPU_LOADOP_DONT_CARE;
    ct.store_op = SDL_GPU_STOREOP_STORE;
    SDL_GPURenderPass* pass = SDL_BeginGPURenderPass(cmd, &ct, 1, nullptr);
    SDL_BindGPUGraphicsPipeline(pass, palettePipe);
    SDL_GPUTextureSamplerBinding b{sdIndices, pointClamp};
    SDL_BindGPUFragmentSamplers(pass, 0, &b, 1);
    SDL_PushGPUFragmentUniformData(cmd, 0, colors, sizeof colors);
    SDL_DrawGPUPrimitives(pass, 3, 1, 0, 0);
    SDL_EndGPURenderPass(pass);
    SDL_GenerateMipmapsForGPUTexture(cmd, sdAtlas);
    sdStep = step;
}

// Pictures of one size as an array texture.
SDL_GPUTexture* Renderer::Impl::uploadLayers(SDL_GPUTextureFormat format, int size, const std::vector<Bytes>& layers) {
    if (layers.empty() || size <= 0) return nullptr;
    const uint32_t bytes = SDL_CalculateGPUTextureFormatSize(format, uint32_t(size), uint32_t(size), 1), n = uint32_t(layers.size());
    SDL_GPUTexture* t = createTexture(format, uint32_t(size), uint32_t(size), 1, SDL_GPU_TEXTUREUSAGE_SAMPLER, n);
    SDL_GPUTransferBufferCreateInfo ti{};
    ti.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, ti.size = bytes * n;
    SDL_GPUTransferBuffer* tb = t ? SDL_CreateGPUTransferBuffer(device, &ti) : nullptr;
    uint8_t* p = tb ? static_cast<uint8_t*>(SDL_MapGPUTransferBuffer(device, tb, false)) : nullptr;
    if (!p) {
        if (tb) SDL_ReleaseGPUTransferBuffer(device, tb);
        if (t) SDL_ReleaseGPUTexture(device, t);
        return nullptr;
    }
    for (uint32_t i = 0; i < n; ++i) std::memcpy(p + size_t(i) * bytes, layers[i].data(), std::min<size_t>(bytes, layers[i].size()));
    SDL_UnmapGPUTransferBuffer(device, tb);
    SDL_GPUCommandBuffer* cmd = SDL_AcquireGPUCommandBuffer(device);
    SDL_GPUCopyPass* copy = SDL_BeginGPUCopyPass(cmd);
    for (uint32_t i = 0; i < n; ++i) {
        SDL_GPUTextureTransferInfo src{};
        src.transfer_buffer = tb, src.offset = i * bytes;
        SDL_GPUTextureRegion dst{};
        dst.texture = t, dst.layer = i, dst.w = dst.h = uint32_t(size), dst.d = 1;
        SDL_UploadToGPUTexture(copy, &src, &dst, false);
    }
    SDL_EndGPUCopyPass(copy);
    SDL_SubmitGPUCommandBuffer(cmd);
    SDL_ReleaseGPUTransferBuffer(device, tb);
    return t;
}

void Renderer::Impl::freeLiquid() {
    if (liquidReading.valid()) liquidReading.wait();  // (another tileset's read: its result is not used)
    liquidReading = {};
    for (SDL_GPUTexture** t : {&maskIndex, &maskAtlas, &ripplesLarge, &ripplesSmall})
        if (*t) SDL_ReleaseGPUTexture(device, *t), *t = nullptr;
    liquid = TerrainEffect{}, liquidState = LiquidState::None;
}

// The files of the HD water or lava, when a frame first moves (`wanted`); `wait`: until they are there.
void Renderer::Impl::takeLiquid(bool wanted, bool wait) {
    if (liquidState == LiquidState::None && wanted && data && artQuality() != GraphicsQuality::SD) {
        const GameData* d = data;
        const uint16_t e = era;
        const GraphicsQuality q = artQuality();
        const bool cb = carbot;
        liquidState = LiquidState::Reading;
        liquidReading = std::async(std::launch::async, [d, e, q, cb] {
            auto out = std::make_shared<TerrainEffect>();
            std::string err;  // (none: the tileset's water stands still)
            loadTerrainEffect(*d, e, q, *out, err, cb, true);
            return out;
        });
    }
    if (liquidState != LiquidState::Reading || !liquidReading.valid()) return;
    if (!wait && liquidReading.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
    const std::shared_ptr<TerrainEffect> e = liquidReading.get();
    liquidState = LiquidState::Ready;
    if (e->kind != TerrainEffect::None && finishLiquid(*e)) liquid = std::move(*e);
}

bool Renderer::Impl::finishLiquid(TerrainEffect& e) {
    constexpr uint32_t kIndexSide = 256;  // (256 megatiles a row, as terrain.hlsl reads it)
    std::vector<uint16_t> index(size_t(kIndexSide) * kIndexSide, TerrainEffect::kNoMask);
    std::copy_n(e.maskOf.begin(), std::min(e.maskOf.size(), index.size()), index.begin());
    maskIndex = createTexture(SDL_GPU_TEXTUREFORMAT_R16_UINT, kIndexSide, kIndexSide, 1, SDL_GPU_TEXTUREUSAGE_SAMPLER);
    bool ok = uploadTexture(maskIndex, kIndexSide, kIndexSide, index.data(), index.size() * 2, false);
    // The masks in a square grid, whole blocks (as the HD atlas).
    const uint32_t blocks = uint32_t(e.maskSize) / 4, n = uint32_t(e.masks.size());
    const uint32_t cols = uint32_t(std::ceil(std::sqrt(double(n)))), rows = (n + cols - 1) / cols;
    const size_t rowBytes = size_t(cols) * blocks * 8;
    std::vector<uint8_t> atlas(rowBytes * rows * blocks, 0);
    for (uint32_t m = 0; m < n; ++m)
        for (uint32_t r = 0; r < blocks; ++r)
            std::memcpy(&atlas[(size_t(m / cols) * blocks + r) * rowBytes + size_t(m % cols) * blocks * 8], &e.masks[m][size_t(r) * blocks * 8], size_t(blocks) * 8);
    maskW = float(cols * e.maskSize), maskH = float(rows * e.maskSize), maskCols = float(cols);
    maskAtlas = createTexture(SDL_GPU_TEXTUREFORMAT_BC1_RGBA_UNORM, uint32_t(maskW), uint32_t(maskH), 1, SDL_GPU_TEXTUREUSAGE_SAMPLER);
    ok = ok && uploadTexture(maskAtlas, uint32_t(maskW), uint32_t(maskH), atlas.data(), atlas.size(), false);
    if (e.kind == TerrainEffect::Heat) {
        std::vector<Bytes> one;
        one.push_back(std::move(e.noise));
        ripplesLarge = uploadLayers(SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, e.noiseSize, one);
        ok = ok && ripplesLarge;
    } else {
        ripplesLarge = uploadLayers(SDL_GPU_TEXTUREFORMAT_BC1_RGBA_UNORM, e.large.size, e.large.frames);
        ripplesSmall = uploadLayers(SDL_GPU_TEXTUREFORMAT_BC1_RGBA_UNORM, e.fine.size, e.fine.frames);
        ok = ok && ripplesLarge && ripplesSmall;
    }
    largeFrames = std::max(1, int(e.large.frames.size())), smallFrames = std::max(1, int(e.fine.frames.size()));
    e.masks = {}, e.large.frames = {}, e.fine.frames = {}, e.noise = {};
    return ok;
}

// Water or lava that moves is in the view (the terrain and the layer over it).
bool Renderer::Impl::movesInView(const Camera& cam, uint32_t w, uint32_t h) const {
    const bool hd = artQuality() != GraphicsQuality::SD;
    if (hd ? liquid.kind == TerrainEffect::None : paletteCycles(era).empty()) return false;
    const auto tile = [&](float at, int origin, int size) { return std::clamp(int(std::floor(at / 32.0f)) + origin, 0, size); };
    const int x0 = tile(cam.x, originX, mapW), x1 = tile(cam.x + float(w) / cam.zoom, originX, mapW - 1);
    const int y0 = tile(cam.y, originY, mapH), y1 = tile(cam.y + float(h) / cam.zoom, originY, mapH - 1);
    const auto moves = [&](uint16_t mega) { return hd ? liquid.has(mega) : mega < sdMoves.size() && sdMoves[mega]; };
    const bool over = !overlayRects.empty() && overlayMegas.size() == pendingTerrain.size();
    if (pendingTerrain.size() != size_t(mapW) * mapH) return false;
    for (int y = y0; y <= y1 && y < mapH; ++y)
        for (int x = x0; x <= x1 && x < mapW; ++x) {
            const size_t i = size_t(y) * mapW + size_t(x);
            if (moves(pendingTerrain[i]) || (over && moves(overlayMegas[i]))) return true;
        }
    return false;
}

// The SD tiles' pixels in the colors of the color map now. Each pixel is a palette index: the 256 colors are looked up
// once, not for each pixel (a tileset has millions: a look-up for each took 40 ms of a map's first frame).
void Renderer::Impl::uploadSdAtlas() {
    if (!sdAtlas) return;
    std::array<std::array<uint8_t, 4>, 256> colors;
    for (size_t i = 0; i < colors.size(); ++i) {
        Rgb c = tileset->palette[i];
        if (colorMap) colorMap(c.r, c.g, c.b);
        colors[i] = {c.r, c.g, c.b, 255};
    }
    const uint32_t w = uint32_t(sdAtlasW), h = uint32_t(sdAtlasH);
    sdStep = 0;
    const std::vector<uint8_t> indices = sdIndexPixels();
    std::vector<uint8_t> px(indices.size() * 4);
    for (size_t i = 0; i < indices.size(); ++i) std::memcpy(&px[i * 4], colors[indices[i]].data(), 4);
    uploadTexture(sdAtlas, w, h, px.data(), px.size(), true);
}

bool Renderer::Impl::buildHdAtlas() {
    if (hdAtlas) SDL_ReleaseGPUTexture(device, hdAtlas), hdAtlas = nullptr;
    if (hdDown) SDL_ReleaseGPUTexture(device, hdDown), hdDown = nullptr;
    if (hdReading.valid()) hdReading.wait();  // (another tileset's read that is still running: its result is not used)
    hdReading = {};
    if (artQuality() == GraphicsQuality::SD) return true;
    // (the game data reads under its own lock: a worker may read while the program reads its sprites)
    const GameData* d = data;
    const uint16_t e = era;
    const GraphicsQuality q = artQuality();
    const bool cb = carbot;
    hdReading = std::async(std::launch::async, [this, d, e, q, cb] { return sharedHdTiles(*d, e, q, cb, &hdReadError, nullptr, true); });
    takeHdTiles(loadBudgetMs >= 1e6);  // (a picture of the whole map, the map image: it waits for them)
    return true;
}

// The worker's HD megatiles, when they are there (`wait`: until they are): the HD atlas from them.
void Renderer::Impl::takeHdTiles(bool wait) {
    if (!hdReading.valid()) return;
    if (!wait && hdReading.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
    const std::shared_ptr<const HdTiles> held = hdReading.get();
    if (!held) error = hdReadError;
    else finishHdAtlas(*held);
}

bool Renderer::Impl::finishHdAtlas(const HdTiles& tiles) {
    // Lay megatiles out in a square grid; copy whole 4x4 blocks (no decoding).
    const uint32_t tile = uint32_t(tiles.tileSize), blocks = tile / 4, blockBytes = tiles.format == DdsTexture::BC1 ? 8 : 16;
    size_t n = tiles.tiles.size();
    uint32_t cols = uint32_t(std::ceil(std::sqrt(double(n))));
    uint32_t rows = uint32_t((n + cols - 1) / cols);
    uint32_t w = cols * tile, h = rows * tile;
    size_t rowBytes = size_t(w / 4) * blockBytes;
    std::vector<uint8_t> atlas(rowBytes * (h / 4), 0);
    for (size_t t = 0; t < n; ++t) {
        uint32_t bx = uint32_t(t % cols) * blocks, by = uint32_t(t / cols) * blocks;
        const Bytes& src = tiles.tiles[t];
        for (uint32_t r = 0; r < blocks && (r + 1) * blocks * blockBytes <= src.size(); ++r)
            std::memcpy(&atlas[(by + r) * rowBytes + bx * blockBytes], &src[r * blocks * blockBytes], blocks * blockBytes);
    }
    SDL_GPUTextureFormat fmt = tiles.format == DdsTexture::BC1 ? SDL_GPU_TEXTUREFORMAT_BC1_RGBA_UNORM : SDL_GPU_TEXTUREFORMAT_BC3_RGBA_UNORM;
    hdAtlas = createTexture(fmt, w, h, 1, SDL_GPU_TEXTUREUSAGE_SAMPLER);
    if (!uploadTexture(hdAtlas, w, h, atlas.data(), atlas.size(), false)) return false;
    hdAtlasW = float(w), hdAtlasH = float(h), hdTile = float(tile), hdCols = float(cols);

    // Downsample to 32 px per megatile on the GPU, then mipmap, for zoomed-out views.
    uint32_t dw = cols * 32, dh = rows * 32;
    hdDown = createTexture(SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, dw, dh, mipCount(dw, dh),
                           SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COLOR_TARGET);
    if (hdDown) {
        SDL_GPUCommandBuffer* cmd = SDL_AcquireGPUCommandBuffer(device);
        SDL_GPUColorTargetInfo ct{};
        ct.texture = hdDown;
        ct.load_op = SDL_GPU_LOADOP_DONT_CARE;
        ct.store_op = SDL_GPU_STOREOP_STORE;
        SDL_GPURenderPass* pass = SDL_BeginGPURenderPass(cmd, &ct, 1, nullptr);
        SDL_BindGPUGraphicsPipeline(pass, downPipe);
        SDL_GPUTextureSamplerBinding b{hdAtlas, pointClamp};
        SDL_BindGPUFragmentSamplers(pass, 0, &b, 1);
        float u[4] = {float(tile / 32), 0, 0, 0};
        SDL_PushGPUFragmentUniformData(cmd, 0, u, sizeof u);
        SDL_DrawGPUPrimitives(pass, 3, 1, 0, 0);
        SDL_EndGPURenderPass(pass);
        SDL_GenerateMipmapsForGPUTexture(cmd, hdDown);
        SDL_SubmitGPUCommandBuffer(cmd);
        hdDownW = float(dw), hdDownH = float(dh);
    }
    return true;
}

void Renderer::Impl::reloadTileset() {
    if (!tileset || !data || tileset->groups.empty()) return;
    const size_t size = tileset->groups.size() * 1000003u + tileset->megatiles.size() * 1009u + tileset->minitiles.size();
    const bool other = era != loadedEra || tileset != loadedTileset || size != loadedTilesetSize;
    if (other) buildSdAtlas();
    if (other || quality != loadedQuality || carbot != loadedCarbot) freeLiquid(), buildHdAtlas();
    loadedTileset = tileset, loadedTilesetSize = size;
    if (quality != loadedQuality || carbot != loadedCarbot) freeImages();
    loadedEra = era;
    loadedQuality = quality;
    loadedCarbot = carbot;
    tilesetDirty = false;
    terrainDirty = !pendingTerrain.empty(), terrainAll = true;
}

void Renderer::setQuality(GraphicsQuality q) {
    if (impl_->quality != q) impl_->quality = q, impl_->tilesetDirty = true;
}
GraphicsQuality Renderer::quality() const { return impl_->quality; }
bool Renderer::hdArt() const { return impl_->bcTextures; }
const char* Renderer::driver() const { return impl_->device ? SDL_GetGPUDeviceDriver(impl_->device) : ""; }
void Renderer::setSkippedDrivers(const std::string& drivers) { impl_->skipped = drivers; }
const char* Renderer::driverTried() const { return impl_->tried; }
void Renderer::setTryHook(void (*hook)(const char*)) { impl_->tryHook = hook; }
void Renderer::setKnownD3d12Cards(const std::string& cards) { impl_->knownCards = cards; }
const std::string& Renderer::d3d12Cards() const { return impl_->cards; }
void Renderer::setPreferredDriver(const std::string& driver) { impl_->preferred = driver; }

void Renderer::setLight(float red, float green, float blue) {
    impl_->light[0] = red, impl_->light[1] = green, impl_->light[2] = blue;
}

void Renderer::setCarbot(bool carbot) {
    if (impl_->carbot != carbot) impl_->carbot = carbot, impl_->tilesetDirty = true;
}
void Renderer::setLoadBudget(double ms) { impl_->loadBudgetMs = ms; }
void Renderer::setExactTeamColors(uint16_t owners) { impl_->exactTeam = owners; }
void Renderer::setColorMap(std::function<void(uint8_t&, uint8_t&, uint8_t&)> map, uint64_t key) {
    Impl& r = *impl_;
    if (!map) key = 0;
    if (key == r.colorKey && bool(map) == bool(r.colorMap)) return;
    r.colorMap = std::move(map), r.colorKey = key, r.colorDirty = true;
}
bool Renderer::setColorGrade(const float* stops, int count) {
    Impl& r = *impl_;
    if (!r.gradePipe) return false;
    count = stops ? std::clamp(count, 0, 16) : 0;
    r.grade = {};
    r.grade.count = float(count);
    for (int i = 0; i < count; ++i) {
        for (int c = 0; c < 4; ++c) r.grade.rgbGamma[i][c] = stops[i * 5 + c];
        r.grade.sat[i] = stops[i * 5 + 4];
    }
    return true;
}
// The SD art in the colors of the color map now: each known color looked up again, the SD atlas and the frames on the
// pages uploaded again (in this frame's copy pass: sendPageUploads).
void Renderer::Impl::recolorArt() {
    for (size_t i = 0; i < srcColors.size(); ++i) {
        Rgb m = srcColors[i];
        if (colorMap) colorMap(m.r, m.g, m.b);
        outColors[i] = m;
    }
    if (tileset) uploadSdAtlas();
    for (const auto& list : placed)
        for (const PageUpload& f : list) {
            PageUpload up{f.page, f.x, f.y, f.w, f.h, std::vector<uint8_t>(f.ids.size() * 4), f.mask, {}};
            for (size_t i = 0; i < f.ids.size(); ++i) putColor(&up.rgba[i * 4], f.ids[i]);
            pageUploads.push_back(std::move(up));
        }
}
Stats Renderer::stats() const { return impl_->stats; }

void Renderer::setPlayerColors(const uint32_t* rgb, int count) {
    for (int i = 0; i < std::min(count, kPlayerColors); ++i)
        for (int c = 0; c < 3; ++c) kPlayerRgb[i][c] = float((rgb[i] >> (16 - 8 * c)) & 255) / 255.0f;
}

void Renderer::setSources(const GameData* data, UnitSprites* sprites, const Tileset* tileset, uint16_t era) {
    Impl& r = *impl_;
    const size_t size = tileset ? tileset->groups.size() * 1000003u + tileset->megatiles.size() * 1009u + tileset->minitiles.size() : 0;
    if (r.tileset != tileset || r.era != era || (tileset && size != r.loadedTilesetSize)) r.tilesetDirty = true;
    if (r.unitSprites != sprites) r.freeImages();
    r.data = data, r.unitSprites = sprites, r.tileset = tileset, r.era = era;
}

void Renderer::reloadImages() { impl_->freeImages(); }
void Renderer::reloadAll() {
    impl_->freeImages();
    impl_->loadedTileset = nullptr, impl_->tilesetDirty = true;
}

void Renderer::releaseMapData() {
    Impl& r = *impl_;
    if (!r.device) return;
    if (r.hdReading.valid()) r.hdReading.wait();
    r.hdReading = {};
    r.freeImages();
    r.freeLiquid();
    r.sdMoves.clear(), r.sdStep = 0;
    for (SDL_GPUTexture** t : {&r.sdAtlas, &r.sdIndices, &r.hdAtlas, &r.hdDown, &r.tileIndex, &r.overlayIndex, &r.gradeSource})
        if (*t) SDL_ReleaseGPUTexture(r.device, *t), *t = nullptr;
    r.gradeW = r.gradeH = 0;
    r.tileIndexW = r.tileIndexH = 0, r.overlayIndexW = r.overlayIndexH = 0;
    r.data = nullptr, r.unitSprites = nullptr, r.tileset = nullptr, r.era = 0xFFFF;
    r.loadedTileset = nullptr, r.loadedEra = 0xFFFF, r.loadedTilesetSize = 0, r.tilesetDirty = true;
    r.baseTerrain.clear(), r.baseTerrain.shrink_to_fit(), r.pendingTerrain.clear(), r.pendingTerrain.shrink_to_fit();
    r.terrainPreview.clear(), r.previewNext.clear(), r.terrainDirty = false;
    r.overlayRects.clear(), r.overlayMegas.clear(), r.overlayMegas.shrink_to_fit(), r.overlayDirty = false;
    r.mapW = r.mapH = 0, r.realW = r.realH = 0, r.originX = r.originY = 0;
}

void Renderer::updateTerrain(const TerrainLayer& mtxm) { updateTerrainExtended(mtxm, 0, 0, mtxm.width, mtxm.height); }

void Renderer::setTerrainOverlay(const TerrainLayer& tiles, std::vector<TerrainOverlayRect> rects) {
    Impl& r = *impl_;
    r.overlayMegas.resize(tiles.tiles.size());
    for (size_t i = 0; i < tiles.tiles.size(); ++i) {
        const int mega = r.tileset ? r.tileset->megatileFor(tiles.tiles[i]) : -1;
        r.overlayMegas[i] = mega < 0 ? 0 : uint16_t(mega);  // (no megatile: the first one, not the shader's purple)
    }
    r.overlayW = tiles.width, r.overlayH = tiles.height;
    r.overlayRects = std::move(rects);
    r.overlayDirty = true;
}

void Renderer::clearTerrainOverlay() {
    Impl& r = *impl_;
    r.overlayRects.clear(), r.overlayMegas.clear(), r.overlayMegas.shrink_to_fit();
}

void Renderer::updateTerrainExtended(const TerrainLayer& mtxm, int originX, int originY, int mapW, int mapH) {
    Impl& r = *impl_;
    if (r.originX != originX || r.originY != originY) r.terrainPreview.clear();  // (its indices are of the old grid)
    r.mapW = mtxm.width, r.mapH = mtxm.height;
    r.originX = originX, r.originY = originY, r.realW = uint16_t(mapW), r.realH = uint16_t(mapH);
    r.baseTerrain.resize(mtxm.tiles.size());
    for (size_t i = 0; i < mtxm.tiles.size(); ++i) {
        int mega = r.tileset ? r.tileset->megatileFor(mtxm.tiles[i]) : -1;
        r.baseTerrain[i] = mega < 0 ? 0xFFFF : uint16_t(mega);
    }
    r.applyTerrainPreview();
}

void Renderer::Impl::applyTerrainPreview() {
    pendingTerrain = baseTerrain;
    for (auto [i, mega] : terrainPreview)
        if (i >= 0 && size_t(i) < pendingTerrain.size()) pendingTerrain[size_t(i)] = mega;
    terrainDirty = !pendingTerrain.empty(), terrainAll = true;
}

// A new preview: its old cells show the terrain again and its new cells the preview; only the box of these cells goes
// to the tile index (not the whole map at each move of a doodad or a shape).
void Renderer::setTerrainPreview(const std::vector<std::pair<int, uint16_t>>& cells) {
    Impl& r = *impl_;
    std::vector<std::pair<int, uint16_t>>& megas = r.previewNext;
    megas.clear();
    const bool shifted = r.originX || r.originY || r.realW != r.mapW;
    for (auto [i, tile] : cells) {
        const int mega = r.tileset ? r.tileset->megatileFor(tile) : -1;
        if (mega <= 0) continue;
        if (shifted) {  // (the map's index: the cell's index in the larger grid)
            if (!r.realW || i < 0) continue;
            i = (i / r.realW + r.originY) * r.mapW + i % r.realW + r.originX;
        }
        megas.push_back({i, uint16_t(mega)});
    }
    if (megas == r.terrainPreview) return;
    std::swap(r.terrainPreview, megas);
    if (r.pendingTerrain.size() != r.baseTerrain.size()) return r.applyTerrainPreview();
    const size_t n = r.pendingTerrain.size();
    for (auto [i, mega] : megas)  // (the old preview)
        if (i >= 0 && size_t(i) < n) r.pendingTerrain[size_t(i)] = r.baseTerrain[size_t(i)], r.terrainCellChanged(i);
    for (auto [i, mega] : r.terrainPreview)
        if (i >= 0 && size_t(i) < n) r.pendingTerrain[size_t(i)] = mega, r.terrainCellChanged(i);
}

void Renderer::Impl::ensureDepth(uint32_t w, uint32_t h) {
    if (depth && depthW == w && depthH == h) return;
    if (depth) SDL_ReleaseGPUTexture(device, depth);
    depth = createTexture(SDL_GPU_TEXTUREFORMAT_D16_UNORM, w, h, 1, SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET);
    depthW = w, depthH = h;
}

bool Renderer::Impl::ensureBackdrop(uint32_t w, uint32_t h) {
    if (backdrop && backdropW == w && backdropH == h && backdropFormat == colorFormat) return true;
    if (backdrop) SDL_ReleaseGPUTexture(device, backdrop);
    backdrop = createTexture(colorFormat, w, h, 1, SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER);
    backdropW = w, backdropH = h, backdropFormat = colorFormat;
    return backdrop != nullptr;
}

bool Renderer::Impl::ensureBuffer(SDL_GPUBuffer*& buf, uint32_t& cap, uint32_t bytes) {
    if (buf && cap >= bytes) return true;
    if (buf) SDL_ReleaseGPUBuffer(device, buf);
    cap = std::max<uint32_t>(bytes, std::max<uint32_t>(cap * 2, 64 * 1024));
    SDL_GPUBufferCreateInfo bi{};
    bi.usage = SDL_GPU_BUFFERUSAGE_GRAPHICS_STORAGE_READ;
    bi.size = cap;
    buf = SDL_CreateGPUBuffer(device, &bi);
    return buf != nullptr;
}

bool Renderer::Impl::ensureUpload(uint32_t bytes) {
    if (uploadBuf && uploadCap >= bytes) return true;
    if (uploadBuf) SDL_ReleaseGPUTransferBuffer(device, uploadBuf);
    uploadCap = std::max<uint32_t>(bytes, std::max<uint32_t>(uploadCap * 2, 256 * 1024));
    SDL_GPUTransferBufferCreateInfo ti{};
    ti.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
    ti.size = uploadCap;
    uploadBuf = SDL_CreateGPUTransferBuffer(device, &ti);
    return uploadBuf != nullptr;
}

// --- Sprite images -----------------------------------------------------------------------------

// The stars behind space: the extra image "parallax\star#<layer>" (core/stars_layer.inc).
constexpr const char* kStarImage = "parallax\\star#";

// In Standard definition the art is the game's .grp files, but a mod's own .anim (Remastered draws no .grp of a mod).
static bool modSdArt(const GameData& data, int image) {  // (image: a copy, which ownArt can change)
    std::string name;
    const UnitDataLoader* mod = data.unitDataLoader();
    return mod && mod->ownArt && mod->ownArt(data, image, int(GraphicsQuality::SD), false, name);
}

void Renderer::Impl::loadImage(int id, ImageTex& t, int row) {
    t.loaded = true;
    std::string err;
    AnimImage a;
    // An extra image (UnitSprites::extraImage: the creep edges): its HD art from its .dds.grp, or its GRP in SD.
    const std::string* extra = unitSprites ? unitSprites->extraPath(id) : nullptr;
    if (extra && extra->rfind(kStarImage, 0) == 0) {  // a layer of the stars behind space (its DDS, also in SD)
        const bool ok = data && loadStarImage(*data, std::atoi(extra->c_str() + std::strlen(kStarImage)), artQuality(), carbot, a, err);
        if (!ok) t.loaded = true, t.failed = true;
        else finishImage(t, true, a, id, row);
        return;
    }
    const Grp* extraSd = extra ? unitSprites->grp(id) : nullptr;
    const bool hd = data && (artQuality() != GraphicsQuality::SD || (bcTextures && !extra && modSdArt(*data, id))) &&
                    (extra ? extraSd && loadHdGrp(*data, *extra, *extraSd, artQuality(), a, err, carbot)
                           : loadAnimImage(*data, id, artQuality(), a, err, carbot));
    if (hd && a.boxGuessed && a.texScale < 0.5f)  // (an SD file says no box: the game's .grp has it, and the frames' places are the same)
        if (const Grp* g = unitSprites ? unitSprites->grp(id) : nullptr; g && g->width) a.boxWidth = g->width * 4, a.boxHeight = g->height * 4;
    finishImage(t, hd, a, id, row);
}

// An image's textures (HD) or its SD frames' places (the SD art, or no HD art for it).
void Renderer::Impl::finishImage(ImageTex& t, bool hd, AnimImage& a, int id, int row) {
    t.loaded = true;
    if (hd) {
        auto fmt = [](const DdsTexture& d) {
            return d.format == DdsTexture::BC1 ? SDL_GPU_TEXTUREFORMAT_BC1_RGBA_UNORM : SDL_GPU_TEXTUREFORMAT_BC3_RGBA_UNORM;
        };
        t.diffuse = createTexture(fmt(a.diffuse), a.diffuse.width, a.diffuse.height, 1, SDL_GPU_TEXTUREUSAGE_SAMPLER);
        uploadTexture(t.diffuse, a.diffuse.width, a.diffuse.height, a.diffuse.data.data(), a.diffuse.data.size(), false);
        if (!a.teamColor.data.empty()) {
            t.mask = createTexture(fmt(a.teamColor), a.teamColor.width, a.teamColor.height, 1, SDL_GPU_TEXTUREUSAGE_SAMPLER);
            uploadTexture(t.mask, a.teamColor.width, a.teamColor.height, a.teamColor.data.data(), a.teamColor.data.size(), false);
        }
        t.texW = float(a.diffuse.width), t.texH = float(a.diffuse.height);
        // Full-HD pixels are 1/4 of a map pixel.
        t.boxW = a.boxWidth / 4.0f, t.boxH = a.boxHeight / 4.0f;
        for (const auto& f : a.frames)
            t.frames.push_back({f.x * a.texScale, f.y * a.texScale, (f.x + f.width) * a.texScale, (f.y + f.height) * a.texScale,
                                f.xOff / 4.0f, f.yOff / 4.0f, f.width / 4.0f, f.height / 4.0f});
        return;
    }
    // SD fallback: classic GRP frames on the atlas pages (team pixels as a grey ramp + mask).
    const Grp* g = unitSprites ? unitSprites->grp(id) : nullptr;
    if (!g || g->frames.empty() || !tileset) {
        t.failed = true;
        return;
    }
    // (the frames' places in the box; their pixels go to the pages as they are drawn: atlasFrame)
    t.sd = true, t.row = row;
    t.texW = t.texH = float(kAtlasPage);
    t.boxW = g->width, t.boxH = g->height;
    for (const Grp::Frame& fr : g->frames)
        t.frames.push_back({0, 0, 0, 0, float(fr.x), float(fr.y), float(fr.width), float(fr.height)});
}

// The worker's next image: the HD art read through the game data's own handle for workers.
void Renderer::Impl::queueImage(int id, ImageTex& t) {
    ImageJob job;
    job.id = id, job.data = data, job.quality = artQuality(), job.carbot = carbot;
    if (const std::string* extra = unitSprites ? unitSprites->extraPath(id) : nullptr) {
        if (extra->rfind(kStarImage, 0) == 0) return loadImage(id, t);  // (small: read here)
        const Grp* sd = unitSprites->grp(id);
        if (!sd) return loadImage(id, t);  // (no SD frames: nothing to read)
        job.extraPath = *extra, job.extraSd = *sd;
    }
    t.queued = true;
    {
        std::lock_guard<std::mutex> lock(imageJobsLock);
        job.generation = imageGeneration;
        imageJobs.push_back(std::move(job));
    }
    if (!imageWorker.joinable())
        imageWorker = std::thread([this] {
            for (;;) {
                ImageJob job;
                {
                    std::unique_lock<std::mutex> lock(imageJobsLock);
                    imageJobsReady.wait(lock, [&] { return imageWorkerStop || !imageJobs.empty(); });
                    if (imageWorkerStop) return;
                    job = std::move(imageJobs.front());
                    imageJobs.pop_front();
                }
                const GameData* d = job.data;
                ImageMade made;
                made.id = job.id, made.generation = job.generation;
                std::string err;
                made.hd = d && (job.extraPath.empty() ? loadAnimImage(*d, job.id, job.quality, made.art, err, job.carbot, true)
                                                      : loadHdGrp(*d, job.extraPath, job.extraSd, job.quality, made.art, err, job.carbot, true));
                std::lock_guard<std::mutex> lock(imageJobsLock);
                if (made.generation == imageGeneration) imagesMade.push_back(std::move(made));
            }
        });
    imageJobsReady.notify_one();
}

// The worker's images of this art: their textures, while the frame has time (the rest at the next frame).
void Renderer::Impl::takeImages(Clock::time_point frameStart) {
    std::vector<ImageMade> made;
    {
        std::lock_guard<std::mutex> lock(imageJobsLock);
        made.swap(imagesMade);
    }
    size_t i = 0;
    for (; i < made.size() && (i == 0 || msSince(frameStart) < frameBudgetMs); ++i) {
        if (made[i].generation != imageGeneration) continue;
        ImageTex& t = imageSlot(made[i].id);
        if (t.loaded) continue;
        finishImage(t, made[i].hd, made[i].art, made[i].id, -1);
        imagesResident += t.diffuse != nullptr || t.sd;
    }
    if (i < made.size()) {
        std::lock_guard<std::mutex> lock(imageJobsLock);
        imagesMade.insert(imagesMade.begin(), std::make_move_iterator(made.begin() + std::ptrdiff_t(i)), std::make_move_iterator(made.end()));
    }
}

ImageTex* Renderer::Impl::image(int id, Clock::time_point frameStart, bool& pending) {
    pending = false;
    if (id < 0) return nullptr;
    ImageTex& t = imageSlot(id);
    if (!t.loaded && imagesOffThread()) {  // (the worker reads it; a later frame shows it)
        if (!t.queued) queueImage(id, t);
        if (!t.loaded) return pending = true, nullptr;
    }
    if (!t.loaded) {
        if (msSince(frameStart) > frameBudgetMs) {
            pending = true;
            return nullptr;
        }
        loadImage(id, t);
        imagesResident += t.diffuse != nullptr || t.sd;
    }
    return t.failed || (!t.diffuse && !t.sd) ? nullptr : &t;
}

// --- Frame ---------------------------------------------------------------------------------------

bool Renderer::Impl::draw(SDL_GPUCommandBuffer* cmd, SDL_GPUTexture* target, uint32_t w, uint32_t h, const Scene& scene) {
    auto frameStart = Clock::now();
    stats = {};
    if (pagesFull) freePages();
    frameBudgetMs = loadBudgetMs;
    if (tilesetDirty) {  // (a map's first frame: the terrain at once, the sprites from the next frames)
        reloadTileset();
        if (loadBudgetMs < 1e6) frameStart = Clock::now(), frameBudgetMs = std::min(loadBudgetMs, 8.0);
    }
    // (setColorMap: the SD tiles and sprites in the new colors; after the tileset: the SD atlas has this tileset's size)
    if (colorDirty) colorDirty = false, recolorArt();
    takeHdTiles(loadBudgetMs >= 1e6);
    takeImages(frameStart);
    // (the water's files after the tiles: a map shows its terrain first)
    takeLiquid(scene.terrainTime >= 0 && !hdReading.valid(), loadBudgetMs >= 1e6);
    if (hdReading.valid() || liquidState == LiquidState::Reading) ++stats.imagesPending;  // (still reading: the program paints again, as for the sprites)
    ensureDepth(w, h);
    const Camera& cam = scene.camera;
    const float mapPxH = std::max<float>((realH ? realH : mapH) * 32.0f, 1);

    // Build sprite instances bucketed by image (one draw per image; depth handles the order).
    raw.clear();
    raw.reserve(scene.sprites.size());
    const float viewL = cam.x, viewT = cam.y, viewR = cam.x + w / cam.zoom, viewB = cam.y + h / cam.zoom;
    for (const SpriteDraw& s : scene.sprites) {
        const int df = s.drawFunction;
        if (df == 11) continue;  // the health bar: not part of the picture
        bool pending = false;
        ImageTex* t = image(s.image, frameStart, pending);
        if (pending) ++stats.imagesPending;
        if (!t || t->frames.empty()) continue;
        // The Warp Texture image (images.dat 210) for draw function 12.
        ImageTex* warp = nullptr;
        if (df == 12) {
            warp = image(210, frameStart, pending);
            if (pending) ++stats.imagesPending;
            if (!warp || warp->frames.empty()) continue;
        }
        size_t warpFrame = 0;  // (the Warp Texture's frame: the level)
        if (warp) {
            warpFrame = size_t(std::clamp(s.level, 0, int(warp->frames.size()) - 1));
            if (warp->sd && warp->frames[warpFrame].page < 0 && (msSince(frameStart) > frameBudgetMs || !atlasFrame(*warp, 210, warpFrame))) {
                ++stats.imagesPending;
                continue;
            }
        }
        const size_t fi = size_t(s.frame) < t->frames.size() ? size_t(s.frame) : 0;
        const ImageTex::Frame& f = t->frames[fi];
        // The origin and the box halves are whole map pixels. The frame's place in the box is exact: an HD frame's is in
        // quarters of a map pixel, and each frame is trimmed on its own, so rounding it moved the picture from frame to
        // frame (a Hatchery jumped up and down). An SD frame's is whole.
        const float ox = std::floor(s.x), oy = std::floor(s.y);
        const float boxL = ox - std::floor(t->boxW / 2.0f), boxT = oy - std::floor(t->boxH / 2.0f);
        const float left = s.flip ? ox + (ox - (boxL + f.x + f.w)) : boxL + f.x;
        const float top = boxT + f.y;
        if (left > viewR || top > viewB || left + f.w < viewL || top + f.h < viewT) continue;  // off screen
        // An SD frame on its page: within the frame's load budget, as image().
        auto onPage = [&](ImageTex& im, int id, size_t k) {
            if (im.frames[k].page >= 0) return true;
            if (msSince(frameStart) > frameBudgetMs) return ++stats.imagesPending, false;
            return atlasFrame(im, id, k);
        };
        // An SD image with another glow than its own (View > Graphics > Edited graphics: drawn with the game's graphics).
        if (t->sd && s.glowLook >= 0 && unitSprites && s.glowLook != unitSprites->glowLook(s.image)) {
            ImageTex& e = glowImages[uint64_t(uint32_t(s.image)) << 8 | uint8_t(s.glowLook)];
            if (!e.loaded) e.glow = s.glowLook, loadImage(s.image, e), e.glow = s.glowLook;
            if (!e.failed && e.sd && e.frames.size() == t->frames.size()) t = &e;
        }
        if (t->sd && !onPage(*t, s.image, fi)) continue;
        // The owner's color row's own shades (the same GRP: the same box and frames, other places on the pages).
        if ((exactTeam >> std::min<int>(s.owner, 11) & 1) && t->sd && t->frames[fi].team && unitSprites && !s.ground && !s.terrain) {
            const int row = unitSprites->colorRow(s.owner);
            ImageTex& e = teamImages[uint64_t(uint32_t(s.image)) << 16 | uint16_t(row)];
            if (!e.loaded) loadImage(s.image, e, row);
            // (the tinted picture until it is there)
            if (!e.failed && e.frames.size() == t->frames.size() && onPage(e, s.image, fi)) t = &e;
        }
        const ImageTex::Frame& uf = t->frames[fi];  // (its place in the texture drawn)
        GpuInstance in{};
        in.pos[0] = left, in.pos[1] = top;
        in.size[0] = f.w, in.size[1] = f.h;
        if (s.scaleX != 1 || s.scaleY != 1) {  // (a squash or stretch about the pivot)
            in.pos[0] = s.pivotX + (left - s.pivotX) * s.scaleX, in.pos[1] = s.pivotY + (top - s.pivotY) * s.scaleY;
            in.size[0] = f.w * s.scaleX, in.size[1] = f.h * s.scaleY;
        }
        float u0 = uf.u0 / t->texW, u1 = uf.u1 / t->texW;
        in.uv[0] = s.flip ? u1 : u0, in.uv[1] = uf.v0 / t->texH, in.uv[2] = s.flip ? u0 : u1, in.uv[3] = uf.v1 / t->texH;
        const float* rgb = kPlayerRgb[std::clamp<int>(s.owner, 0, kPlayerColors - 1)];
        in.color[0] = rgb[0], in.color[1] = rgb[1], in.color[2] = rgb[2], in.color[3] = s.alpha;
        float yn = std::clamp((s.hasSortY ? s.sortY : s.y) / mapPxH, 0.0f, 1.0f);
        // (the places: air 0.05 to 0.2, ground 0.25 to 0.85, the circles and shadows on the ground, then the low units 0.89 to 0.98
        // with their own circles and shadows, and the terrain's sprites)
        const bool low = s.low >= 0 && !s.air;
        in.depth = std::clamp((s.air ? 0.2f - 0.15f * yn : low ? 0.98f - 0.02f * float(std::min(s.low, 3)) - 0.015f * yn : 0.85f - 0.6f * yn) - s.depthBias, 0.0f, 1.0f);
        const bool shadow = s.shadow || df == 10, glow = s.glow || df == 9;
        if (shadow) in.depth = low ? 0.99f : 0.88f;  // on the ground: never covers a unit
        if (s.ground) {
            in.depth = low ? 0.985f : 0.87f;  // over shadows, under every unit
            in.color[0] = 0.2f, in.color[1] = 1.0f, in.color[2] = 0.2f;  // the game's selection green
            if (t->sd) in.level = 1.0f;  // an SD circle (also in HD, where an image has no HD art): each pixel the same green
        }
        if (s.terrain) in.depth = 0.995f;  // on the terrain, under shadows
        // The draw functions that change how it looks (as data_pictures.inc's compositeLookHd draws them).
        const bool cloak = df >= 2 && df <= 7, emp = df == 8;
        int look = 0;
        if (!shadow && !glow && !s.ground && !s.terrain) {
            look = cloak ? 16 : emp ? 32 : df == 12 ? 64 : df == 16 ? 128 : df == 17 ? 256 : 0;
            // Cloaking and decloaking go through 0..8 (1: cloaked); 3 and 6 are cloaked.
            if (cloak) in.level = df == 3 || df == 6 || s.level < 0 ? 1.0f : std::clamp(s.level, 0, 8) / 8.0f;
            // The warp flash: white at 48, then less as it goes to 63.
            if (df == 17) in.level = 1.0f - std::clamp(((s.level < 0 ? 48 : s.level) - 48) / 15.0f, 0.0f, 1.0f);
            if (df == 12) {
                // The Warp Texture's frame (the level) at the same place as the sprite's frame: from its top-left.
                const ImageTex::Frame& wf = warp->frames[warpFrame];
                const float perX = wf.w > 0 ? (wf.u1 - wf.u0) / wf.w : 1, perY = wf.h > 0 ? (wf.v1 - wf.v0) / wf.h : 1;
                in.warpUv[0] = wf.u0 / warp->texW, in.warpUv[1] = wf.v0 / warp->texH;
                in.warpUv[2] = (wf.u0 + f.w * perX) / warp->texW, in.warpUv[3] = (wf.v0 + f.h * perY) / warp->texH;
                in.warpLim[0] = wf.u0 / warp->texW, in.warpLim[1] = wf.v0 / warp->texH;
                in.warpLim[2] = wf.u1 / warp->texW, in.warpLim[3] = wf.v1 / warp->texH;
            }
        }
        SDL_GPUTexture* warpTex = look != 64 || !warp ? nullptr : warp->sd ? pages[size_t(warp->frames[warpFrame].page)].diffuse : warp->diffuse;
        in.flags = float((shadow ? 1 : 0) | (s.tintRed ? 2 : 0) | (s.ground ? 4 : 0) | (glow ? 8 : 0) | look);
        SDL_GPUTexture* diffuse = t->sd ? pages[size_t(uf.page)].diffuse : t->diffuse;
        SDL_GPUTexture* mask = t->sd ? (t->row < 0 ? pages[size_t(uf.page)].mask : nullptr) : t->mask;
        raw.push_back({diffuse, mask, warpTex, s.terrain ? -1 : glow ? 2 : (look == 16 || look == 32) ? 3 : low ? 0 : 1, in});
    }
    sendPageUploads(cmd);
    // The terrain's sprites first (else the depth that they write would hide the shadows and circles over them), then
    // the low units (the shadows of the others fall on them), then the others, then the sprites that bend what is under them (cloaks, the EMP shockwave: they read the picture of the
    // others), then glows in their own batches (additive pipeline; drawn last, as they write no depth).
    // (raw's indexes sorted by batch, in the order the sprites came within one; the instances go to the upload in this
    // order)
    rawOrder.resize(raw.size());
    for (size_t i = 0; i < raw.size(); ++i) rawOrder[i] = uint32_t(i);
    auto key = [&](uint32_t i) { return std::make_tuple(raw[i].order, raw[i].diffuse, raw[i].mask, raw[i].warp, i); };
    std::sort(rawOrder.begin(), rawOrder.end(), [&](uint32_t a, uint32_t b) { return key(a) < key(b); });
    batches.clear();
    for (uint32_t k = 0; k < uint32_t(rawOrder.size()); ++k) {
        const Raw& r = raw[rawOrder[k]];
        if (batches.empty() || batches.back().order != r.order || batches.back().diffuse != r.diffuse || batches.back().mask != r.mask ||
            batches.back().warp != r.warp)
            batches.push_back({r.diffuse, r.mask, r.warp, k, 0, r.order});
        ++batches.back().count;
    }
    // Only a scene with such sprites draws into the backdrop first (and then copies it to the target).
    const bool bends = !batches.empty() && batches.back().order == 3 && ensureBackdrop(w, h);
    stats.sprites = int(raw.size());

    // Overlays -> screen-space rects (outlines become 4 thin rects, text becomes glyph quads).
    rects.clear();
    auto toScreen = [&](float x, float y, bool world, float& sx, float& sy) {
        sx = world ? (x - cam.x) * cam.zoom : x;
        sy = world ? (y - cam.y) * cam.zoom : y;
    };
    auto color = [](uint32_t rgba, float* out) {
        out[0] = ((rgba >> 24) & 255) / 255.0f, out[1] = ((rgba >> 16) & 255) / 255.0f;
        out[2] = ((rgba >> 8) & 255) / 255.0f, out[3] = (rgba & 255) / 255.0f;
    };
    auto pushRect = [&](float x0, float y0, float x1, float y1, uint32_t rgba) {
        GpuRect r{};
        r.rect[0] = x0, r.rect[1] = y0, r.rect[2] = x1, r.rect[3] = y1;
        color(rgba, r.color);
        rects.push_back(r);
    };
    for (const RectDraw& rd : scene.rects) {
        if (rd.line) {
            GpuRect r{};
            toScreen(rd.x0, rd.y0, rd.world, r.rect[0], r.rect[1]);
            toScreen(rd.x1, rd.y1, rd.world, r.rect[2], r.rect[3]);
            if (std::max(r.rect[0], r.rect[2]) < 0 || std::max(r.rect[1], r.rect[3]) < 0 || std::min(r.rect[0], r.rect[2]) > w ||
                std::min(r.rect[1], r.rect[3]) > h)
                continue;
            color(rd.rgba, r.color);
            r.line[0] = std::max(rd.thickness, 0.5f);
            rects.push_back(r);
            continue;
        }
        float x0, y0, x1, y1;
        toScreen(std::min(rd.x0, rd.x1), std::min(rd.y0, rd.y1), rd.world, x0, y0);
        toScreen(std::max(rd.x0, rd.x1), std::max(rd.y0, rd.y1), rd.world, x1, y1);
        if (x1 < 0 || y1 < 0 || x0 > w || y0 > h) continue;
        if (rd.fill) {
            pushRect(x0, y0, x1, y1, rd.rgba);
        } else {
            float t = rd.thickness;
            pushRect(x0, y0, x1, y0 + t, rd.rgba);
            pushRect(x0, y1 - t, x1, y1, rd.rgba);
            pushRect(x0, y0 + t, x0 + t, y1 - t, rd.rgba);
            pushRect(x1 - t, y0 + t, x1, y1 - t, rd.rgba);
        }
    }
    underRects.clear();  // (fills only, in the view)
    for (const RectDraw& rd : scene.underRects) {
        float x0, y0, x1, y1;
        toScreen(std::min(rd.x0, rd.x1), std::min(rd.y0, rd.y1), rd.world, x0, y0);
        toScreen(std::max(rd.x0, rd.x1), std::max(rd.y0, rd.y1), rd.world, x1, y1);
        if (x1 < 0 || y1 < 0 || x0 > w || y0 > h) continue;
        GpuRect r{};
        r.rect[0] = x0, r.rect[1] = y0, r.rect[2] = x1, r.rect[3] = y1;
        color(rd.rgba, r.color);
        underRects.push_back(r);
    }
    static std::vector<char> glyphBuf(1 << 18);  // (textWidth: stb_easy_font_width)
    for (const TextDraw& td : scene.texts) {
        float sx, sy;
        toScreen(td.x, td.y, td.world, sx, sy);
        if (sx > w || sy > h) continue;
        char* text = const_cast<char*>(td.text.c_str());
        if (sx + (stb_easy_font_width(text) + 1) * td.scale + 1 < 0 || sy + (stb_easy_font_height(text) + 1) * td.scale + 1 < 0) continue;  // (and its shadow)
        int quads = stb_easy_font_print(0, 0, const_cast<char*>(td.text.c_str()), nullptr, glyphBuf.data(), int(glyphBuf.size()));
        // Shadow first, then the text.
        for (int pass = 0; pass < 2; ++pass)
            for (int q = 0; q < quads; ++q) {
                const float* v = reinterpret_cast<const float*>(glyphBuf.data() + q * 64);  // 4 vertices of 16 bytes
                float x0 = v[0], y0 = v[1], x1 = v[8], y1 = v[9];
                float off = pass == 0 ? 1.0f : 0.0f;
                pushRect(sx + x0 * td.scale + off, sy + y0 * td.scale + off, sx + x1 * td.scale + off, sy + y1 * td.scale + off,
                         pass == 0 ? 0x000000C0u : td.rgba);
            }
    }

    // (setLight: a rect over the picture, last in the list, drawn before the glows)
    const bool lit = light[0] != 1 || light[1] != 1 || light[2] != 1;
    if (lit) {
        GpuRect l{};
        l.rect[2] = float(w), l.rect[3] = float(h), l.color[3] = 1;
        for (int c = 0; c < 3; ++c) l.color[c] = std::clamp(light[c] / 2, 0.0f, 1.0f);
        rects.push_back(l);
    }

    // Uploads: terrain indices (if changed), instances, rects.
    uint32_t instBytes = uint32_t(raw.size() * sizeof(GpuInstance));
    uint32_t rectBytes = uint32_t(rects.size() * sizeof(GpuRect)), underBytes = uint32_t(underRects.size() * sizeof(GpuRect));
    if (terrainDirty && (!tileIndex || tileIndexW != mapW || tileIndexH != mapH)) {  // the map's size changed
        if (tileIndex) SDL_ReleaseGPUTexture(device, tileIndex);
        tileIndex = createTexture(SDL_GPU_TEXTUREFORMAT_R16_UINT, mapW, mapH, 1, SDL_GPU_TEXTUREUSAGE_SAMPLER);
        tileIndexW = mapW, tileIndexH = mapH;
        terrainAll = true;
    }
    // (the whole map, or only the box of the tiles that changed: a preview's cells)
    const bool part = terrainDirty && !terrainAll && pendingTerrain.size() == size_t(mapW) * mapH;
    const int tx0 = part ? std::clamp(terrainBox[0], 0, int(mapW)) : 0, ty0 = part ? std::clamp(terrainBox[1], 0, int(mapH)) : 0;
    const int tw = part ? std::clamp(terrainBox[2], tx0, int(mapW)) - tx0 : mapW, th = part ? std::clamp(terrainBox[3], ty0, int(mapH)) - ty0 : mapH;
    uint32_t terrainBytes = !terrainDirty ? 0 : part ? uint32_t(tw * th * 2) : uint32_t(pendingTerrain.size() * 2);
    if (terrainDirty && terrainBytes == 0) terrainDirty = false;  // (an empty box)
    if (instBytes) ensureBuffer(instanceBuf, instanceCap, instBytes);
    if (rectBytes) ensureBuffer(rectBuf, rectCap, rectBytes);
    if (underBytes) ensureBuffer(underBuf, underCap, underBytes);
    uint32_t total = instBytes + rectBytes + terrainBytes + underBytes;
    if (total && ensureUpload(total)) {
        uint8_t* p = static_cast<uint8_t*>(SDL_MapGPUTransferBuffer(device, uploadBuf, true));
        GpuInstance* inst = reinterpret_cast<GpuInstance*>(p);
        for (uint32_t i : rawOrder) std::memcpy(inst++, &raw[i].in, sizeof(GpuInstance));  // (batch by batch)
        std::memcpy(p + instBytes, rects.data(), rectBytes);
        if (terrainBytes && part)
            for (int y = 0; y < th; ++y)
                std::memcpy(p + instBytes + rectBytes + size_t(y) * tw * 2, pendingTerrain.data() + size_t(ty0 + y) * mapW + tx0, size_t(tw) * 2);
        else if (terrainBytes)
            std::memcpy(p + instBytes + rectBytes, pendingTerrain.data(), terrainBytes);
        std::memcpy(p + instBytes + rectBytes + terrainBytes, underRects.data(), underBytes);  // (after the terrain: last)
        SDL_UnmapGPUTransferBuffer(device, uploadBuf);
        SDL_GPUCopyPass* copy = SDL_BeginGPUCopyPass(cmd);
        if (instBytes) {
            SDL_GPUTransferBufferLocation src{uploadBuf, 0};
            SDL_GPUBufferRegion dst{instanceBuf, 0, instBytes};
            SDL_UploadToGPUBuffer(copy, &src, &dst, true);
        }
        if (rectBytes) {
            SDL_GPUTransferBufferLocation src{uploadBuf, instBytes};
            SDL_GPUBufferRegion dst{rectBuf, 0, rectBytes};
            SDL_UploadToGPUBuffer(copy, &src, &dst, true);
        }
        if (terrainBytes) {
            SDL_GPUTextureTransferInfo src{};
            src.transfer_buffer = uploadBuf;
            src.offset = instBytes + rectBytes;
            src.pixels_per_row = uint32_t(tw), src.rows_per_layer = uint32_t(th);
            SDL_GPUTextureRegion dst{};
            dst.texture = tileIndex;
            dst.x = uint32_t(tx0), dst.y = uint32_t(ty0), dst.w = uint32_t(tw), dst.h = uint32_t(th), dst.d = 1;
            SDL_UploadToGPUTexture(copy, &src, &dst, false);
            terrainDirty = false, terrainAll = false;
        }
        if (underBytes) {
            SDL_GPUTransferBufferLocation src{uploadBuf, instBytes + rectBytes + terrainBytes};
            SDL_GPUBufferRegion dst{underBuf, 0, underBytes};
            SDL_UploadToGPUBuffer(copy, &src, &dst, true);
        }
        SDL_EndGPUCopyPass(copy);
    }

    // The terrain over the terrain (setTerrainOverlay): its tile index, when it changed.
    const bool overlay = terrainBlendPipe && !overlayRects.empty() && overlayW == mapW && overlayH == mapH && overlayMegas.size() == size_t(mapW) * mapH;
    if (overlay && overlayDirty) {
        if (!overlayIndex || overlayIndexW != mapW || overlayIndexH != mapH) {
            if (overlayIndex) SDL_ReleaseGPUTexture(device, overlayIndex);
            overlayIndex = createTexture(SDL_GPU_TEXTUREFORMAT_R16_UINT, mapW, mapH, 1, SDL_GPU_TEXTUREUSAGE_SAMPLER);
            overlayIndexW = mapW, overlayIndexH = mapH;
        }
        const uint32_t bytes = uint32_t(overlayMegas.size() * 2);
        if (!overlayUpload || overlayUploadCap < bytes) {
            if (overlayUpload) SDL_ReleaseGPUTransferBuffer(device, overlayUpload);
            SDL_GPUTransferBufferCreateInfo ti{};
            ti.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, ti.size = bytes;
            overlayUpload = SDL_CreateGPUTransferBuffer(device, &ti);
            overlayUploadCap = overlayUpload ? bytes : 0;
        }
        if (overlayIndex && overlayUpload) {
            if (void* p = SDL_MapGPUTransferBuffer(device, overlayUpload, true)) {
                std::memcpy(p, overlayMegas.data(), bytes);
                SDL_UnmapGPUTransferBuffer(device, overlayUpload);
                SDL_GPUCopyPass* copy = SDL_BeginGPUCopyPass(cmd);
                SDL_GPUTextureTransferInfo src{};
                src.transfer_buffer = overlayUpload, src.pixels_per_row = mapW, src.rows_per_layer = mapH;
                SDL_GPUTextureRegion dst{};
                dst.texture = overlayIndex, dst.w = mapW, dst.h = mapH, dst.d = 1;
                SDL_UploadToGPUTexture(copy, &src, &dst, false);
                SDL_EndGPUCopyPass(copy);
                overlayDirty = false;
            }
        }
    }

    // Moving water and lava: in SD the atlas in the colors of this step (still: step 0, the palette as it is).
    const bool sdArt = artQuality() == GraphicsQuality::SD;
    stats.terrainMoves = movesInView(cam, w, h);
    stats.terrainStep = sdArt ? kTerrainStep : 0;
    if (!(sdArt && scene.terrainTime >= 0)) cycleSdAtlas(cmd, 0);
    else if (stats.terrainMoves) cycleSdAtlas(cmd, uint64_t(scene.terrainTime / kTerrainStep));

    SDL_GPUColorTargetInfo ct{};
    ct.texture = bends ? backdrop : target;
    ct.clear_color = {0.07f, 0.07f, 0.08f, 1};
    ct.load_op = SDL_GPU_LOADOP_CLEAR;
    ct.store_op = SDL_GPU_STOREOP_STORE;
    SDL_GPUDepthStencilTargetInfo dt{};
    dt.texture = depth;
    dt.clear_depth = 1;
    dt.load_op = SDL_GPU_LOADOP_CLEAR;
    dt.store_op = bends ? SDL_GPU_STOREOP_STORE : SDL_GPU_STOREOP_DONT_CARE;
    dt.stencil_load_op = SDL_GPU_LOADOP_DONT_CARE;
    dt.stencil_store_op = SDL_GPU_STOREOP_DONT_CARE;
    SDL_GPURenderPass* pass = SDL_BeginGPURenderPass(cmd, &ct, 1, &dt);

    // Terrain: HD atlas when it is not minified much, else the mipmapped SD atlas.
    if (tileIndex && sdAtlas) {
        // Full-resolution HD atlas when magnified or minified up to 2:1 (bilinear); otherwise the
        // mipmapped 32 px version of the same HD art (or the SD atlas in SD mode). The game shows HD
        // tiles (128 px) at 72-96 px on 1080-1440 px screens; with the 32 px version there, details of
        // the HD art (vents, rivets, plate edges) were blurred away (R2, compared with the game).
        bool hdFull = hdAtlas && hdTile / (32.0f * cam.zoom) <= 2.0f;
        bool hdSmall = !hdFull && hdDown;
        SDL_GPUTexture* atlasTex = hdFull ? hdAtlas : hdSmall ? hdDown : sdAtlas;
        TerrainUniforms u{};
        u.camera[0] = cam.x + float(originX) * 32.0f, u.camera[1] = cam.y + float(originY) * 32.0f, u.zoom = cam.zoom;  // (a larger grid: the map at its origin)
        u.viewport[0] = float(w), u.viewport[1] = float(h);
        u.mapTiles[0] = mapW, u.mapTiles[1] = mapH;
        u.atlasSize[0] = hdFull ? hdAtlasW : hdSmall ? hdDownW : sdAtlasW;
        u.atlasSize[1] = hdFull ? hdAtlasH : hdSmall ? hdDownH : sdAtlasH;
        u.tileTexels = hdFull ? hdTile : 32.0f;
        u.atlasCols = hdFull || hdSmall ? hdCols : sdCols;
        u.maxLod = hdFull ? 0.0f : 5.0f;  // 32 px megatiles: level 5 is one texel per megatile
        const bool moves = !sdArt && scene.terrainTime >= 0 && stats.terrainMoves && (hdFull || hdSmall);
        if (moves) {
            // (each offset without its whole part: a float keeps its precision when the program runs for days)
            const double time = scene.terrainTime * liquid::kClock, t = time / 20;
            const auto part = [](double v) { return float(v - std::floor(v)); };
            u.maskSize[0] = maskW, u.maskSize[1] = maskH, u.maskTexels = float(liquid.maskSize), u.maskCols = maskCols;
            if (liquid.kind == TerrainEffect::Water) {
                u.effect = 1;
                const double at = scene.terrainTime * liquid::kFramesPerSecond;
                const uint64_t f = uint64_t(at);
                u.fade = part(at);
                u.layers[0] = float(f % largeFrames), u.layers[1] = float((f + 1) % largeFrames);
                u.layers[2] = float(f % smallFrames), u.layers[3] = float((f + 1) % smallFrames);
                u.largeOffset[0] = part(-t / 2), u.largeOffset[1] = part(t);
                u.smallOffset[0] = part(-t * 2), u.smallOffset[1] = part(t * 1.8);
                u.largeSize = liquid::kLargeSize, u.smallSize = liquid::kSmallSize, u.glint = liquid::kGlint;
                u.bend[0] = liquid::kBendX, u.bend[1] = liquid::kBendY;
            } else {
                u.effect = 2;
                u.largeOffset[0] = float(std::cos(t * 2) * 0.3), u.largeOffset[1] = part(-t * 2);
                u.largeSize = liquid::kNoiseSize, u.smallSize = 1;
                u.phase = float(std::fmod(time * 0.5, 2 * 3.14159265358979));
                u.bend[0] = liquid::kHeatX, u.bend[1] = liquid::kHeatY;
            }
        }
        SDL_BindGPUGraphicsPipeline(pass, terrainPipe);
        // Nearest-neighbour while magnified (crisp pixels); mipmapped filtering only when minified.
        const bool magnified = u.tileTexels / (32.0f * cam.zoom) <= 1.0f;
        SDL_GPUTextureSamplerBinding b[7] = {{tileIndex, pointClamp},
                                             {atlasTex, magnified ? pointClamp : linearMip},
                                             {moves ? maskIndex : noIndex, pointClamp},
                                             {moves ? maskAtlas : blackTex, linearClamp},
                                             {atlasTex, linearMip},
                                             {moves ? ripplesLarge : noRipples, linearRepeat},
                                             {moves && ripplesSmall ? ripplesSmall : noRipples, linearRepeat}};
        SDL_BindGPUFragmentSamplers(pass, 0, b, 7);
        SDL_PushGPUFragmentUniformData(cmd, 0, &u, sizeof u);
        SDL_DrawGPUPrimitives(pass, 3, 1, 0, 0);
        ++stats.drawCalls;
        // The terrain over it: each rect cut out of the screen (scissor), at its alpha (the blend constant).
        if (overlay && overlayIndex && !overlayDirty && terrainPreview.empty()) {  // (a preview's tiles: not under it)
            SDL_BindGPUGraphicsPipeline(pass, terrainBlendPipe);
            b[0].texture = overlayIndex;
            SDL_BindGPUFragmentSamplers(pass, 0, b, 7);
            SDL_PushGPUFragmentUniformData(cmd, 0, &u, sizeof u);
            for (const TerrainOverlayRect& o : overlayRects) {
                const float x0 = std::max(0.0f, ((o.x0 - originX) * 32.0f - cam.x) * cam.zoom), y0 = std::max(0.0f, ((o.y0 - originY) * 32.0f - cam.y) * cam.zoom);
                const float x1 = std::min(float(w), ((o.x1 - originX) * 32.0f - cam.x) * cam.zoom), y1 = std::min(float(h), ((o.y1 - originY) * 32.0f - cam.y) * cam.zoom);
                if (x1 <= x0 || y1 <= y0) continue;
                const int ix0 = int(std::lround(x0)), iy0 = int(std::lround(y0)), ix1 = int(std::lround(x1)), iy1 = int(std::lround(y1));
                if (ix1 <= ix0 || iy1 <= iy0) continue;
                const SDL_Rect sc{ix0, iy0, ix1 - ix0, iy1 - iy0};  // (edges rounded alike: rects that meet share no pixel)
                SDL_SetGPUScissor(pass, &sc);
                SDL_SetGPUBlendConstants(pass, SDL_FColor{o.alpha, o.alpha, o.alpha, o.alpha});
                SDL_DrawGPUPrimitives(pass, 3, 1, 0, 0);
                ++stats.drawCalls;
            }
            const SDL_Rect all{0, 0, int(w), int(h)};
            SDL_SetGPUScissor(pass, &all);
        }
    }

    if (!underRects.empty() && underBuf) {  // (Scene::underRects: on the terrain, under the sprites)
        SDL_BindGPUGraphicsPipeline(pass, solidPipe);
        SDL_BindGPUVertexStorageBuffers(pass, 0, &underBuf, 1);
        SolidUniforms su{};
        su.viewport[0] = float(w), su.viewport[1] = float(h);
        SDL_PushGPUVertexUniformData(cmd, 0, &su, sizeof su);
        SDL_DrawGPUPrimitives(pass, 6, uint32_t(underRects.size()), 0, 0);
        ++stats.drawCalls;
    }

    // The sprite batches of these orders; `under`: the picture under them (the backdrop), else none.
    SpriteFragUniforms fu{};
    fu.targetSize[0] = float(w), fu.targetSize[1] = float(h), fu.zoom = cam.zoom;
    fu.sdArt = artQuality() == GraphicsQuality::SD ? 1.0f : 0.0f;
    auto drawSprites = [&](int fromOrder, int toOrder, SDL_GPUTexture* under) {
        SDL_GPUGraphicsPipeline* bound = nullptr;
        for (const Batch& b : batches) {
            if (b.order < fromOrder || b.order > toOrder) continue;
            SDL_GPUGraphicsPipeline* pipe = b.order == 2 ? glowPipe : spritePipe;
            if (pipe != bound) {
                SDL_BindGPUGraphicsPipeline(pass, pipe);
                SDL_BindGPUVertexStorageBuffers(pass, 0, &instanceBuf, 1);
                SDL_PushGPUFragmentUniformData(cmd, 0, &fu, sizeof fu);
                bound = pipe;
            }
            SpriteUniforms u{};
            u.camera[0] = cam.x, u.camera[1] = cam.y, u.zoom = cam.zoom, u.firstInstance = float(b.first);
            u.viewport[0] = float(w), u.viewport[1] = float(h);
            SDL_PushGPUVertexUniformData(cmd, 0, &u, sizeof u);
            // Nearest-neighbour unless zoomed out (sprite textures have no mipmaps).
            SDL_GPUSampler* spriteSampler = cam.zoom >= 0.5f ? pointClamp : linearClamp;
            SDL_GPUTexture* second = b.warp ? b.warp : b.mask ? b.mask : blackTex;
            SDL_GPUTextureSamplerBinding tb[3] = {{b.diffuse, spriteSampler}, {second, spriteSampler}, {under ? under : blackTex, pointClamp}};
            SDL_BindGPUFragmentSamplers(pass, 0, tb, 3);
            SDL_DrawGPUPrimitives(pass, 6, b.count, 0, 0);
            ++stats.drawCalls;
        }
    };
    drawSprites(-1, 1, nullptr);
    if (bends) {
        // The picture so far goes to the target, and the sprites that bend what is under them read it there.
        SDL_EndGPURenderPass(pass);
        SDL_GPUBlitInfo blit{};
        blit.source.texture = backdrop, blit.source.w = w, blit.source.h = h;
        blit.destination.texture = target, blit.destination.w = w, blit.destination.h = h;
        blit.load_op = SDL_GPU_LOADOP_LOAD;
        blit.filter = SDL_GPU_FILTER_NEAREST;
        SDL_BlitGPUTexture(cmd, &blit);
        ct.texture = target;
        ct.load_op = SDL_GPU_LOADOP_LOAD;
        dt.load_op = SDL_GPU_LOADOP_LOAD;
        dt.store_op = SDL_GPU_STOREOP_DONT_CARE;
        pass = SDL_BeginGPURenderPass(cmd, &ct, 1, &dt);
    }
    drawSprites(3, 3, bends ? backdrop : nullptr);
    if (lit) {
        SDL_BindGPUGraphicsPipeline(pass, lightPipe);
        SDL_BindGPUVertexStorageBuffers(pass, 0, &rectBuf, 1);
        SolidUniforms lu{};
        lu.viewport[0] = float(w), lu.viewport[1] = float(h), lu.firstRect = float(rects.size() - 1);
        SDL_PushGPUVertexUniformData(cmd, 0, &lu, sizeof lu);
        SDL_DrawGPUPrimitives(pass, 6, 1, 0, 0);
        ++stats.drawCalls;
    }
    drawSprites(2, 2, nullptr);  // (the glows last: a cloak drawn after a glow in front of it would cover the glow)

    if (gradePipe && grade.count >= 1) {  // setColorGrade: the picture so far, recolored (the rects after it stay as they are)
        SDL_EndGPURenderPass(pass);
        if (!gradeSource || gradeW != w || gradeH != h) {
            if (gradeSource) SDL_ReleaseGPUTexture(device, gradeSource);
            gradeSource = createTexture(colorFormat, w, h, 1, SDL_GPU_TEXTUREUSAGE_SAMPLER);
            gradeW = w, gradeH = h;
        }
        if (gradeSource) {
            SDL_GPUCopyPass* copy = SDL_BeginGPUCopyPass(cmd);
            SDL_GPUTextureLocation from{};
            from.texture = target;
            SDL_GPUTextureLocation to{};
            to.texture = gradeSource;
            SDL_CopyGPUTextureToTexture(copy, &from, &to, w, h, 1, false);
            SDL_EndGPUCopyPass(copy);
            SDL_GPUColorTargetInfo gt{};
            gt.texture = target, gt.load_op = SDL_GPU_LOADOP_DONT_CARE, gt.store_op = SDL_GPU_STOREOP_STORE;
            SDL_GPURenderPass* gp = SDL_BeginGPURenderPass(cmd, &gt, 1, nullptr);
            SDL_BindGPUGraphicsPipeline(gp, gradePipe);
            SDL_GPUTextureSamplerBinding tb{gradeSource, pointClamp};
            SDL_BindGPUFragmentSamplers(gp, 0, &tb, 1);
            SDL_PushGPUFragmentUniformData(cmd, 0, &grade, sizeof grade);
            SDL_DrawGPUPrimitives(gp, 3, 1, 0, 0);
            SDL_EndGPURenderPass(gp);
            ++stats.drawCalls;
        }
        ct.texture = target, ct.load_op = SDL_GPU_LOADOP_LOAD;
        dt.load_op = SDL_GPU_LOADOP_CLEAR, dt.store_op = SDL_GPU_STOREOP_DONT_CARE;  // (the rects test no depth)
        pass = SDL_BeginGPURenderPass(cmd, &ct, 1, &dt);
    }

    if (rects.size() > size_t(lit)) {
        SDL_BindGPUGraphicsPipeline(pass, solidPipe);
        SDL_BindGPUVertexStorageBuffers(pass, 0, &rectBuf, 1);
        SolidUniforms u{};
        u.viewport[0] = float(w), u.viewport[1] = float(h);
        SDL_PushGPUVertexUniformData(cmd, 0, &u, sizeof u);
        SDL_DrawGPUPrimitives(pass, 6, uint32_t(rects.size() - size_t(lit)), 0, 0);
        ++stats.drawCalls;
    }
    SDL_EndGPURenderPass(pass);

    stats.imagesResident = imagesResident;
    stats.cpuMs = msSince(frameStart);
    return true;
}

bool Renderer::render(const Scene& scene) {
    Impl& r = *impl_;
    if (!r.device || !r.window) return false;
    SDL_GPUCommandBuffer* cmd = SDL_AcquireGPUCommandBuffer(r.device);
    if (!cmd) return false;
    SDL_GPUTexture* sw = nullptr;
    uint32_t w = 0, h = 0;
    if (!SDL_WaitAndAcquireGPUSwapchainTexture(cmd, r.window, &sw, &w, &h) || !sw) {
        SDL_SubmitGPUCommandBuffer(cmd);
        return false;
    }
    r.draw(cmd, sw, w, h, scene);
    SDL_SubmitGPUCommandBuffer(cmd);
    return true;
}

SDL_GPUDevice* Renderer::device() const { return impl_->device; }
SDL_GPUTextureFormat Renderer::colorFormat() const { return impl_->colorFormat; }

bool Renderer::drawTo(SDL_GPUCommandBuffer* cmd, SDL_GPUTexture* target, uint32_t width, uint32_t height, const Scene& scene) {
    Impl& r = *impl_;
    if (!r.device || !r.pipelinesReady || !cmd || !target) return false;
    return r.draw(cmd, target, width, height, scene);
}

double Renderer::renderOffscreenAndWait(const Scene& scene) {
    Impl& r = *impl_;
    if (!r.device || !r.offscreen) return -1;
    auto t0 = Clock::now();
    SDL_GPUCommandBuffer* cmd = SDL_AcquireGPUCommandBuffer(r.device);
    r.draw(cmd, r.offscreen, r.offscreenW, r.offscreenH, scene);
    SDL_GPUFence* fence = SDL_SubmitGPUCommandBufferAndAcquireFence(cmd);
    if (fence) {
        SDL_WaitForGPUFences(r.device, true, &fence, 1);
        SDL_ReleaseGPUFence(r.device, fence);
    }
    return msSince(t0);
}

bool Renderer::readOffscreen(std::vector<uint8_t>& rgba, int& width, int& height) {
    Impl& r = *impl_;
    if (!r.device || !r.offscreen) return false;
    width = r.offscreenW, height = r.offscreenH;
    uint32_t bytes = uint32_t(width) * height * 4;
    SDL_GPUTransferBufferCreateInfo ti{};
    ti.usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD;
    ti.size = bytes;
    SDL_GPUTransferBuffer* tb = SDL_CreateGPUTransferBuffer(r.device, &ti);
    if (!tb) return false;
    SDL_GPUCommandBuffer* cmd = SDL_AcquireGPUCommandBuffer(r.device);
    SDL_GPUCopyPass* copy = SDL_BeginGPUCopyPass(cmd);
    SDL_GPUTextureRegion src{};
    src.texture = r.offscreen;
    src.w = uint32_t(width), src.h = uint32_t(height), src.d = 1;
    SDL_GPUTextureTransferInfo dst{};
    dst.transfer_buffer = tb;
    SDL_DownloadFromGPUTexture(copy, &src, &dst);
    SDL_EndGPUCopyPass(copy);
    SDL_GPUFence* fence = SDL_SubmitGPUCommandBufferAndAcquireFence(cmd);
    SDL_WaitForGPUFences(r.device, true, &fence, 1);
    SDL_ReleaseGPUFence(r.device, fence);
    const uint8_t* p = static_cast<const uint8_t*>(SDL_MapGPUTransferBuffer(r.device, tb, false));
    rgba.assign(p, p + bytes);
    SDL_UnmapGPUTransferBuffer(r.device, tb);
    SDL_ReleaseGPUTransferBuffer(r.device, tb);
    return true;
}

}  // namespace stardraft::render
