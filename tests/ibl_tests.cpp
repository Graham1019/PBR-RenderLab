#include "ibl_reference.hpp"

#include <iostream>
#include <stdexcept>

int main() {
    using renderlab::reference::integrateEnvironmentBrdf;
    try {
        int checks = 0;
        // At r=1, D=1/pi and Vis=.5/(NoV+NoL). Integrating A+B exactly leaves
        // the elementary integral of mu/(NoV+mu) from zero to one.
        for (const double nv : {.23, .55, .94, 1.0}) {
            const auto ab = integrateEnvironmentBrdf(nv,1.0);
            const double exact = 1-nv*std::log1p(1/nv);
            if (std::abs(ab.x+ab.y-exact) > 2.e-5 || !(ab.x>0 && ab.y>0))
                throw std::runtime_error("IBL reference misses analytic unit-roughness integral");
            ++checks;
        }
        // Check resolution convergence where GPU LUT texels will be probed.
        for (const auto point : {glm::dvec2(.3,.55), glm::dvec2(.73,.49), glm::dvec2(.56,.8)}) {
            const auto a = integrateEnvironmentBrdf(point.x,point.y,64);
            const auto b = integrateEnvironmentBrdf(point.x,point.y,128);
            if (glm::length(a-b)>5.e-4) throw std::runtime_error("IBL quadrature convergence");
            ++checks;
        }
        std::cout << "IBL CPU analytic/convergence assertions=" << checks << '\n';
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
