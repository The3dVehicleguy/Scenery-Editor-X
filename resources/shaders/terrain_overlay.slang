/**
 * -------------------------------------------------------
 * Scenery Editor X
 * -------------------------------------------------------
 * Copyright (c) 2026 Thomas Ray
 * Copyright (c) 2026 Coalition of Freeware Developers
 * -------------------------------------------------------
 * terrain_overlay.slang
 * -------------------------------------------------------
 * Created: 24/12/2026
 * -------------------------------------------------------
 *
 * Contours, the triangles' edges and colors for elevation, slope, land class, water depth and height changes, drawn over
 * the finished picture (Renderer::Pass_TerrainOverlay). terrain_overlay.h describes the mesh, the constants and the order
 * of the fills, and holds the same constants, ramps and formulas for the panel's legend; EnvironmentTests compares them.
 *
 *   tex_depth    the g-buffer's depth (reverse-Z): what stands in front of the ground hides the overlay
 *   tex_albedo   the g-buffer's albedo, whose alpha is 0 where water was drawn over nothing solid
 *   buffer_pass  values[0]: switches, feet between contours, index contour every, opacity
 *                values[1]: contour phase (feet), elevation low (feet above the datum), 1 / elevation range, 1 / slope high (degrees)
 *                values[2]: 1 / water deep (meters), 1 / change (meters)
 *
 * The output is blended onto display-referred linear RGB with its color already scaled by alpha (premultiplied "over").
 */
import resources;
import position;

struct OverlayVertex
{
    float3 position : POSITION;
    float2 values   : TEXCOORD; // height change and water depth in meters, the depth negative on land
    float3 normal   : NORMAL;   // the triangle's own
    float3 extra    : TANGENT;  // packed land class color (negative: none), corner 0 - 2
};

struct PixelInput
{
    float4 position : SV_POSITION;
    float3 world : WORLD;
    float2 values : TEXCOORD;
    float3 corners : CORNERS;                       // the weight of each corner: 0 along the edge across from it
    nointerpolation float3 normal : NORMAL;
    nointerpolation float land_class : LAND_CLASS;
    nointerpolation float triangle_depth : TRIANGLE_DEPTH;  // one corner's water depth: its sign says water or land
};

static const uint TERRAIN_OVERLAY_CONTOURS = 1;
static const uint TERRAIN_OVERLAY_WIREFRAME = 2;
static const uint TERRAIN_OVERLAY_ELEVATION = 4;
static const uint TERRAIN_OVERLAY_SLOPE = 8;
static const uint TERRAIN_OVERLAY_LAND_CLASSES = 16;
static const uint TERRAIN_OVERLAY_WATER_DEPTH = 32;
static const uint TERRAIN_OVERLAY_CHANGES = 64;

static const float TERRAIN_OVERLAY_METERS_PER_FOOT = 0.3048;
static const float TERRAIN_OVERLAY_EARTH_RADIUS = 6371008.8;
static const float TERRAIN_OVERLAY_LEAST_CHANGE = 0.01;

static const float TERRAIN_OVERLAY_CONTOUR_HALF_WIDTH = 0.75;
static const float TERRAIN_OVERLAY_INDEX_HALF_WIDTH = 1.5;
static const float TERRAIN_OVERLAY_WIRE_HALF_WIDTH = 0.4;
static const float TERRAIN_OVERLAY_LINE_EDGE = 1.0;
static const float TERRAIN_OVERLAY_FADE_GONE = 4.0;
static const float TERRAIN_OVERLAY_FADE_FULL = 10.0;
static const float TERRAIN_OVERLAY_LEVEL_GONE = 0.0002;
static const float TERRAIN_OVERLAY_LEVEL_FULL = 0.0004;

static const float TERRAIN_OVERLAY_CONTOUR_OPACITY = 0.9;
static const float TERRAIN_OVERLAY_CONTOUR_EDGE_OPACITY = 0.4;
static const float TERRAIN_OVERLAY_WIRE_OPACITY = 0.8;
static const float TERRAIN_OVERLAY_WIRE_EDGE_OPACITY = 0.35;

static const float TERRAIN_OVERLAY_BASE_FEET = 1.0;
static const float TERRAIN_OVERLAY_DISTANCE_SHARE = 0.001;
static const float TERRAIN_OVERLAY_CLEARANCE_FEET = 0.25;
static const float TERRAIN_OVERLAY_WATER_CLEARANCE_FEET = 6.0;
static const float TERRAIN_OVERLAY_LEAST_FACING = 0.01;
static const float TERRAIN_OVERLAY_BACK_FEET = 0.1;
static const float TERRAIN_OVERLAY_BACK_DISTANCE_SHARE = 0.0002;

// Colors as shown on screen (sRGB)
static const float3 TERRAIN_OVERLAY_CONTOUR_COLOR = float3(0.13, 0.08, 0.04);
static const float3 TERRAIN_OVERLAY_CONTOUR_EDGE_COLOR = float3(1.0, 0.98, 0.92);
static const float3 TERRAIN_OVERLAY_WIRE_COLOR = float3(0.8, 0.95, 1.0);
static const float3 TERRAIN_OVERLAY_WIRE_EDGE_COLOR = float3(0.03, 0.08, 0.13);

static const float3 TERRAIN_OVERLAY_ELEVATION_RAMP[6] = {
    float3(0.06, 0.20, 0.30),
    float3(0.10, 0.40, 0.35),
    float3(0.38, 0.56, 0.26),
    float3(0.80, 0.68, 0.30),
    float3(0.93, 0.78, 0.64),
    float3(0.99, 0.97, 0.95),
};
static const float3 TERRAIN_OVERLAY_SLOPE_RAMP[3] = {
    float3(0.16, 0.70, 0.55),
    float3(0.98, 0.87, 0.27),
    float3(0.60, 0.04, 0.10),
};
static const float3 TERRAIN_OVERLAY_WATER_RAMP[3] = {
    float3(0.76, 0.92, 0.97),
    float3(0.29, 0.61, 0.85),
    float3(0.03, 0.16, 0.40),
};
static const float3 TERRAIN_OVERLAY_LOWERED_RAMP[3] = {
    float3(0.70, 0.86, 0.98),
    float3(0.27, 0.58, 0.87),
    float3(0.03, 0.22, 0.53),
};
static const float3 TERRAIN_OVERLAY_RAISED_RAMP[3] = {
    float3(1.00, 0.86, 0.62),
    float3(0.95, 0.55, 0.13),
    float3(0.58, 0.22, 0.01),
};

/* @brief A ramp's color (sRGB) for 0 - 1: GetRampColor(). */
float3 ramp_color<let N : int>(float3 stops[N], float value)
{
    const float place = saturate(value) * float(N - 1);
    const int first = min(int(place), N - 2);
    return lerp(stops[first], stops[first + 1], place - float(first));
}

/* @brief Linear light of a color as shown on screen; the exact sRGB curve, since the swapchain applies its inverse. */
float3 decode_srgb(float3 color)
{
    return select(color <= 0.04045, color / 12.92, pow((color + 0.055) / 1.055, 2.4));
}

/* @brief Puts a color (sRGB) over what the overlay has at this pixel so far (premultiplied linear). */
void put_over(inout float4 overlay, float3 color, float alpha)
{
    overlay = float4(decode_srgb(color) * alpha, alpha) + overlay * (1.0 - alpha);
}

/* @brief How strongly a pixel shows a line's core (x) and the edge around it (y): GetTerrainOverlayLine(). */
float2 line_strength(float distance_pixels, float half_width, float spacing_pixels)
{
    const float strength = saturate((spacing_pixels - TERRAIN_OVERLAY_FADE_GONE) / (TERRAIN_OVERLAY_FADE_FULL - TERRAIN_OVERLAY_FADE_GONE));
    return saturate(half_width + float2(0.0, TERRAIN_OVERLAY_LINE_EDGE) + 0.5 - distance_pixels) * strength;
}

/* @brief The contour a pixel of land shows, core and edge: GetTerrainOverlayContour(). */
float2 contour_strength(float height_feet, float feet_per_pixel, float slope)
{
    const float interval = buffer_pass.values[0].y;
    const float every = buffer_pass.values[0].z;
    const float level = (height_feet + buffer_pass.values[1].x) / interval;
    const float nearest = round(level);
    const float per_pixel = max(feet_per_pixel, 1.0e-6);
    const bool index = every > 0.0 && abs(nearest / every - round(nearest / every)) * every < 0.5;
    const float2 strength = line_strength(abs(level - nearest) * interval / per_pixel,
        index ? TERRAIN_OVERLAY_INDEX_HALF_WIDTH : TERRAIN_OVERLAY_CONTOUR_HALF_WIDTH, interval * (index ? every : 1.0) / per_pixel);
    return strength * saturate((slope - TERRAIN_OVERLAY_LEVEL_GONE) / (TERRAIN_OVERLAY_LEVEL_FULL - TERRAIN_OVERLAY_LEVEL_GONE));
}

/* @brief How far behind the scene's surface the ground may lie and still be drawn, meters: GetTerrainOverlayAllowance(). */
float allowance(float distance, float facing, bool water)
{
    if (facing <= 0.0)
        return TERRAIN_OVERLAY_BACK_FEET * TERRAIN_OVERLAY_METERS_PER_FOOT + TERRAIN_OVERLAY_BACK_DISTANCE_SHARE * distance;
    const float clearance = (water ? TERRAIN_OVERLAY_WATER_CLEARANCE_FEET : TERRAIN_OVERLAY_CLEARANCE_FEET) / max(facing, TERRAIN_OVERLAY_LEAST_FACING);
    return (TERRAIN_OVERLAY_BASE_FEET + clearance) * TERRAIN_OVERLAY_METERS_PER_FOOT + TERRAIN_OVERLAY_DISTANCE_SHARE * distance;
}

/* @brief Whether something in the scene stands in front of the ground at this pixel. */
bool is_hidden(PixelInput input)
{
    const int3 pixel = int3(int2(input.position.xy * get_resolution_scale()), 0);
    const float scene_depth = tex_depth.Load(pixel).r;
    if (scene_depth <= input.position.z)
        return false; // Reverse-Z: the scene is as far or farther here, or it is the sky (0)

    const float3 scene = get_position(scene_depth, input.position.xy / get_resolution_render());
    const float3 to_camera = get_camera_position() - input.world;
    const float distance = length(to_camera);
    const float facing = dot(input.normal, to_camera) / max(distance, 1.0e-4);
    const bool water = input.triangle_depth >= 0.0 && tex_albedo.Load(pixel).a <= 0.0;
    return length(input.world - scene) > allowance(distance, facing, water);
}

[shader("vertex")]
PixelInput main_vs(OverlayVertex input)
{
    PixelInput output;
    output.position = mul(float4(input.position, 1.0), get_view_projection_matrix());
    output.world = input.position;
    output.values = input.values;
    output.corners = float3(input.extra.y < 0.5 ? 1.0 : 0.0, input.extra.y >= 0.5 && input.extra.y < 1.5 ? 1.0 : 0.0, input.extra.y >= 1.5 ? 1.0 : 0.0);
    output.normal = input.normal;
    output.land_class = input.extra.x;
    output.triangle_depth = input.values.y;
    return output;
}

[shader("fragment")]
float4 main_frag(PixelInput input) : SV_TARGET
{
    // Height above the datum, the earth's curve included: linear in the triangle but for that curve. Its derivatives and
    // the corners' come before any branch, where every pixel of a quad still takes part.
    const float height_feet = (input.world.y + dot(input.world.xz, input.world.xz) / (2.0 * TERRAIN_OVERLAY_EARTH_RADIUS)) / TERRAIN_OVERLAY_METERS_PER_FOOT;
    const float feet_per_pixel = length(float2(ddx(height_feet), ddy(height_feet)));
    const float3 corners_x = ddx(input.corners);
    const float3 corners_y = ddy(input.corners);

    if (is_hidden(input))
        discard;

    const uint switches = uint(buffer_pass.values[0].x + 0.5);
    const float opacity = buffer_pass.values[0].w;
    const bool water = input.triangle_depth >= 0.0;
    float4 overlay = 0.0;

    if (!water && (switches & TERRAIN_OVERLAY_ELEVATION) != 0)
        put_over(overlay, ramp_color(TERRAIN_OVERLAY_ELEVATION_RAMP, (height_feet - buffer_pass.values[1].y) * buffer_pass.values[1].z), opacity);
    if (!water && (switches & TERRAIN_OVERLAY_SLOPE) != 0)
        put_over(overlay, ramp_color(TERRAIN_OVERLAY_SLOPE_RAMP, degrees(atan2(length(input.normal.xz), input.normal.y)) * buffer_pass.values[1].w), opacity);
    if (input.land_class >= 0.0 && (switches & TERRAIN_OVERLAY_LAND_CLASSES) != 0)
    {
        const uint packed = uint(input.land_class + 0.5);
        put_over(overlay, float3(packed >> 16, (packed >> 8) & 255, packed & 255) / 255.0, opacity);
    }
    if (water && (switches & TERRAIN_OVERLAY_WATER_DEPTH) != 0)
        put_over(overlay, ramp_color(TERRAIN_OVERLAY_WATER_RAMP, input.values.y * buffer_pass.values[2].x), opacity);
    if (abs(input.values.x) > TERRAIN_OVERLAY_LEAST_CHANGE && (switches & TERRAIN_OVERLAY_CHANGES) != 0)
    {
        const float change = input.values.x * buffer_pass.values[2].y;
        put_over(overlay, change < 0.0 ? ramp_color(TERRAIN_OVERLAY_LOWERED_RAMP, -change) : ramp_color(TERRAIN_OVERLAY_RAISED_RAMP, change), opacity);
    }

    if (!water && (switches & TERRAIN_OVERLAY_CONTOURS) != 0)
    {
        // The slope against sea level: the triangle's own in the scene and the fall of the scene's plane from it
        const float slope = length(input.world.xz / TERRAIN_OVERLAY_EARTH_RADIUS - input.normal.xz / max(input.normal.y, 1.0e-4));
        const float2 strength = contour_strength(height_feet, feet_per_pixel, slope);
        put_over(overlay, TERRAIN_OVERLAY_CONTOUR_EDGE_COLOR, strength.y * TERRAIN_OVERLAY_CONTOUR_EDGE_OPACITY);
        put_over(overlay, TERRAIN_OVERLAY_CONTOUR_COLOR, strength.x * TERRAIN_OVERLAY_CONTOUR_OPACITY);
    }
    if ((switches & TERRAIN_OVERLAY_WIREFRAME) != 0)
    {
        // A corner's weight falls from 1 to 0 over the triangle's height above the opposite edge: that height in pixels
        const float3 heights = 1.0 / max(sqrt(corners_x * corners_x + corners_y * corners_y), 1.0e-6);
        const float3 to_edges = input.corners * heights;
        const float2 strength = line_strength(min(to_edges.x, min(to_edges.y, to_edges.z)), TERRAIN_OVERLAY_WIRE_HALF_WIDTH, min(heights.x, min(heights.y, heights.z)));
        put_over(overlay, TERRAIN_OVERLAY_WIRE_EDGE_COLOR, strength.y * TERRAIN_OVERLAY_WIRE_EDGE_OPACITY);
        put_over(overlay, TERRAIN_OVERLAY_WIRE_COLOR, strength.x * TERRAIN_OVERLAY_WIRE_OPACITY);
    }

    if (overlay.a <= 0.0)
        discard;
    return overlay;
}
