// Whole-map terrain in one draw: a full-screen triangle; each pixel finds its map tile, reads the
// tile's megatile index from a 16-bit texture and samples that megatile from the atlas.
// Moving water and lava in HD art (docs/dev/notes/moving-water.md): the pixels of a liquid (a mask of each megatile)
// show the terrain of a place near them, and the ripples' normal maps (or the heat's noise) say which place.
// Register spaces follow SDL3 GPU's D3D12 conventions (fragment: textures/samplers space2, uniforms space3).

struct VSOut {
    float4 pos : SV_Position;
    float2 uv : TEXCOORD0;
};

VSOut VSMain(uint id : SV_VertexID) {
    float2 uv = float2((id << 1) & 2, id & 2);
    VSOut o;
    o.pos = float4(uv * float2(2, -2) + float2(-1, 1), 0, 1);
    o.uv = uv;
    return o;
}

cbuffer TerrainUniforms : register(b0, space3) {
    float2 camera;     // map pixel at the screen's top-left
    float zoom;        // screen pixels per map pixel
    float maxLod;      // the atlas's last mip level that keeps each megatile apart (0 without mips)
    float2 viewport;   // screen size in pixels
    float2 mapTiles;   // map size in tiles
    float2 atlasSize;  // atlas size in texels
    float tileTexels;  // texels per megatile in the atlas
    float atlasCols;   // megatiles per atlas row
    // The liquids (all 0: the terrain stands still).
    float effect;         // 0 none, 1 water, 2 heat (lava)
    float fade;           // from the ripples' frame to their next one
    float2 bend;          // the most that a pixel moves, map pixels
    float4 layers;        // the large ripples' two frames, the small ones'
    float2 largeOffset;   // the ripples' place: added to their texture coordinates (heat: the noise's)
    float2 smallOffset;
    float largeSize;      // map pixels that one large picture covers (heat: the noise)
    float smallSize;
    float glint;          // how much the ripples lighten and darken the water
    float phase;          // heat: the angle of the swing
    float2 maskSize;      // the mask atlas's size in texels
    float maskTexels;     // texels per megatile in it
    float maskCols;       // masks per row of it
};

Texture2D<uint> tileIndex : register(t0, space2);
SamplerState tileSampler : register(s0, space2);
Texture2D atlas : register(t1, space2);
SamplerState atlasSampler : register(s1, space2);
Texture2D<uint> maskIndex : register(t2, space2);  // the megatile's mask, 256 a row (0xFFFF: no liquid)
SamplerState maskIndexSampler : register(s2, space2);
Texture2D maskAtlas : register(t3, space2);
SamplerState maskSampler : register(s3, space2);
Texture2D smoothAtlas : register(t4, space2);  // the atlas again, with a filter: a bent pixel is between texels
SamplerState smoothSampler : register(s4, space2);
Texture2DArray ripplesLarge : register(t5, space2);  // (heat: the noise, one layer)
SamplerState ripplesLargeSampler : register(s5, space2);
Texture2DArray ripplesSmall : register(t6, space2);
SamplerState ripplesSmallSampler : register(s6, space2);

// The megatile at a map pixel; 0xFFFF: no such tile, or none here.
uint megaAt(float2 world) {
    float2 tile = floor(world / 32.0);
    if (any(tile < 0) || any(tile >= mapTiles)) return 0xFFFF;
    return tileIndex.Load(int3(tile, 0));
}

float2 cellUv(uint index, float columns, float2 local, float texels, float2 size) {
    uint cols = (uint)columns;
    return (float2(index % cols, index / cols) + local) * texels / size;
}

// Where the megatile's texel for a map pixel is in the atlas.
float2 atlasUv(uint mega, float2 world, float lod) {
    // Stay half a texel of the coarser mip level that is read inside the megatile, so filtering never
    // reads a neighbour in the atlas. With half a level-0 texel only, zoomed-out views showed the tile grid.
    float margin = 0.5 * exp2(ceil(lod)) / tileTexels;
    float2 local = clamp(world / 32.0 - floor(world / 32.0), margin, 1.0 - margin);
    return cellUv(mega, atlasCols, local, tileTexels, atlasSize);
}

// How much of a liquid is at a map pixel (0 to 1).
float maskAt(uint mega, float2 world) {
    if (mega == 0xFFFF) return 0;
    uint mask = maskIndex.Load(int3(mega & 255, mega >> 8, 0));
    if (mask == 0xFFFF) return 0;
    float margin = 0.5 / maskTexels;
    float2 local = clamp(world / 32.0 - floor(world / 32.0), margin, 1.0 - margin);
    return maskAtlas.SampleLevel(maskSampler, cellUv(mask, maskCols, local, maskTexels, maskSize), 0).r;
}

// The place in a texture that repeats over the map each `size` map pixels: the game draws them upside down.
float2 overMap(float2 world, float size, float2 offset) { return float2(world.x, -world.y) / size + offset; }

float3 rippleAt(Texture2DArray t, SamplerState s, float2 uv, float2 frames) {
    float3 a = t.SampleLevel(s, float3(uv, frames.x), 0).rgb;
    float3 b = t.SampleLevel(s, float3(uv, frames.y), 0).rgb;
    return lerp(a, b, fade) * 2.0 - 1.0;
}

float3 waterColor(float3 still, float mask, float2 world, float lod) {
    float3 large = rippleAt(ripplesLarge, ripplesLargeSampler, overMap(world, largeSize, largeOffset), layers.xy);
    float3 small = rippleAt(ripplesSmall, ripplesSmallSampler, overMap(world, smallSize, smallOffset), layers.zw) * 0.6;
    float3 n = normalize(float3((large.xy + small.xy) * 0.6, large.z));
    float2 there = world + float2(n.x, -n.y) * bend;
    uint mega = megaAt(there);
    float both = min(mask, maskAt(mega, there));
    float3 color = still;
    if (both > 0) color = lerp(still, smoothAtlas.SampleLevel(smoothSampler, atlasUv(mega, there, lod), lod).rgb, both);
    // The light on the ripples. Flat water ((0, 0, 1): a third) keeps its color.
    return color + ((n.x * 1.2 + n.y + n.z) / 3.0 - 1.0 / 3.0) * glint * mask;
}

float3 heatColor(float3 still, float2 world, float lod) {
    float2 noise = ripplesLarge.SampleLevel(ripplesLargeSampler, float3(overMap(world, largeSize, largeOffset), 0), 0).rg;
    float2 there = world + float2(cos(noise.x * 3.14 + phase), sin(noise.y * 3.14 + phase)) * bend;
    uint mega = megaAt(there);
    float mask = maskAt(mega, there);
    if (mask <= 0) return still;
    float3 color = smoothAtlas.SampleLevel(smoothSampler, atlasUv(mega, there, lod), lod).rgb;
    if (color.r <= 0.2) return still;  // (only what glows)
    return lerp(still, color, min(color.r * 2.4, 1.0) * mask);
}

float4 PSMain(VSOut i) : SV_Target {
    float2 world = camera + i.uv * viewport / zoom;
    float2 tile = floor(world / 32.0);
    if (any(tile < 0) || any(tile >= mapTiles)) return float4(0.07, 0.07, 0.08, 1);
    uint mega = tileIndex.Load(int3(tile, 0));
    if (mega == 0xFFFF) return float4(0.5, 0, 0.5, 1);
    // Mip level from the on-screen footprint (only the 32 px atlases have mips; HD clamps to level 0).
    float lod = clamp(log2(max(tileTexels / (32.0 * zoom), 1e-4)), 0, maxLod);
    float3 color = atlas.SampleLevel(atlasSampler, atlasUv(mega, world, lod), lod).rgb;
    if (effect > 0) {
        float mask = maskAt(mega, world);
        if (mask > 0) color = effect < 1.5 ? waterColor(color, mask, world, lod) : heatColor(color, world, lod);
    }
    return float4(color, 1);
}
