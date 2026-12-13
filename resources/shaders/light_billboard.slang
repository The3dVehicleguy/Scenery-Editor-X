/**
 * -------------------------------------------------------
 * Scenery Editor X
 * -------------------------------------------------------
 * Copyright (c) 2026 Thomas Ray
 * Copyright (c) 2026 Coalition of Freeware Developers
 * -------------------------------------------------------
 * light_billboard.slang
 * -------------------------------------------------------
 * Camera-facing light sprites added onto the composed frame (Renderer::Pass_Light_Billboards).
 *
 * The CPU writes six vertices per sprite in the PositionUvNormalTangent layout:
 *   position - sprite center (world)
 *   uv       - texture coordinate of this corner
 *   normal   - linear HDR color, brightness included
 *   tangent  - x: corner x (+-1) scaled by (1 + 2 * code), y: corner y (+-1), z: half size
 * code = mode + 2 * flags. Mode 0 tints the texel's color, 1 weights it by alpha (sprites cut from a color texture).
 * Flag 1: the texture is in an sRGB format (lights.txt's, with mips averaged in linear light), so its samples are
 * linear already. Flag 2: one of X-Plane 12's photometric sprites (XPlane::PHOTOMETRIC_BILLBOARD_LAYERS): the color is
 * in cd/m^2 and the half size in pixels, so it keeps its size on screen; the others are BILLBOARD_NITS per unit of
 * color and meters wide, at least min_radius_pixels.
 * -------------------------------------------------------
 */
import resources;
import color;
import environment_lighting;

struct BillboardVertex
{
    float3 position : POSITION;
    float2 uv       : TEXCOORD;
    float3 normal   : NORMAL;
    float3 tangent  : TANGENT;
};

struct PixelInput
{
    float4 position : SV_POSITION;
    float2 uv : TEXCOORD;
    nointerpolation float3 color : COLOR;
    nointerpolation uint mode : MODE;
    nointerpolation uint flags : FLAGS;
    nointerpolation float3 world : WORLD;	// the sprite's centre, for the air between it and the camera
};

static const float min_radius_pixels = 1.5f; // far lights stay a few pixels wide
static const float BILLBOARD_NITS = 10.0f;      // luminance of a sprite of brightness 1 for lights without candela (ASSUMPTION)
static const uint BILLBOARD_FLAG_LINEAR_TEXTURE = 1;
static const uint BILLBOARD_FLAG_PHOTOMETRIC = 2;
// how far a photometric sprite comes forward of its light: X-Plane 12 moves it 0.1 m plus up to 1 m along its beam
static const float photometric_pull = 1.1f;
// lights.txt cells are 64 texels: up to mip 4 (4 x 4 texels a cell) a far sprite reads only its own cell
static const float max_cell_lod = 4.0f;

[shader("vertex")]
PixelInput main_vs(BillboardVertex input)
{
    const uint code = (uint)round((abs(input.tangent.x) - 1.0f) * 0.5f);
    const uint mode = code % 2;
    const uint flags = code / 2;
    const bool photometric = (flags & BILLBOARD_FLAG_PHOTOMETRIC) != 0;
    float2 corner = float2(sign(input.tangent.x), input.tangent.y);

    matrix projection = get_projection_matrix();
    float2 scale = float2(abs(projection[0][0]), abs(projection[1][1]));
    const float pixel_ndc = 2.0f / max(get_resolution_render().y, 1.0f);
    float3 center = input.position;
    float3 to_camera = get_camera_position() - center;
    float distance = length(to_camera);

    // half size in meters: photometric sprites are given in pixels at the light's depth
    float radius = input.tangent.z;
    float pull = min(radius, distance * 0.5f);
    if (photometric)
    {
        const float4 light_clip = mul(float4(center, 1.0f), get_view_projection_matrix());
        radius *= pixel_ndc * max(abs(light_clip.w), 1e-4f) / max(scale.y, 1e-6f);
        pull = min(photometric_pull, distance * 0.5f);
    }

    // pull the sprite towards the camera so the fixture it sits on doesn't cut it in half
    center += to_camera / max(distance, 1e-4f) * pull;

    // expand in clip space: offsetting clip xy by the projection scale is a view-space offset before the divide
    float4 clip = mul(float4(center, 1.0f), get_view_projection_matrix());
    float w = max(abs(clip.w), 1e-4f);
    float grow = 1.0f;
    if (!photometric)
    {
        // far lights widen to a few pixels, spreading their light rather than brightening
        float radius_ndc = radius * scale.y / w;
        grow = max(1.0f, pixel_ndc * min_radius_pixels / max(radius_ndc, 1e-6f));
    }
    clip.xy += corner * radius * grow * scale;

    PixelInput output;
    output.position = clip;
    output.uv = input.uv;
    output.mode = mode;
    output.flags = flags;
    output.color = input.normal / grow;
    output.world = input.position;
    return output;
}

[shader("fragment")]
float4 main_frag(PixelInput input) : SV_TARGET
{
    // Filtered to the sprite's size on screen: a far sprite's few pixels average its cell's light instead of picking
    // texels out of its core
    const SamplerState filter = samplers[sampler_trilinear_clamp];
    const float lod = min(tex.CalculateLevelOfDetail(filter, input.uv), max_cell_lod);
    float4 texel = tex.SampleLevel(filter, input.uv, lod);
    float3 rgb = (input.flags & BILLBOARD_FLAG_LINEAR_TEXTURE) != 0 ? texel.rgb : srgb_to_linear(texel.rgb);

    float3 result = input.color * rgb;
    if (input.mode == 1)
        result *= texel.a;

    // Luminance (photometric sprites carry theirs; a sprite of brightness 1 is otherwise BILLBOARD_NITS), pre-exposed like
    // the rest of the frame, dimmed by the air between (additive: the frame behind already has the in-scattering)
    const float nits = (input.flags & BILLBOARD_FLAG_PHOTOMETRIC) != 0 ? 1.0f : BILLBOARD_NITS;
    const float2 screen_uv = input.position.xy / get_resolution_render();
    const float3 air = xp_aerial_transmittance(screen_uv, length(input.world - get_camera_position()));
    return float4(max(result, 0.0f) * air * nits * get_pre_exposure(), 0.0f); // additive
}
