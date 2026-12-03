// Native fixture for the packager's executable substitution regression.
#include <cstdio>

int main() {
    std::puts("source_sha=0000000000000000000000000000000000000000\nbuild_config=" RENDERLAB_BUILD_CONFIG);
}
