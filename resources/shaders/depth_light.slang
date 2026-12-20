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
 * depth_light.slang
 * -------------------------------------------------------
 * Created: 18/04/2026
 * -------------------------------------------------------
 *
 * Sun shadow casters (plan TASK-053; XP12: the CSM pass): into one cascade of shadow_csm, the cascade's light
 * view-projection from buffer_environment.csm_view_projection, the cascade in pass_get_f4_value().x. GPU_SCENE draws
 * the GPU scene's instances (gpu_cull.slang GPU_CULL_SHADOW picked them per cascade), otherwise the CPU draw list's
 * casters. Cut-out texels cast no shadow: below the material's cutoff (ATTR_shadow_blend, ATTR_no_blend), else 0.5.
 */
import resources;
import vertex_processing;
import xp_material;
#if defined(GPU_SCENE)
import gpu_scene;
#endif

/** @brief The shadow casters' varyings: only those main_frag reads (the rest of gbuffer_vertex would go unconsumed). */
struct shadow_caster_vertex
{
    precise float4 position : SV_POSITION;
    float4 uv_misc : TEXCOORD;
    float3 position_world : TEXCOORD1;	// the fragment's world position (forest LOD switch)
    nointerpolation uint material_index : TEXCOORD3;
};

#if defined(GPU_SCENE)
[shader("vertex")]
shadow_caster_vertex main_vs(uint vertex_id : SV_VertexID, uint base_vertex : SV_StartVertexLocation, uint draw_instance : SV_InstanceID, uint base_instance : SV_StartInstanceLocation)
{
    const uint instance_id = gpu_scene_load_draw(draw_instance, base_instance);
    Vertex_PosUvNorTan input = pull_vertex(vertex_id + base_vertex);
#else
[shader("vertex")]
shadow_caster_vertex main_vs(Vertex_PosUvNorTan input, uint instance_id : SV_InstanceID)
{
    _draw = draw_data[buffer_pass.draw_index];
#endif

    float3 position_world          = 0.0f;
    float3 position_world_previous = 0.0f;
    const gbuffer_vertex vertex    = transform_to_world_space(input, instance_id, _draw.transform, position_world, position_world_previous);
    const uint cascade             = min(uint(pass_get_f4_value().x + 0.5f), 3u);

    shadow_caster_vertex caster;
    caster.position       = mul(float4(position_world, 1.0f), buffer_environment.csm_view_projection[cascade]);
    caster.uv_misc        = vertex.uv_misc;
    caster.position_world = position_world;
    caster.material_index = _draw.material_index;
    return caster;
}

[shader("fragment")]
void main_frag(shadow_caster_vertex vertex)
{
    pass_load_draw_data_from_vertex(vertex.material_index);
    const MaterialParameters material = GetMaterial();
    // A forest's billboards or 3D trees cast as the camera sees them (dithered by the shadow map's pixel instead)
    if (xp_lod_switch_discard(material, vertex.position_world, vertex.position.xy))
        discard;
    if (!material.has_texture_albedo() || material.is_terrain())	// terrain's albedo alpha keys its decals: no coverage
        return;

    const float cutoff = material.alpha_cutoff > 0.0f ? material.alpha_cutoff : 0.5f;
    if (xp_drape_sample_albedo(material, pass_get_material_index(), vertex.uv_misc.xy).a < cutoff)
        discard;
}
