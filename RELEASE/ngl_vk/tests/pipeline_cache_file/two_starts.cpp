// The pipeline cache file's own test program: the renderer is started twice with a cache named in a folder of the
// test's, and asked to save each time. two_starts.cmake checks what came of it, from this program's lines, the
// renderer's own lines and the folder.
#include <stdio.h>

#include "ngl_vk.h"

int main(int argument_count, char **arguments)
{
    if (argument_count != 2) {
        fprintf(stderr, "usage: two_starts_with_a_cache_file EMPTY_FOLDER\n");
        return 2;
    }
    const char *folder = arguments[1];
    printf("a name that can't be used: %d\n", ngl_vk_set_pipeline_cache_name("not/a/name", folder));
    for (int start = 1; start <= 2; start++) {
        int named = ngl_vk_set_pipeline_cache_name("two_starts", folder);
        int started = ngl_vk_init(320, 240);
        int saved = started == 0 ? ngl_vk_save_pipeline_cache() : -1;
        ngl_vk_shutdown();
        printf("start %d: named %d, started %d, save asked for %d\n", start, named, started, saved);
        if (started != 0)
            return 1;
    }
    return 0;
}
