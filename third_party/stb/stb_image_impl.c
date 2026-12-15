/* YaMD build glue for stb_image 2.30.
 *
 * JPEG moved to libjpeg-turbo; this static library compiles only the three
 * formats that have no separate vendored decoder: GIF (first frame), BMP and
 * TGA. The implementation is kept in its own archive so stb's warnings never
 * mix with YaMD's strict warning policy.
 */
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_GIF
#define STBI_ONLY_BMP
#define STBI_ONLY_TGA
#include "stb_image.h"
