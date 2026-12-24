/* Part of ngl_vk.cpp (included there, in order): drawing the lamps' shadow maps (the class LampLights,
 * ../scene/lamp_lights.h, has the maps; what one mesh draw pushes to the shader is still a function of part 26). */

/* Every lamp's shadow map of the frame, in one pass before the picture's: its casters, which ngl_vk_set_meshes listed
 * after the picture's draws, through the lamp's own matrices, depth only, their alpha tests kept. */
static void draw_lamp_maps(void)
{
    LampLights &lamps = renderer.lamp_lights;
    const VkCommandBuffer commands = renderer.commands.buffer();
    const VkDescriptorSet untextured = untextured_set();
    VkDescriptorSet bound = VK_NULL_HANDLE;

    lamps.begin_maps(commands, vk.shadow_pass);
    vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.mesh_shadow_pipeline);
    vkCmdSetDepthBias(commands, lamps.constant_bias(), 0.0f, lamps.slope_bias());
    renderer.geometry.bind();
    vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.mesh_layout, 3, 1, &vk.shadow_set, 0, NULL);
    for (uint32_t number = 0; number < lamps.map_count(); number++) {
        const struct ngl_vk_lamp_map &map = lamps.map(number);

        lamps.enter_map(commands, number);
        for (uint32_t k = 0; k < map.caster_count; k++) {
            const uint32_t at = vk.draw_count + map.first_caster + k;
            const struct ngl_vk_mesh_draw *caster = &vk.draws[at];

            if (!renderer.meshes.has(caster->mesh))
                continue;
            const VkDescriptorSet set = caster_texture_set(caster, untextured);

            if (set != bound) {
                vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.mesh_layout, 0, 1, &set, 0, NULL);
                bound = set;
            }
            push_mesh_draw(caster, 0);
            renderer.meshes.draw(*caster, at + 1u);     /* its slot: its tests and whether it has a texture */
        }
    }
    lamps.end_maps(commands);
}
