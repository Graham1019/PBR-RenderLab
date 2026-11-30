/* cgltf's default integer conversion maps several malformed values to zero.
 * Keep them distinct from an absent reference or a valid zero byteOffset. */
#include <errno.h>
#include <limits.h>
#include <stdlib.h>

#if defined(_MSC_VER)
__declspec(thread) static int invalid_number;
#else
static _Thread_local int invalid_number;
#endif

static long long unsigned_json_integer(const char* text)
{
    char* end;
    long long value;
    errno = 0;
    value = strtoll(text, &end, 10);
    if (errno || end == text || *end || value < 0) {
        invalid_number = 1;
        return 0;
    }
    return value;
}
static int bounded_index(const char* text)
{
    long long value = unsigned_json_integer(text);
    if (value >= INT_MAX) {
        invalid_number = 1;
        return 0;
    }
    return (int)value;
}

static double json_float(const char* text)
{
    char* end;
    double value = strtod(text, &end);
    if (end == text || *end) invalid_number = 1;
    return value;
}

#define CGLTF_ATOF(str) json_float(str)
#define CGLTF_ATOI(str) bounded_index(str)
#define CGLTF_ATOLL(str) unsigned_json_integer(str)
#define CGLTF_IMPLEMENTATION
#include "cgltf.h"

cgltf_result renderlab_parse(const cgltf_options* options, const void* bytes, cgltf_size length, cgltf_data** out)
{
    cgltf_result result;
    invalid_number = 0;
    result = cgltf_parse(options, bytes, length, out);
    if (result == cgltf_result_success && invalid_number) {
        cgltf_free(*out);
        *out = NULL;
        return cgltf_result_invalid_gltf;
    }
    return result;
}
