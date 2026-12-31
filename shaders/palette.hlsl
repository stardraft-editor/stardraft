// The SD tiles in a palette's colors: the palette indices of the atlas's texels (8 bit) into the RGBA atlas that the
// terrain samples. Drawn again when the colors of water and lava move on (palette cycling); the mipmaps follow it.

struct VSOut {
    float4 pos : SV_Position;
};

VSOut VSMain(uint id : SV_VertexID) {
    float2 uv = float2((id << 1) & 2, id & 2);
    VSOut o;
    o.pos = float4(uv * float2(2, -2) + float2(-1, 1), 0, 1);
    return o;
}

cbuffer PaletteUniforms : register(b0, space3) {
    float4 colors[256];
};

Texture2D<uint> indices : register(t0, space2);
SamplerState indicesSampler : register(s0, space2);

float4 PSMain(VSOut i) : SV_Target { return colors[indices.Load(int3(i.pos.xy, 0)) & 255]; }
