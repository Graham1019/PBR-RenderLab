#include <stdlib.h>
#include <string.h>

/* Per decoding thread, count all stb_image work buffers including reallocations. */
typedef union { size_t size; long double align; void* pointer; } allocation_header;
#if defined(_MSC_VER)
__declspec(thread) static size_t live_bytes;
#else
static _Thread_local size_t live_bytes;
#endif
#define DECODE_BUDGET ((size_t)256 * 1024 * 1024)
static void* image_alloc(size_t bytes)
{
    allocation_header* result;
    if (bytes > DECODE_BUDGET - live_bytes) return NULL;
    result = (allocation_header*)malloc(sizeof(*result) + bytes);
    if (!result) return NULL;
    result->size = bytes;
    live_bytes += bytes;
    return result + 1;
}
static void image_free(void* pointer)
{
    if (pointer) {
        allocation_header* h = (allocation_header*)pointer - 1;
        live_bytes -= h->size;
        free(h);
    }
}
static void* image_realloc(void* pointer, size_t bytes)
{
    allocation_header* h;
    size_t old;
    if (!pointer) return image_alloc(bytes);
    h = (allocation_header*)pointer - 1;
    old = h->size;
    if (bytes > DECODE_BUDGET - (live_bytes - old)) return NULL;
    h = (allocation_header*)realloc(h, sizeof(*h) + bytes);
    if (!h) return NULL;
    live_bytes = live_bytes - old + bytes;
    h->size = bytes;
    return h + 1;
}
#define STBI_MALLOC(size) image_alloc(size)
#define STBI_REALLOC(pointer, size) image_realloc(pointer, size)
#define STBI_FREE(pointer) image_free(pointer)
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_ONLY_HDR
#define STBI_NO_STDIO
#define STBI_MAX_DIMENSIONS 8192
#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"
