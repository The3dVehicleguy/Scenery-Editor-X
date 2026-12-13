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
 * light_tile_common.slang
 * -------------------------------------------------------
 * Created: 13/12/2026
 * -------------------------------------------------------
 *
 * Tiled lights (plan Phase 14; XP12: light_tile): the buffer light_tile.slang builds and light.slang and debug_view.slang
 * read. Its layout and the constants below are renderer/light_tiles.h's; keep the two alike.
 *
 *   [0, LIGHT_TILE_HEADER_WORDS)   header: [0] tiled lights in view (the cull pass)
 *   then the cull list             LIGHT_TILE_CULL_WORDS per light in view: sphere x, y, z, radius (float bits), light index
 *   then one record per tile       [0] split view depth (float bits), [1] near slice end | far slice start << 16,
 *                                  [2] lights stored, [3] lights before the cap, then two 16-bit light indices to a uint
 */
module light_tile_common;

import resources;

public static const uint LIGHT_TILE_SIZE = 16;
public static const uint LIGHT_TILE_MAX_LIGHTS = 512;
public static const uint LIGHT_TILE_MAX_TILED = 16384;
public static const uint LIGHT_TILE_HEADER_WORDS = 16;
public static const uint LIGHT_TILE_CULL_WORDS = 8;
public static const uint LIGHT_TILE_RECORD_HEADER = 4;
public static const uint LIGHT_TILE_WORDS = LIGHT_TILE_RECORD_HEADER + LIGHT_TILE_MAX_LIGHTS / 2;
public static const uint LIGHT_TILE_RECORDS_OFFSET = LIGHT_TILE_HEADER_WORDS + LIGHT_TILE_MAX_TILED * LIGHT_TILE_CULL_WORDS;

public [[vk::binding(148)]] RWStructuredBuffer<uint> light_tiles : register(u148);

// The record of the tile holding a pixel of a light pass width pixels wide
public uint light_tile_record(uint2 pixel, uint width)
{
    const uint tiles_x = (width + LIGHT_TILE_SIZE - 1) / LIGHT_TILE_SIZE;
    const uint tile = (pixel.y / LIGHT_TILE_SIZE) * tiles_x + pixel.x / LIGHT_TILE_SIZE;
    return LIGHT_TILE_RECORDS_OFFSET + tile * LIGHT_TILE_WORDS;
}

// Distance in front of the camera along its view direction: what the tiles' depth slices are cut in
public float light_tile_view_depth(float3 world)
{
    return dot(world - get_camera_position(), get_camera_forward());
}

// The part of a tile's list a point at this view depth reads: [begin, end)
public uint2 light_tile_range(uint record, float view_depth)
{
    const float split = asfloat(light_tiles[record]);
    const uint ranges = light_tiles[record + 1];
    if (view_depth <= split)
        return uint2(0, ranges & 0xffffu);
    return uint2(ranges >> 16, light_tiles[record + 2]);
}

// The k-th light (its light table index) of a tile's list
public uint light_tile_light(uint record, uint k)
{
    const uint packed = light_tiles[record + LIGHT_TILE_RECORD_HEADER + (k >> 1)];
    return (k & 1u) != 0 ? (packed >> 16) : (packed & 0xffffu);
}

// The lights that reached a tile before the LIGHT_TILE_MAX_LIGHTS cap (the debug view)
public uint light_tile_reached(uint record)
{
    return light_tiles[record + 3];
}
