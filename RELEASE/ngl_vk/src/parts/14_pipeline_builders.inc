/* Part of ngl_vk.cpp (included there, in order; lines 3233-3472 of the one-file version): what a draw without a
 * texture reads. (The picture's pipeline is ../quads/game_picture.cpp's and the quads' two are
 * ../quads/quad_batch.cpp's since step 7; a pipeline over a whole picture is made by ../post/fullscreen_pipelines.cpp
 * since step 6.) */

/* The set of a draw without a texture, which the shader then doesn't read: any there is, so the first texture's, or the
 * picture's while there is none. */
static VkDescriptorSet untextured_set(void)
{
    return renderer.textures.has(1) ? renderer.textures.set(1) : renderer.game_picture.set();
}
