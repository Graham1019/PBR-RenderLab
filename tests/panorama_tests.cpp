#include "panorama.hpp"

#include <algorithm>
#include <array>
#include <fstream>
#include <iostream>
#include <limits>
#include <random>
#include <stdexcept>
#include <string_view>

namespace {
void checkTruncatedFiles() {
    namespace fs = std::filesystem;
    const auto dir = fs::temp_directory_path() / ("pbr-hdr-test-" + std::to_string(std::random_device{}()));
    if (!fs::create_directory(dir)) throw std::runtime_error("Cannot create HDR fixture directory");
    struct Cleanup {
        fs::path dir;
        ~Cleanup() { std::error_code ec; fs::remove_all(dir,ec); }
    } cleanup{dir};
    const auto path = dir / "fixture.hdr";
    auto check = [&](int width, int height, const std::vector<unsigned char>& payload, bool truncated) {
        std::ofstream out(path,std::ios::binary);
        out << "#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y " << height << " +X " << width << "\n";
        if (!payload.empty())
            out.write(reinterpret_cast<const char*>(payload.data()),static_cast<std::streamsize>(payload.size()));
        out.close();
        if (!out) throw std::runtime_error("Cannot write HDR fixture");
        try {
            const auto p = renderlab::loadPanorama(path);
            if (!truncated && (p.width != width || p.height != height || p.rgb.back() <= 0))
                throw std::logic_error("Incorrect HDR fixture");
        } catch (const std::runtime_error& error) {
            if (truncated && std::string_view(error.what()).find("Truncated HDR") != std::string_view::npos) return;
            throw;
        }
        if (truncated) throw std::runtime_error("Truncated HDR was accepted");
    };
    std::vector<unsigned char> flat{64,32,1,128,64,32,1,128};
    check(2,1,flat,false);
    flat.pop_back();
    check(2,1,flat,true);
    check(2,1,{},true);
    std::vector<unsigned char> runs;
    for (int row=0; row<4; ++row)
        runs.insert(runs.end(),{2,2,0,8,136,64,136,32,136,1,136,128});
    check(8,4,runs,false);
    runs.pop_back();
    check(8,4,runs,true);
}
} // namespace

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    using renderlab::Panorama;
    try {
        const auto p = renderlab::loadPanorama(argv[1]);
        if (p.width != 1024 || p.height != 512) throw std::runtime_error("Unexpected studio dimensions");
        // Direct RGBE scanline decode with ldexp(mantissa + 0.5, exponent - 136).
        const auto sample = [&](int x, int y, std::array<float,3> expected) {
            if (!std::equal(expected.begin(),expected.end(),p.rgb.begin()+3*(p.width*y+x)))
                throw std::runtime_error("Studio row orientation or linear RGBE decode differs");
        };
        sample(512,0,{.009490966796875f,.008636474609375f,.008087158203125f});
        sample(512,511,{.822265625f,.798828125f,.787109375f});
        sample(90,213,{526,518,518});
        for (const auto& bad : {Panorama{1,1,{0,0,0}}, Panorama{2,1,{}},
                                Panorama{2,1,{0,0,0,0,0,std::numeric_limits<float>::infinity()}}}) {
            try { renderlab::validatePanorama(bad); }
            catch (const std::invalid_argument&) { continue; }
            throw std::runtime_error("Invalid panorama accepted");
        }
        checkTruncatedFiles();
        std::cout << "Studio RGBE 1024x512, north/south rows, peak 526, valid flat/RLE and truncated files PASS\n";
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
