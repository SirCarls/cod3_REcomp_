// vulkan.h's types only. Its functions are not declared: the renderer opens the Vulkan loader when it starts and
// calls through pointers of the functions' own names (ngl_vk_functions.h), so a file that calls Vulkan includes
// that header as well.
#pragma once

#ifndef VK_NO_PROTOTYPES
#define VK_NO_PROTOTYPES
#endif
#include <vulkan/vulkan.h>
