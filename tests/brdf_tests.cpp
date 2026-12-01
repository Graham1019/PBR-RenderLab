#include "brdf_reference.hpp"

#include <iostream>
#include <stdexcept>

namespace {
using namespace renderlab::reference;
constexpr Rgb n(0, 0, 1);
int assertions{};

void check(bool success, const char* what) {
    if (!success) throw std::runtime_error(what);
    ++assertions;
}
void near(Rgb actual, Rgb expected, const char* what, double tolerance = 1.e-6) {
    check(std::abs(actual.x-expected.x) <= tolerance && std::abs(actual.y-expected.y) <= tolerance &&
          std::abs(actual.z-expected.z) <= tolerance, what);
}

void knownAnswers() {
    const auto d = evaluate({}, n, n, n);
    near({d.alpha,d.distribution,d.visibility}, {.25,5.092958,.25}, "normal-incidence D and Vis");
    near(d.fresnel, Rgb(.04), "dielectric Fresnel");
    near(d.diffuse, Rgb(.152789), "dielectric Lambert");
    near(d.specular, Rgb(.050930), "dielectric specular");
    near(d.direct(), Rgb(.203718), "dielectric combined");
    const auto m = evaluate({Rgb(.5),1,.5}, n,n,n);
    near(m.diffuse, Rgb(0), "metal diffuse");
    near(m.specular, Rgb(.636620), "metal specular");

    // Different V/L elevations and azimuth, colored surface. Uncorrelated G1*G1
    // would produce Vis=0.93066847 in place of the correlated value 1.22095881.
    const Rgb view(.9886859966642595,0,.15), light(-.6474905404714419,.6605724789907614,.38);
    const Surface surface{{.7,.23,.11},.4,.87};
    const auto asymmetric = evaluate(surface,n,view,light);
    check(std::abs(asymmetric.visibility-1.22095881035) < 1.e-9, "asymmetric Smith");
    near(asymmetric.direct(), {.072586527,.032286319,.020039036}, "asymmetric tinted direct");
    const auto swapped = evaluate(surface,n,light,view);
    near(swapped.specular, asymmetric.specular, "specular reciprocity");
    near(swapped.diffuse, asymmetric.diffuse, "diffuse reciprocity");
    check(glm::length(swapped.direct()-asymmetric.direct()) > .04, "projected contribution is directional");
}

void behavior() {
    const auto horizon = evaluate({},n,{1,0,1.e-20},{1,0,1.e-20});
    check(std::abs(horizon.distribution-.0625/std::numbers::pi) < 1.e-12,
          "positive near-horizontal half vector");
    const Rgb glancing = unit({1,0,.01});
    const auto grazing = evaluate({},n,glancing,{-glancing.x,0,glancing.z});
    check(grazing.fresnel.x > .95 && grazing.fresnel.x < 1, "grazing Fresnel");
    const Surface smooth{Rgb(.5),1,0}, floor{Rgb(.5),1,.1}, rough{Rgb(.5),1,.8};
    near(evaluate(smooth,n,n,n).direct(), evaluate(floor,n,n,n).direct(), "roughness floor");
    check(evaluate(smooth,n,n,n).specular.x > evaluate(rough,n,n,n).specular.x, "highlight peak");
    const Rgb side{.8,0,.6};
    check(evaluate(smooth,n,n,side).specular.x < evaluate(rough,n,n,side).specular.x,
          "rough highlight has a broader off-peak lobe");
    for (const Rgb invalid : {Rgb(0), Rgb(1.e-10), -n}) {
        near(evaluate({},n,invalid,n).direct(), Rgb(0), "undefined or backfacing view");
        near(evaluate({},n,n,invalid).direct(), Rgb(0), "undefined or backfacing light");
    }
    near(evaluate({},n,{1,0,1.e-10},{-1,0,1.e-10}).direct(), Rgb(0), "near-zero half vector");
    Surface glowing{{.4,.2,.7},.3,.65,{.03,.1,.5},1};
    const Incident lights[] = {{n,{.4,.7,1}},{side,{1,.2,.3}}};
    const auto unoccluded = outgoing(glowing,n,n,lights);
    glowing.occlusion = 0;
    near(outgoing(glowing,n,n,lights), unoccluded, "AO leaves direct lights and emission invariant");
    near(outgoing(glowing,n,n,{}), glowing.emissive, "emission survives lights off");
    const auto brdf = evaluate({},n,n,n);
    near(brdf.direct(pointIncident(Rgb(1),1,2,.25)), .25*brdf.direct(pointIncident(Rgb(1),1,1,.25)),
         "inverse square");
    near(pointIncident(Rgb(1),1,.125,.25), Rgb(16), "near-field bound");
}

void extremeScan() {
    double maximum{};
    int cases{};
    for (double metal : {0.,.5,1.}) for (double rough : {0.,.1,.25,.5,1.})
        for (double nv : {1.e-5,.01,.15,.6,1.}) for (double nl : {1.e-5,.02,.35,.8,1.})
            for (double azimuth : {0.,1.3,std::numbers::pi}) {
                const double sinL = std::sqrt(1.-nl*nl);
                const Rgb l{sinL*std::cos(azimuth),sinL*std::sin(azimuth),nl};
                const auto result = evaluate({{1,.5,0},metal,rough},n,{std::sqrt(1.-nv*nv),0,nv},l);
                // Five simultaneous emitters at the highest allowed incidence each.
                const auto direct = result.direct(Rgb(320)) + Rgb(1);
                for (int k=0; k<3; ++k) {
                    check(std::isfinite(direct[k]) && direct[k]>=0 && direct[k]<5.1e7, "extreme scan");
                    maximum = std::max(maximum,direct[k]);
                }
                ++cases;
            }
    check(maximum > 65504, "scan covers binary16 overflow");
    std::cout << "double extreme scan cases=" << cases << " maximum=" << maximum << '\n';
}

void presentation() {
    check(expose(1,0)==1 && expose(1,1)==2, "exposure");
    check(reinhard(1)==.5 && reinhard(2)==2./3., "Reinhard HDR range");
    check(std::abs(srgb(.0031307)-.040448644)<1.e-10 &&
          std::abs(srgb(.003131)-.040452448050838)<1.e-10, "piecewise sRGB threshold");
    check(std::lround(255*srgb(reinhard(1)))==188 && std::lround(255*srgb(reinhard(2)))==213,
          "single display encoding");
}
}

int main() {
    try {
        knownAnswers();
        behavior();
        extremeScan();
        presentation();
        std::cout << "Independent double BRDF and display assertions=" << assertions << '\n';
    } catch (const std::exception& e) {
        std::cerr << "BRDF test failure: " << e.what() << '\n';
        return 1;
    }
}
