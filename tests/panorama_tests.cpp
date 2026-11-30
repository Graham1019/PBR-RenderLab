#include "panorama.hpp"

#include <algorithm>
#include <array>
#include <iostream>
#include <limits>
#include <stdexcept>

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
        std::cout << "Studio RGBE 1024x512, north/south rows, peak 526 and invalid data PASS\n";
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
