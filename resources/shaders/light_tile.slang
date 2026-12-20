/**
 * -------------------------------------------------------
 * Scenery Editor X
 * -------------------------------------------------------
 * Copyright (c) 2026 Thomas Ray
 * Copyright (c) 2026 Coalition of Freeware Developers
 * -------------------------------------------------------
 * Permission is hereby granted, free of charge, to any person obtaining a
 * copy of this software and associated documentation files (the "Software"),
 * to deal in the Software without restriction, including without limitation
 * the rights to use, copy, modify, merge, publish, distribute, sublicense,
 * and/or sell copies of the Software, and to permit persons to whom the
 * Software is furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 * -------------------------------------------------------
 * light_tile.slang
 * -------------------------------------------------------
 * Created: 13/12/2026
 * -------------------------------------------------------
 *
 * Tiled lights (plan Phase 14, TASK-088; XP12: light_transform, light_tile): the lights the light pass reads per 16 x 16
 * pixel tile instead of looping over every light for every pixel. The light table holds the global lights first, then
 * the tiled ones (point and spot lights without shadows), nearest the camera first (Renderer::UpdateLights). Two passes:
 *
 *   LIGHT_CULL   one group of 256 threads: every tiled light's bounding sphere (a ball of its range; a spot light's
 *                cone and cap, renderer/light_tiles.h GetLightTileBounds) against the view's four side planes, those in
 *                view written to the buffer's cull list and counted in its header
 *   (default)    one group per tile: the nearest and farthest surface of the tile's pixels from the depth buffer (sky left
 *                out), the range cut in two depth slices halfway, each slice shrunk to the pixels in it; the cull list's
 *                spheres against the tile's side planes and each slice's depth range, marked per slice in two masks
 *                indexed by light; the masks written out near-only, both, far-only, each in table order, as the tile's
 *                list of up to LIGHT_TILE_MAX_LIGHTS (light_tile_common.slang has the layout)
 *
 * Marking masks by light index keeps each tile's list in table order whatever order the threads run in, so the lights
 * a full tile leaves out don't change from frame to frame.
 *
 * Resources:
 *   tex_depth       the g-buffer depth (reverse-Z; 0 is the sky)
 *   light_tiles     the tile buffer (light_tile_common.slang)
 *   pass_get_f4_value(): x, y the light pass's width and height, z the first tiled light, w the lights in the table
 */

import resources;
import position;
import light_tile_common;

static const uint TILE_THREADS = LIGHT_TILE_SIZE * LIGHT_TILE_SIZE;
static const float LIGHT_TILE_FLT_MAX = 3.402823466e+38f;

// Reverse-Z depths at which the corners of a tile are unprojected. Each side plane holds the two rays through a pair of
// corner pixels (through the eye, or parallel to the view axis in an orthographic view), and any two depths inside the
// view volume put two points on the same ray, so the planes don't depend on these values or on the camera's near and
// far planes: DEPTH_FAR only sets how far apart the points are, for precision. With an infinite reverse-Z projection
// it is the near plane x 1000 (100 m out for a 0.1 m near plane); with a finite far plane, a point just in front of it.
static const float DEPTH_NEAR = 1.0f;
static const float DEPTH_FAR = 0.001f;

float3 world_at(float2 pixel, float depth, float2 resolution)
{
    return get_position(depth, (pixel / resolution) / get_resolution_scale());
}

// The plane through a, b and c, facing the side inside lies on (xyz normal, w offset: dot(n, p) + w >= 0 inside)
float4 plane_through(float3 a, float3 b, float3 c, float3 inside)
{
    float3 n = cross(b - a, c - a);
    const float len = length(n);
    n = len > 0.0f ? n / len : float3(0.0f, 0.0f, 0.0f);
    float d = -dot(n, a);
    if (dot(n, inside) + d < 0.0f)
    {
        n = -n;
        d = -d;
    }
    return float4(n, d);
}

// Side plane i (0..3) of the view volume through the pixel rectangle [lo, hi]: the one through corners i and i + 1
float4 side_plane(float2 lo, float2 hi, float2 resolution, uint i)
{
    const float2 corners[4] = { lo, float2(hi.x, lo.y), hi, float2(lo.x, hi.y) };
    const uint j = (i + 1) % 4;
    const float3 near_point = world_at(corners[i], DEPTH_NEAR, resolution);
    const float3 far_i = world_at(corners[i], DEPTH_FAR, resolution);
    const float3 far_j = world_at(corners[j], DEPTH_FAR, resolution);
    const float3 inside = world_at(0.5f * (lo + hi), DEPTH_FAR, resolution);
    return plane_through(near_point, far_i, far_j, inside);
}

// The group's side planes, made once by its first four threads (each unprojects four points) rather than by every thread
groupshared float4 gs_planes[4];

bool sphere_inside(float4 sphere, float4 planes[4])
{
    [unroll]
    for (uint i = 0; i < 4; ++i)
    {
        if (dot(planes[i].xyz, sphere.xyz) + planes[i].w < -sphere.w)
            return false;
    }
    return true;
}

#if defined(LIGHT_CULL)

groupshared uint gs_in_view;

static const float PI_HALF_TILE = 1.57079632679f;

// What a light can reach as a sphere (renderer/light_tiles.h GetLightTileBounds; EnvironmentTests [lights] checks these
// lines against it as written)
float4 light_tile_bounds(uint index)
{
    const LightParameters light = get_light_parameters(index);
    const float3 position = light.position;
    const float range = light.range;
    const bool spot = (light.flags & (1u << 2)) != 0;
    if (spot)
    {
        const float angle = light.angle;
        if (angle < PI_HALF_TILE)
        {
            const float3 direction = normalize(light.direction);
            if (angle >= PI_HALF_TILE * 0.5f)
                return float4(position + direction * (range * cos(angle)), range * sin(angle));
            const float offset = range / (2.0f * cos(angle));
            return float4(position + direction * offset, offset);
        }
    }
    return float4(position, range);
}


[shader("compute")]
[numthreads(256, 1, 1)]
void main_comp(uint local_index : SV_GroupIndex)
{
    const float4 params = pass_get_f4_value();
    const float2 resolution = max(params.xy, float2(1.0f, 1.0f));
    const uint first = uint(params.z + 0.5f);
    const uint end = min(uint(params.w + 0.5f), first + LIGHT_TILE_MAX_TILED);

    if (local_index == 0)
        gs_in_view = 0;
    if (local_index < 4)
        gs_planes[local_index] = side_plane(float2(0.0f, 0.0f), resolution, resolution, local_index);
    GroupMemoryBarrierWithGroupSync();

    float4 planes[4];
    [unroll]
    for (uint i = 0; i < 4; ++i)
        planes[i] = gs_planes[i];

    for (uint index = first + local_index; index < end; index += 256)
    {
        const float4 sphere = light_tile_bounds(index);
        if (!(sphere.w > 0.0f) || !sphere_inside(sphere, planes) || light_tile_view_depth(sphere.xyz) + sphere.w <= 0.0f)
            continue;

        uint slot;
        InterlockedAdd(gs_in_view, 1u, slot);
        const uint entry = LIGHT_TILE_HEADER_WORDS + slot * LIGHT_TILE_CULL_WORDS;
        light_tiles[entry + 0] = asuint(sphere.x);
        light_tiles[entry + 1] = asuint(sphere.y);
        light_tiles[entry + 2] = asuint(sphere.z);
        light_tiles[entry + 3] = asuint(sphere.w);
        light_tiles[entry + 4] = index;
    }

    GroupMemoryBarrierWithGroupSync();
    if (local_index == 0)
        light_tiles[0] = gs_in_view;
}

#else

static const uint MASK_WORDS = LIGHT_TILE_MAX_TILED / 32;
static const uint WORDS_PER_THREAD = MASK_WORDS / TILE_THREADS;

groupshared uint gs_depth_min;
groupshared uint gs_depth_max;
groupshared uint gs_near_max;
groupshared uint gs_far_min;
groupshared uint gs_mask_near[MASK_WORDS];
groupshared uint gs_mask_far[MASK_WORDS];
groupshared uint3 gs_scan[TILE_THREADS];
groupshared uint gs_list[LIGHT_TILE_MAX_LIGHTS];

// Does a sphere at view depth z with radius r reach the slice [lo, hi]? Widened a little, so a pixel the light pass
// puts on the other side of the split by a rounding difference still finds its lights.
bool reaches_slice(float z, float r, float lo, float hi)
{
    const float margin = 0.01f + 0.001f * hi;
    return z + r >= lo - margin && z - r <= hi + margin;
}

// Writes the lights of a mask word (table indices base + bit) to the list from slot on, up to the cap
void write_lights(uint bits, uint base, inout uint slot)
{
    while (bits != 0)
    {
        const uint bit = firstbitlow(bits);
        bits &= bits - 1;
        if (slot < LIGHT_TILE_MAX_LIGHTS)
            gs_list[slot] = base + bit;
        ++slot;
    }
}

[shader("compute")]
[numthreads(LIGHT_TILE_SIZE, LIGHT_TILE_SIZE, 1)]
void main_comp(uint3 group_id : SV_GroupID, uint3 local_id : SV_GroupThreadID, uint local_index : SV_GroupIndex)
{
    const float4 params = pass_get_f4_value();
    const float2 resolution = max(params.xy, float2(1.0f, 1.0f));
    const uint first = uint(params.z + 0.5f);
    const uint record = light_tile_record(group_id.xy * LIGHT_TILE_SIZE, uint(resolution.x));

    if (local_index == 0)
    {
        gs_depth_min = asuint(LIGHT_TILE_FLT_MAX);
        gs_depth_max = 0;
        gs_near_max = 0;
        gs_far_min = asuint(LIGHT_TILE_FLT_MAX);
    }
    for (uint w = local_index; w < MASK_WORDS; w += TILE_THREADS)
    {
        gs_mask_near[w] = 0;
        gs_mask_far[w] = 0;
    }
    GroupMemoryBarrierWithGroupSync();

    // (1) The nearest and farthest surface in the tile (positive floats keep their order as uints)
    const uint2 pixel = group_id.xy * LIGHT_TILE_SIZE + local_id.xy;
    float view_depth = -1.0f;
    if (all(pixel < uint2(resolution)))
    {
        const float2 uv = (float2(pixel) + 0.5f) / resolution;
        const float depth = tex_depth.SampleLevel(samplers[sampler_point_clamp], uv, 0).r;
        if (depth > 0.0f)
        {
            view_depth = max(light_tile_view_depth(get_position(depth, uv / get_resolution_scale())), 0.0f);
            InterlockedMin(gs_depth_min, asuint(view_depth));
            InterlockedMax(gs_depth_max, asuint(view_depth));
        }
    }
    GroupMemoryBarrierWithGroupSync();

    if (gs_depth_min == asuint(LIGHT_TILE_FLT_MAX))
    {
        // Sky only: no lights
        if (local_index == 0)
        {
            light_tiles[record + 0] = 0;
            light_tiles[record + 1] = 0;
            light_tiles[record + 2] = 0;
            light_tiles[record + 3] = 0;
        }
        return;
    }
    const float depth_min = asfloat(gs_depth_min);
    const float depth_max = asfloat(gs_depth_max);

    // (2) Two slices split halfway, each shrunk to the surfaces in it; meanwhile the first four threads make the tile's
    //     side planes (one pixel wider all round) for (3)
    const float split = 0.5f * (depth_min + depth_max);
    if (view_depth >= 0.0f)
    {
        if (view_depth <= split)
            InterlockedMax(gs_near_max, asuint(view_depth));
        else
            InterlockedMin(gs_far_min, asuint(view_depth));
    }
    const float2 lo = float2(group_id.xy * LIGHT_TILE_SIZE) - 1.0f;
    if (local_index < 4)
        gs_planes[local_index] = side_plane(lo, lo + float(LIGHT_TILE_SIZE + 2), resolution, local_index);
    GroupMemoryBarrierWithGroupSync();
    const float near_max = asfloat(gs_near_max);
    const bool far_used = gs_far_min != asuint(LIGHT_TILE_FLT_MAX);
    const float far_min = asfloat(gs_far_min);

    // (3) The lights in view that reach each slice, marked by table index
    float4 planes[4];
    [unroll]
    for (uint i = 0; i < 4; ++i)
        planes[i] = gs_planes[i];

    const uint in_view = min(light_tiles[0], LIGHT_TILE_MAX_TILED);
    for (uint k = local_index; k < in_view; k += TILE_THREADS)
    {
        const uint entry = LIGHT_TILE_HEADER_WORDS + k * LIGHT_TILE_CULL_WORDS;
        const float4 sphere = float4(asfloat(light_tiles[entry + 0]), asfloat(light_tiles[entry + 1]),
                                     asfloat(light_tiles[entry + 2]), asfloat(light_tiles[entry + 3]));
        if (!sphere_inside(sphere, planes))
            continue;

        const float z = light_tile_view_depth(sphere.xyz);
        const bool near_slice = reaches_slice(z, sphere.w, depth_min, near_max);
        const bool far_slice = far_used && reaches_slice(z, sphere.w, far_min, depth_max);
        const uint bit = light_tiles[entry + 4] - first;
        if (near_slice)
            InterlockedOr(gs_mask_near[bit >> 5], 1u << (bit & 31u));
        if (far_slice)
            InterlockedOr(gs_mask_far[bit >> 5], 1u << (bit & 31u));
    }
    GroupMemoryBarrierWithGroupSync();

    // (4) The list: near-only lights, then both, then far-only, each in table order. Each thread owns WORDS_PER_THREAD
    //     consecutive mask words; a prefix sum of the threads' counts gives each its first slot in each group.
    uint words_near[WORDS_PER_THREAD];
    uint words_both[WORDS_PER_THREAD];
    uint words_far[WORDS_PER_THREAD];
    uint3 count = uint3(0, 0, 0);
    for (uint j = 0; j < WORDS_PER_THREAD; ++j)
    {
        const uint word = local_index * WORDS_PER_THREAD + j;
        const uint near_bits = gs_mask_near[word];
        const uint far_bits = gs_mask_far[word];
        words_near[j] = near_bits & ~far_bits;
        words_both[j] = near_bits & far_bits;
        words_far[j] = far_bits & ~near_bits;
        count += uint3(countbits(words_near[j]), countbits(words_both[j]), countbits(words_far[j]));
    }

    gs_scan[local_index] = count;
    GroupMemoryBarrierWithGroupSync();
    for (uint stride = 1; stride < TILE_THREADS; stride <<= 1)
    {
        const uint3 add = local_index >= stride ? gs_scan[local_index - stride] : uint3(0, 0, 0);
        GroupMemoryBarrierWithGroupSync();
        gs_scan[local_index] += add;
        GroupMemoryBarrierWithGroupSync();
    }
    const uint3 total = gs_scan[TILE_THREADS - 1];
    const uint3 before = gs_scan[local_index] - count;

    uint slot_near = before.x;
    uint slot_both = total.x + before.y;
    uint slot_far = total.x + total.y + before.z;
    for (uint j = 0; j < WORDS_PER_THREAD; ++j)
    {
        const uint base = first + (local_index * WORDS_PER_THREAD + j) * 32;
        write_lights(words_near[j], base, slot_near);
        write_lights(words_both[j], base, slot_both);
        write_lights(words_far[j], base, slot_far);
    }
    GroupMemoryBarrierWithGroupSync();

    // (5) The record (renderer/light_tiles.h GetLightTileRanges; EnvironmentTests [lights] checks these lines against it)
    const uint reached = total.x + total.y + total.z;
    const uint stored = min(reached, LIGHT_TILE_MAX_LIGHTS);
    const uint near_end = min(total.x + total.y, LIGHT_TILE_MAX_LIGHTS);
    const uint far_begin = min(total.x, LIGHT_TILE_MAX_LIGHTS);
    for (uint p = local_index; p < (stored + 1) / 2; p += TILE_THREADS)
    {
        const uint low = gs_list[2 * p];
        const uint high = 2 * p + 1 < stored ? gs_list[2 * p + 1] : 0u;
        light_tiles[record + LIGHT_TILE_RECORD_HEADER + p] = low | (high << 16);
    }
    if (local_index == 0)
    {
        light_tiles[record + 0] = asuint(split);
        light_tiles[record + 1] = near_end | (far_begin << 16);
        light_tiles[record + 2] = stored;
        light_tiles[record + 3] = reached;
    }
}

#endif
