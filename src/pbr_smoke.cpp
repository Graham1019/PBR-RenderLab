#include "pbr_smoke.hpp"
#include "asset_gpu.hpp"
#include "brdf_reference.hpp"
#include "hdr.hpp"
#include "lighting.hpp"
#include "pbr_scene.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <vector>

namespace renderlab {
namespace {

using reference::Rgb;
using reference::Surface;
constexpr glm::mat4 identity(1.f);
constexpr Rgb up(0,0,1);
constexpr int side = 65; // Odd viewport -> center sample exactly (0,0,0) on the test triangle.

struct Checks {
    int count{};

    void require(bool ok, const char* label) {
        ++count;
        if (!ok) {
            std::cout << "M3 assertion " << count << " FAIL: " << label << std::endl;
            throw std::runtime_error(std::string("M3 pixel failure: ") + label);
        }
    }

    void rgb(const char* label, Rgb measured, Rgb expected, double absolute, double relative) {
        std::cout << std::setprecision(9) << label << " measured=(" << measured.x << ',' << measured.y << ','
                  << measured.z << ") expected=(" << expected.x << ',' << expected.y << ',' << expected.z
                  << ") abs=" << absolute << " rel=" << relative << '\n';
        bool ok = true;
        for (int i=0; i<3; ++i)
            ok &= std::isfinite(measured[i]) && std::abs(measured[i]-expected[i]) <=
                  absolute + relative*std::abs(expected[i]);
        require(ok,label);
    }
};

Rgb hdrPixel(const HdrTarget& target, int x, int y) {
    target.bindRead();
    std::array<float,4> rgba{};
    glReadPixels(x,y,1,1,GL_RGBA,GL_FLOAT,rgba.data());
    return {rgba[0],rgba[1],rgba[2]};
}

Rgb backPixel(int x, int y) {
    glBindFramebuffer(GL_READ_FRAMEBUFFER,0);
    glReadBuffer(GL_BACK);
    std::array<GLubyte,4> rgba{};
    glReadPixels(x,y,1,1,GL_RGBA,GL_UNSIGNED_BYTE,rgba.data());
    return {double(rgba[0]),double(rgba[1]),double(rgba[2])};
}

AssetGpu triangle(const std::filesystem::path& shaders, Surface s, float z = 0) {
    AssetData data;
    auto& m = data.materials.emplace_back();
    m.baseColorFactor = glm::vec4(glm::vec3(s.color),1.f);
    m.metallicFactor = static_cast<float>(s.metal);
    m.roughnessFactor = static_cast<float>(s.rough);
    auto& p = data.meshes.emplace_back().primitives.emplace_back();
    p.geometry.vertices = {{{-1,-1,z},{0,0,1},{0,0}}, {{3,-1,z},{0,0,1},{1,0}},
                           {{-1,3,z},{0,0,1},{0,1}}};
    p.geometry.indices = {0,1,2};
    data.nodes.emplace_back().mesh = 0;
    return AssetGpu(shaders,data);
}

Lighting parallel(Rgb towardLight, float intensity=1) {
    Lighting lighting;
    lighting.directional = {true,glm::vec3(-towardLight),glm::vec3(1),intensity};
    return lighting;
}

struct Probe {
    HdrTarget& target;
    Checks& checks;

    Rgb draw(const AssetGpu& gpu, MaterialView mode, glm::vec3 eye, const Lighting& lights,
             bool normal = true, int x = side/2, int y = side/2) const {
        target.begin();
        gpu.draw(identity,identity,mode,normal,lights,eye);
        return hdrPixel(target,x,y);
    }

    void expect(const char* label, Rgb actual, Rgb expected) const {
        // Covers RGBA16F rounding (<= 2^-10 relative) and GLSL direction arithmetic.
        checks.rgb(label,actual,expected,2.e-5,.002);
    }
};

void analyticPixels(const std::filesystem::path& shaders, Probe probe) {
    using V = MaterialView;
    const AssetGpu dielectric = triangle(shaders,{});
    const auto frontal = parallel(up);
    const glm::vec3 eye(up);
    const auto known = reference::evaluate({},up,up,up);
    probe.expect("dielectric diffuse",probe.draw(dielectric,V::DirectDiffuse,eye,frontal),known.diffuse);
    probe.expect("dielectric specular",probe.draw(dielectric,V::DirectSpecular,eye,frontal),known.specular);
    probe.expect("dielectric combined",probe.draw(dielectric,V::Lit,eye,frontal),known.direct());
    probe.expect("dielectric F0",probe.draw(dielectric,V::F0,eye,frontal),known.f0);

    const Surface metal{Rgb(.5),1,.5};
    const AssetGpu conductor = triangle(shaders,metal);
    const auto m = reference::evaluate(metal,up,up,up);
    probe.expect("conductor diffuse",probe.draw(conductor,V::DirectDiffuse,eye,frontal),m.diffuse);
    probe.expect("conductor specular",probe.draw(conductor,V::DirectSpecular,eye,frontal),m.specular);
    const auto low = triangle(shaders,{Rgb(.5),1,0});
    const auto peak = reference::evaluate({Rgb(.5),1,0},up,up,up).direct();
    probe.expect("unclipped HDR peak r=0",probe.draw(low,V::Lit,eye,frontal),peak);
    const auto floor = triangle(shaders,{Rgb(.5),1,.1});
    probe.expect("r=0.1 peak",probe.draw(floor,V::Lit,eye,frontal),peak);

    const Rgb v(.9886859966642595,0,.15), l(-.6474905404714419,.6605724789907614,.38);
    const Surface tint{{.7,.23,.11},.4,.87};
    const auto mixed = triangle(shaders,tint);
    const auto asymmetric = reference::evaluate(tint,up,v,l);
    probe.expect("asymmetric Smith specular",probe.draw(mixed,V::DirectSpecular,glm::vec3(v),parallel(l)),
                 asymmetric.specular * asymmetric.cosine);
    probe.expect("mixed metal combined",probe.draw(mixed,V::Lit,glm::vec3(v),parallel(l)),asymmetric.direct());
    probe.expect("mixed metal F0",probe.draw(mixed,V::F0,eye,frontal),asymmetric.f0);
    probe.expect("back light",probe.draw(dielectric,V::Lit,eye,parallel(-up)),Rgb(0));
    probe.expect("back view",probe.draw(dielectric,V::Lit,-eye,frontal),Rgb(0));
    probe.expect("coincident camera",probe.draw(dielectric,V::Lit,glm::vec3(0),frontal),Rgb(0));
    probe.expect("near-zero half vector",probe.draw(dielectric,V::Lit,{1,0,1.e-10f},
                 parallel(Rgb(-1,0,1.e-10))),Rgb(0));
    probe.expect("no lights",probe.draw(dielectric,V::Lit,eye,Lighting{}),Rgb(0));
    const auto farther = triangle(shaders,{},-.75f);
    probe.expect("translated parallel light",probe.draw(farther,V::Lit,{0,0,.25f},frontal),known.direct());

    Lighting lights;
    auto& point = lights.points[0];
    point = {true,{0,0,1},{1,.75f,.5f},1,.25f};
    const Rgb incident(point.color);
    probe.expect("point distance 1",probe.draw(dielectric,V::Lit,eye,lights),known.direct(incident));
    point.position.z = 2;
    const Rgb atTwo = known.direct(reference::pointIncident(incident,1,2,.25));
    probe.expect("point distance 2",probe.draw(dielectric,V::Lit,eye,lights),atTwo);
    point.position.z = .125f;
    probe.expect("point near floor",probe.draw(dielectric,V::Lit,eye,lights),
                 known.direct(reference::pointIncident(incident,1,.125,.25)));
    point.position.z = 0;
    probe.expect("coincident point",probe.draw(dielectric,V::Lit,eye,lights),Rgb(0));
    point.position.z = 2;
    lights.directional = frontal.directional;
    Rgb five = known.direct()+atTwo;
    for (int i=1; i<4; ++i) {
        auto& extra = lights.points[i];
        extra = {true,{.25f*i,-.5f,1},{.2f,.6f,1},.5f*i,.25f};
        const Rgb delta(extra.position);
        five += reference::evaluate({},up,up,delta).direct(reference::pointIncident(
                    Rgb(extra.color),extra.intensity,glm::length(delta),extra.minDistance));
    }
    probe.expect("five lights sum",probe.draw(dielectric,V::Lit,eye,lights),five);

    // Nearly horizontal mirror configuration. This valid direct radiance exceeds
    // the maximum finite half float even with a single unit-intensity source.
    const Surface white{Rgb(1),1,0};
    const Rgb grazeV(1,0,.0001), grazeL(-1,0,.0001);
    const auto glossy = triangle(shaders,white);
    const auto extreme = parallel(grazeL);
    probe.checks.require(extreme.needsFloat32(),"float32 promotion for unrestricted grazing");
    probe.target.resize(side,side,GL_RGBA32F);
    const auto high = probe.draw(glossy,V::Lit,glm::vec3(grazeV),extreme);
    probe.expect("grazing float32",high,reference::evaluate(white,up,grazeV,grazeL).direct());
    probe.checks.require(high.r>65504,"grazing exceeds binary16");

    probe.target.resize(side,side,GL_RGBA16F);
}

void texturedPixels(const std::filesystem::path& assets, Probe probe) {
    const auto shaders = assets/"shaders";
    auto data = importAsset(assets/"models/diagnostic/diagnostic.glb");
    const AssetGpu imported(shaders,data);
    constexpr int x=9, y=40; // Top-left texel of the left primitive on the ordinary root instance.
    const Rgb world{(2.*x+1)/side-1.,(2.*y+1)/side-1.,0};
    const Rgb view{.15,-.1,1}, light{.25,.85,.65};
    const glm::vec3 eye(world+view);
    const auto lights = parallel(light);
    const Rgb texel{reference::decodeByte(128),reference::decodeByte(64),reference::decodeByte(192)};
    const Surface surface{texel*Rgb(1,.5,.25),192./255*.5,64./255*.25};
    const Rgb emission = texel*Rgb(.5,1,.25);
    const auto expected = [&](Rgb normal) {
        return emission+reference::evaluate(surface,normal,view,light).direct();
    };
    const auto mapped = [](double scale) {
        // UNORM8 (128,204,230), tangent +X, negative handedness maps local Y to -Y.
        return glm::normalize(Rgb(scale/255.,-.6*scale,205./255.));
    };
    const auto checkLit = [&](const char* label, const AssetGpu& gpu, bool enable, Rgb wanted) {
        // Hardware sRGB texture decoding permits small implementation-dependent approximation.
        probe.checks.rgb(label,probe.draw(gpu,MaterialView::Lit,eye,lights,enable,x,y),wanted,.0006,.004);
    };
    checkLit("imported textured normal on",imported,true,expected(mapped(.5)));
    checkLit("imported textured normal off",imported,false,expected(up));
    probe.checks.rgb("all off glTF emissive",
                     probe.draw(imported,MaterialView::Lit,eye,Lighting{},true,x,y),emission,.0006,.004);
    auto& material = data.materials.at(data.meshes.front().primitives.front().material);
    material.occlusionStrength = 0;
    const AssetGpu unoccluded(shaders,data);
    checkLit("AO strength zero invariant",unoccluded,true,expected(mapped(.5)));
    material.normalScale = std::numeric_limits<float>::max();
    const AssetGpu extremeNormal(shaders,data);
    probe.checks.rgb("extreme normalScale mapped",
                     probe.draw(extremeNormal,MaterialView::MappedNormal,eye,lights,true,x,y),
                     (mapped(material.normalScale)+1.)*.5, .0006,.002);
    const Rgb alongY{.2,-.9,.2};
    const auto grazingLight = parallel(alongY);
    probe.checks.rgb("extreme normalScale lit",
                     probe.draw(extremeNormal,MaterialView::Lit,glm::vec3(world+alongY),grazingLight,true,x,y),
                     emission + reference::evaluate(surface,mapped(material.normalScale),alongY,alongY).direct(),
                     .0006,.004);

    // Bilinear averaging of black and white UNORM texels produces exactly neutral RGB.
    // Force every UV to that midpoint, so there is no defined tangent-space direction.
    auto& normalBinding = *material.textures.at(static_cast<std::size_t>(TextureSlot::Normal));
    normalBinding.sampler.magFilter = normalBinding.sampler.minFilter = GL_LINEAR;
    auto& map = data.images.at(normalBinding.image);
    map.width=2; map.height=1; map.rgba={0,0,0,255,255,255,255,255};
    material.normalScale=1;
    for (auto& vertex : data.meshes.front().primitives.front().geometry.vertices) vertex.uv={.5f,.5f};
    const AssetGpu neutral(shaders,data);
    probe.expect("neutral normal fallback",probe.draw(neutral,MaterialView::MappedNormal,eye,lights,true,x,y),
                 Rgb(.5,.5,1));
}

void presentationPixels(Probe probe, Presenter& presenter, int width, int height) {
    struct Sample { float linear, ev; bool clamp; const char* label; };
    constexpr Sample cases[] = {
        {1,0,false,"display HDR 1 EV 0"},{2,0,false,"display HDR 2 EV 0"},
        {1,1,false,"display HDR 1 EV 1"},{.001f,0,false,"display low linear segment"},
        {.004f,0,false,"display low power segment"},{2,-2,false,"display HDR 2 EV -2"},
        {2,0,true,"display clamp control"}
    };
    for (const auto& sample : cases) {
        probe.target.begin();
        const GLfloat clear[4] = {sample.linear,sample.linear,sample.linear,1};
        glClearBufferfv(GL_COLOR,0,clear);
        const auto stored = hdrPixel(probe.target,side/2,side/2);
        probe.expect("presentation input HDR",stored,Rgb(sample.linear));
        presenter.draw(probe.target,width,height,sample.ev,sample.clamp);
        GLint read{}, draw{}, bits[3]{}, encoding{};
        glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING,&read);
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING,&draw);
        probe.checks.require(!read && !draw && !glIsEnabled(GL_FRAMEBUFFER_SRGB),"back buffer explicit encoding");
        constexpr GLenum names[] = {GL_FRAMEBUFFER_ATTACHMENT_RED_SIZE,GL_FRAMEBUFFER_ATTACHMENT_GREEN_SIZE,
                                    GL_FRAMEBUFFER_ATTACHMENT_BLUE_SIZE};
        for (int k=0;k<3;++k)
            glGetFramebufferAttachmentParameteriv(GL_FRAMEBUFFER,GL_BACK_LEFT,names[k],&bits[k]);
        glGetFramebufferAttachmentParameteriv(GL_FRAMEBUFFER,GL_BACK_LEFT,GL_FRAMEBUFFER_ATTACHMENT_COLOR_ENCODING,
                                              &encoding);
        probe.checks.require(bits[0]>=8 && bits[1]>=8 && bits[2]>=8,"default RGB precision");
        if (&sample == cases)
            std::cout << "default framebuffer RGB bits=" << bits[0] << ',' << bits[1] << ',' << bits[2]
                      << " attachment encoding=" << (encoding==GL_SRGB?"sRGB":"linear")
                      << " FRAMEBUFFER_SRGB=disabled\n";
        const double input = reference::expose(sample.linear,sample.ev);
        const double mapped = sample.clamp ? std::min(1.,input) : reference::reinhard(input);
        const auto expected = std::lround(reference::srgb(mapped)*255.);
        probe.checks.rgb(sample.label,backPixel(width/2,height/2),Rgb(double(expected)),1.,0.);
    }
}

void singleSphereFraming(const std::filesystem::path& assets, Checks& checks) {
    constexpr int width = 160, height = 120;
    constexpr float aspect = static_cast<float>(width) / height;
    PbrScene gallery(assets, "lit", aspect);
    HdrTarget target;
    target.resize(width, height);
    const auto drawDepth = [&] {
        target.begin();
        gallery.draw(width, height);
        target.bindRead();
        std::vector<float> depth(width * height);
        glReadPixels(0, 0, width, height, GL_DEPTH_COMPONENT, GL_FLOAT, depth.data());
        return depth;
    };
    gallery.setSingleSphere(true, aspect);
    const auto referenceDepth = drawDepth();
    checks.require(referenceDepth[(height / 2) * width + width / 2] < 1 && referenceDepth.front() == 1,
                   "single sphere silhouette");
    gallery.setSingleSphere(false, aspect);
    gallery.camera.setFov(75);
    gallery.setSingleSphere(true, aspect);
    const auto switchedDepth = drawDepth();
    const auto coveredPixels = [](const std::vector<float>& depth) {
        return std::count_if(depth.begin(), depth.end(), [](float d) { return d < 1; });
    };
    std::cout << "Single sphere 48/75 FOV entry foreground=" << coveredPixels(referenceDepth) << '/'
              << coveredPixels(switchedDepth) << " depth pixels=" << referenceDepth.size() << '\n';
    checks.require(switchedDepth == referenceDepth, "single sphere FOV entry pixel comparison");
    gallery.camera.zoom(2);
    gallery.camera.orbit(22, -7);
    gallery.camera.setFov(32);
    gallery.camera.reset();
    checks.require(drawDepth() == referenceDepth, "single sphere R pixel comparison");
}

} // namespace

void verifyPbrPixels(const std::filesystem::path& assets, Presenter& presenter, int width, int height) {
    Checks checks;
    HdrTarget target;
    target.resize(side,side,GL_RGBA16F);
    Probe probe{target,checks};
    analyticPixels(assets/"shaders",probe);
    texturedPixels(assets,probe);
    presentationPixels(probe,presenter,width,height);
    singleSphereFraming(assets, checks);
    std::cout << "M3 numerical assertions=" << checks.count << '\n';
}

void verifyPbrDisplay(const HdrTarget& target, const PbrScene* gallery, MaterialView mode) {
    Checks checks;
    target.bindRead();
    const int width=target.width(), height=target.height();
    // Read horizontal strips to amortize driver synchronization while bounding host memory use.
    constexpr int stripHeight = 64;
    std::vector<float> color(static_cast<std::size_t>(width)*stripHeight*4);
    std::vector<float> depth(static_cast<std::size_t>(width)*stripHeight);
    std::size_t occupied{}, hdrPixels{};
    float maximum{};
    bool valid=true;
    std::uint64_t depthHash=14695981039346656037ull;
    for (int y=0; y<height; y+=stripHeight) {
        const int rows = std::min(stripHeight,height-y);
        glReadPixels(0,y,width,rows,GL_RGBA,GL_FLOAT,color.data());
        glReadPixels(0,y,width,rows,GL_DEPTH_COMPONENT,GL_FLOAT,depth.data());
        for (int i=0; i<rows*width; ++i) {
            const float r=color[4*i], g=color[4*i+1], b=color[4*i+2];
            valid &= std::isfinite(r) && std::isfinite(g) && std::isfinite(b) && std::isfinite(depth[i]);
            depthHash ^= std::bit_cast<std::uint32_t>(depth[i]);
            depthHash *= 1099511628211ull;
            if (depth[i]>=1.f) continue;
            ++occupied;
            const float peak=std::max({r,g,b});
            maximum = std::max(maximum,peak);
            if (peak>1) ++hdrPixels;
        }
    }
    checks.require(valid,"finite displayed HDR and depth");
    checks.require(occupied>0 && occupied<static_cast<std::size_t>(width)*height,"visible foreground and silhouette");
    if (gallery && mode==MaterialView::Lit)
        checks.require(hdrPixels>0,"gallery actual highlight");
    std::cout << "M3 " << (gallery?"gallery":"asset") << " foreground pixels=" << occupied
              << " peak=" << maximum << " above-one pixels=" << hdrPixels
              << " depthHash=" << depthHash << " display assertions=" << checks.count << '\n';
    glBindFramebuffer(GL_READ_FRAMEBUFFER,0);
    glReadBuffer(GL_BACK);
}

void verifyGalleryData(const PbrScene& gallery, MaterialView mode, int width, int height) {
    if (mode!=MaterialView::Metallic && mode!=MaterialView::Roughness) return;
    Checks checks;
    const auto vp = gallery.camera.projection(width,height)*gallery.camera.view();
    for (int row=0; row<5; ++row) for (int col=0; col<5; ++col) {
        // The expected placement is independent of the production layout.
        const auto clip = vp*glm::vec4((col-2)*2.4f,(row-2)*2.4f,0,1);
        const auto pixel = (glm::vec2(clip)/clip.w*.5f+.5f)*glm::vec2(width,height);
        const auto expected = std::lround(255.*.25*(mode==MaterialView::Metallic?row:col));
        checks.rgb("gallery factor byte",backPixel(static_cast<int>(pixel.x),static_cast<int>(pixel.y)),
                   Rgb(double(expected)),1,0);
    }
    std::cout << "M3 gallery factor assertions=" << checks.count << '\n';
}

} // namespace renderlab
