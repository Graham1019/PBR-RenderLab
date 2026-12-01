#include "shadow_fit.hpp"
#include <glm/geometric.hpp>
#include <glm/matrix.hpp>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

int main() {
    int checks = 0;
    auto check = [&](bool value, const char* name) {
        if (!value) throw std::runtime_error(name);
        ++checks;
    };
    const glm::vec3 low{-2,-.4f,1}, high{.7f,2,3.7f};
    const glm::vec3 center = (low+high)*.5f;
    for (const auto direction : {glm::vec3(.83f,-.41f,-.25f),glm::vec3(0,1,0),glm::vec3(.0001f,-1,0)}) {
        const auto light = renderlab::fitShadow(low,high,direction);
        for (int i=0; i<8; ++i) {
            const glm::vec4 corner{i&1 ? high.x : low.x,i&2 ? high.y : low.y,i&4 ? high.z : low.z,1};
            const auto clip=light*corner;
            check(glm::all(glm::lessThan(glm::abs(glm::vec3(clip)/clip.w),glm::vec3(.99999f))),"all corners inside with margin");
        }
        const auto before=light*glm::vec4(center,1);
        const auto after=light*glm::vec4(center+.1f*glm::normalize(direction),1);
        check(glm::length(glm::vec2(after-before))<2e-5f && after.z > before.z,"depth increases along propagation");
    }
    const glm::vec3 point{2,1,-3};
    const auto light=renderlab::fitShadow(point,point,{0,0,-1});
    check(std::isfinite(glm::determinant(light)) && glm::determinant(light)!=0,"point bounds have finite nonzero volume");
    const auto clip=light*glm::vec4(point,1);
    check(glm::all(glm::lessThan(glm::abs(glm::vec3(clip)/clip.w),glm::vec3(1))),"degenerate point inside");
    const auto fallback=renderlab::fitShadow(low,high,{0,0,0});
    check(fallback==renderlab::fitShadow(low,high,{0,0,-1}),"zero direction uses documented fallback");
    const glm::vec3 translated{9999,-9999,9999};
    const auto tiny=renderlab::fitShadow(translated,translated,{.4,.7,-.2});
    check(glm::all(glm::lessThan(glm::abs(glm::vec3(tiny*glm::vec4(translated,1))),glm::vec3(.99f))),
          "translated point remains inside single precision clip");
    auto expectRejection = [&](glm::vec3 lo, glm::vec3 hi, glm::vec3 direction) {
        bool rejected=false;
        try { (void)renderlab::fitShadow(lo,hi,direction); } catch (const std::invalid_argument&) { rejected=true; }
        check(rejected,"invalid fit input was rejected");
    };
    expectRejection(high,low,{0,0,-1});
    expectRejection({-10001,0,0},high,{0,0,-1});
    expectRejection(low,high,{std::numeric_limits<float>::infinity(),0,0});
    std::cout << "M5 light fit checks=" << checks << " PASS\n";
}
