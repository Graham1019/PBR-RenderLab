#include "shadow_smoke.hpp"

#include "asset_gpu.hpp"
#include "brdf_reference.hpp"
#include "cli.hpp"
#include "environment.hpp"
#include "hdr.hpp"
#include "pbr_scene.hpp"
#include "shadow.hpp"
#include <glm/ext/matrix_clip_space.hpp>
#include <glm/ext/matrix_transform.hpp>
#include <glm/geometric.hpp>
#include <glm/matrix.hpp>
#include <glm/vec2.hpp>
#include <glm/vec4.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace renderlab {
namespace {
using reference::Rgb;
constexpr int width=257, center=width/2;
constexpr glm::mat4 identity(1.f);
constexpr glm::vec3 eye{0,0,2};
constexpr glm::vec3 ray{.7f,0,-1};
constexpr Rgb albedo{.6,.45,.32};
constexpr Rgb emission{.13,.21,.3};

struct Checks {
    int count{};
    void require(bool passed, const char* name) {
        ++count;
        if (!passed) throw std::runtime_error(std::string("Shadow assertion failed: ")+name);
    }
    void pixel(const char* name, Rgb measured, Rgb expected, double tolerance=.0005) {
        std::cout << "Shadow " << name << " measured=" << measured.r << ',' << measured.g << ',' << measured.b
                  << " expected=" << expected.r << ',' << expected.g << ',' << expected.b << " +/-" << tolerance << '\n';
        require(glm::all(glm::lessThanEqual(glm::abs(measured-expected),Rgb(tolerance))),name);
    }
};

AssetGpu quad(const std::filesystem::path& shaders, glm::vec3 translation, glm::vec3 scale, Rgb emitted={}) {
    AssetData data;
    auto& material=data.materials.emplace_back();
    material.baseColorFactor=glm::vec4(glm::vec3(albedo),1);
    material.metallicFactor=0;
    material.roughnessFactor=.65f;
    material.emissiveFactor=glm::vec3(emitted);
    auto& mesh=data.meshes.emplace_back().primitives.emplace_back().geometry;
    mesh.vertices={{{-1,-1,0},{0,0,1},{0,0}},{{1,-1,0},{0,0,1},{1,0}},
                   {{1,1,0},{0,0,1},{1,1}},{{-1,1,0},{0,0,1},{0,1}}};
    mesh.indices={0,1,2,0,2,3};
    data.nodes.emplace_back().world=glm::translate(identity,translation);
    auto& child=data.nodes.emplace_back();
    child.parent=0;
    child.mesh=0;
    child.local=glm::scale(identity,scale);
    child.world=data.nodes[0].world*child.local;
    return AssetGpu(shaders,data);
}

int pixelX(double world) { return static_cast<int>((world*.5+.5)*width); }
double worldX(int x) { return 2.*(x+.5)/width-1.; }

struct MiddleRow {
    std::array<float,4*width> rgba{};
    Rgb at(int x=center) const {
        return {rgba.at(4*x),rgba.at(4*x+1),rgba.at(4*x+2)};
    }
};

MiddleRow draw(const HdrTarget& hdr, const AssetGpu& receiver, const Lighting& lights,
               const ShadowSettings& shadow, const IblSettings& ibl = {}, const AssetGpu* blocker=nullptr) {
    const auto view=glm::lookAt(eye,glm::vec3(0),glm::vec3(0,1,0));
    const auto projection=glm::ortho(-1.f,1.f,-1.f,1.f,.1f,4.f);
    hdr.begin();
    receiver.draw(view,projection,MaterialView::Lit,false,lights,eye,ibl,shadow);
    if (blocker) blocker->draw(view,projection,MaterialView::Lit,false,lights,eye,ibl,shadow);
    hdr.bindRead();
    MiddleRow row;
    glReadPixels(0,center,width,1,GL_RGBA,GL_FLOAT,row.rgba.data());
    return row;
}

struct Depth {
    int side;
    std::vector<float> values;
    float at(int x, int y) const { return values.at(static_cast<std::size_t>(y)*side+x); }
};

Depth readDepth(const ShadowMap& map) {
    glBindFramebuffer(GL_READ_FRAMEBUFFER,map.framebuffer());
    Depth image{map.resolution(),std::vector<float>(static_cast<std::size_t>(map.resolution())*map.resolution())};
    glReadPixels(0,0,image.side,image.side,GL_DEPTH_COMPONENT,GL_FLOAT,image.values.data());
    return image;
}

glm::dvec3 projected(const ShadowMap& map, Rgb world) {
    const auto clip=glm::dmat4(map.matrix())*glm::dvec4(world,1);
    return .5*(glm::dvec3(clip)/clip.w+1.);
}

Rgb directional(int x, Rgb direction=Rgb(ray)) {
    return reference::evaluate({albedo,0,.65},{0,0,1},Rgb(eye)-Rgb(worldX(x),0,0),-direction).direct();
}

void checkPassStates(Checks& c, const ShadowMap& map, const HdrTarget& hdr) {
    std::array<GLint,4> viewport{};
    std::array<GLboolean,4> colors{};
    GLint drawBuffer{},readBuffer{},fbo{};
    glGetIntegerv(GL_VIEWPORT,viewport.data());
    glGetIntegerv(GL_DRAW_BUFFER,&drawBuffer);
    glGetIntegerv(GL_READ_BUFFER,&readBuffer);
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING,&fbo);
    GLboolean depthWrite{};
    glGetBooleanv(GL_DEPTH_WRITEMASK,&depthWrite);
    c.require(viewport==std::array<GLint,4>{0,0,map.resolution(),map.resolution()} &&
              fbo==static_cast<GLint>(map.framebuffer()) && drawBuffer==GL_NONE && readBuffer==GL_NONE &&
              glIsEnabled(GL_DEPTH_TEST) && depthWrite,"depth-only pass state");
    hdr.begin();
    glGetIntegerv(GL_VIEWPORT,viewport.data());
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING,&fbo);
    glGetBooleanv(GL_COLOR_WRITEMASK,colors.data());
    glGetBooleanv(GL_DEPTH_WRITEMASK,&depthWrite);
    GLint depthFunc{},cullFace{};
    glGetIntegerv(GL_DEPTH_FUNC,&depthFunc);
    glGetIntegerv(GL_CULL_FACE_MODE,&cullFace);
    c.require(viewport==std::array<GLint,4>{0,0,width,width} &&
              fbo==static_cast<GLint>(hdr.framebuffer()) && depthWrite &&
              depthFunc==GL_LESS && glIsEnabled(GL_DEPTH_TEST) && glIsEnabled(GL_CULL_FACE) && cullFace==GL_BACK &&
              !glIsEnabled(GL_BLEND) && !glIsEnabled(GL_FRAMEBUFFER_SRGB) && !glIsEnabled(GL_SCISSOR_TEST) &&
              std::all_of(colors.begin(),colors.end(),[](GLboolean bit){return bit==GL_TRUE;}),"restored HDR pass state");
}

void checkPcf(const ShadowMap& map, const Depth& depths, const MiddleRow& row, float bias, Checks& checks) {
    // Compare a complete 3x3 vote at the geometric edge. Texel centers are read
    // from the real 24-bit depth map; the CPU independently computes the nine votes.
    for (int x=pixelX(.06); x<=pixelX(.4); ++x) {
        const auto p=projected(map,{worldX(x),0,0});
        const int ix=static_cast<int>(p.x*depths.side), iy=static_cast<int>(p.y*depths.side);
        int lit=0;
        for (int j=-1; j<=1; ++j)
            for (int i=-1; i<=1; ++i)
                lit+=p.z-static_cast<double>(bias)<=depths.at(ix+i,iy+j);
        if (lit==0 || lit==9) continue;
        std::cout << "Shadow PCF edge x=" << x << " CPU lit taps=" << lit << "/9\n";
        checks.pixel("PCF edge votes",row.at(x),directional(x)*(lit/9.));
        return;
    }
    checks.require(false,"PCF edge found");
}

void checkSourceIsolation(const std::filesystem::path& shaders, const HdrTarget& hdr,
                          ShadowSettings shadow, Checks& c) {
    const auto glowing=quad(shaders,glm::vec3(0),glm::vec3(1),emission);
    Lighting lights;
    // Keep the shadow sampler enabled while zero directional intensity isolates each source.
    lights.directional={true,ray,{1,1,1},0};
    IblSettings ibl;
    auto independent = [&](const char* name,Rgb expected,double tolerance=.0005) {
        shadow.enabled=false;
        const auto without=draw(hdr,glowing,lights,shadow,ibl).at();
        shadow.enabled=true;
        const auto with=draw(hdr,glowing,lights,shadow,ibl).at();
        c.pixel(name,with,expected,tolerance);
        c.pixel("independent of shadow toggle",with,without);
    };
    independent("emissive survives shadow",emission);
    lights.points[0]={true,{0,0,1},{.5,.8,.7},1.f,.5f};
    const auto point=reference::evaluate({albedo,0,.65},{0,0,1},{0,0,1},{0,0,1}).direct({.5,.8,.7});
    independent("point light survives shadow",emission+point);
    lights.points[0].enabled=false;
    constexpr Rgb sky{2.,.75,1.};
    Panorama constant{8,4,{}};
    for (int i=0; i<constant.width*constant.height; ++i) {
        for (int k=0; k<3; ++k) constant.rgb.push_back(static_cast<float>(sky[k]));
    }
    const Environment env(shaders,constant,{16,4,16,16,64});
    ibl.environment=&env;
    ibl.specular=false;
    independent("IBL survives shadow",emission+.96*albedo*sky,.004);
}

void checkOwnership(const std::filesystem::path& shaders, Checks& c) {
    GLuint depth{},fbo{};
    {
        ShadowMap source(shaders);
        source.resize(64);
        const GLuint original=source.depth();
        const GLuint originalFbo=source.framebuffer();
        source.resize(64);
        c.require(source.depth()==original && source.framebuffer()==originalFbo,"same resolution retains resources");
        bool rejected=false;
        try { source.resize(47); } catch (const std::invalid_argument&) { rejected=true; }
        c.require(rejected && source.depth()==original && source.resolution()==64,"bad resize preserves map");
        ShadowMap temp(std::move(source));
        c.require(source.depth()==0 && temp.depth()==original,"move construction");
        ShadowMap target(shaders);
        target.resize(32);
        const GLuint replaced=target.depth();
        target=std::move(temp);
        c.require(!glIsTexture(replaced) && temp.depth()==0 && target.depth()==original,"move assignment");
        auto* alias=&target;
        target=std::move(*alias);
        c.require(target.depth()==original && target.framebuffer()==originalFbo,"self move retains map");
        target.resize(128);
        depth=target.depth();
        fbo=target.framebuffer();
        c.require(!glIsTexture(original) && !glIsFramebuffer(originalFbo) &&
                  glIsTexture(depth) && glIsFramebuffer(fbo),"resize replaced FBO and depth");
    }
    c.require(!glIsTexture(depth) && !glIsFramebuffer(fbo),"scope released FBO and depth");
}

} // namespace

void setReceiverPose(PbrScene& gallery, ReceiverPose pose, float aspect) {
    gallery.setSingleSphere(true, aspect);
    gallery.camera.reset();
    if (pose == ReceiverPose::Orbit) {
        gallery.camera.orbit(45, 0);
    } else {
        gallery.camera.orbit(-37, 5);
        gallery.camera.zoom(1);
    }
}

void verifyReceiverPixel(const PbrScene& gallery, const HdrTarget& hdr, ReceiverPose pose) {
    Checks c;
    c.require(glm::length(gallery.boundsLow() - glm::vec3(-2.3f, -2.3f, -1.6f)) < 1.e-5f &&
              glm::length(gallery.boundsHigh() - glm::vec3(2.3f, 2.3f, 1.f)) < 1.e-5f,
              "single-sphere receiver layout selected");
    const auto& camera = gallery.camera;
    const glm::dmat4 view(camera.view());
    const glm::dmat4 vp = glm::dmat4(camera.projection(hdr.width(), hdr.height())) * view;
    const glm::dvec3 probe = pose == ReceiverPose::Orbit ? glm::dvec3(-2.2, 2.0, -1.6) : glm::dvec3(2.05, -2.1, -1.6);
    const auto clip = vp * glm::dvec4(probe, 1);
    const glm::dvec3 ndc = glm::dvec3(clip) / clip.w;
    c.require(clip.w > 0 && std::abs(ndc.x) < 1 && std::abs(ndc.y) < 1, "receiver probe in XY field of view");

    // Intersect the ray through the selected pixel *center* with the actual board plane.
    // A slanted board has a different depth at the rounded pixel than at the nominal probe.
    const glm::dvec2 size(hdr.width(), hdr.height());
    const glm::ivec2 pixel((glm::dvec2(ndc) + 1.) * .5 * size);
    const glm::dvec2 pixelNdc = 2. * (glm::dvec2(pixel) + .5) / size - 1.;
    const auto unprojected = glm::inverse(vp) * glm::dvec4(pixelNdc, 0, 1);
    const glm::dvec3 eyePosition(camera.position());
    const auto direction = glm::normalize(glm::dvec3(unprojected) / unprojected.w - eyePosition);
    c.require(direction.z < 0 && eyePosition.z > probe.z, "receiver front face toward pixel");
    const double path = (probe.z - eyePosition.z) / direction.z;
    const auto hit = eyePosition + path * direction;
    c.require(std::abs(hit.x) < 2.3 && std::abs(hit.y) < 2.3, "pixel inside single-sphere receiver");
    const double closest = std::clamp(-glm::dot(eyePosition, direction), 0., path);
    const double sphereDistance = glm::length(eyePosition + closest * direction);
    c.require(sphereDistance > 1.01, "receiver pixel ray misses sphere");

    const auto& sun = gallery.lights.directional;
    const auto toSun = glm::normalize(-glm::dvec3(sun.direction));
    c.require(glm::length(hit + std::max(0., -glm::dot(hit, toSun)) * toSun) > 1.01,
              "receiver pixel outside sphere shadow");
    constexpr reference::Surface board{Rgb(.32), 0, .85};
    const glm::dvec3 normal(0, 0, 1), toEye = eyePosition - hit;
    Rgb expected = reference::evaluate(board, normal, toEye, toSun).direct(Rgb(sun.color) * double(sun.intensity));
    for (const auto& point : gallery.lights.points) {
        if (!point.enabled) continue;
        const auto toLight = glm::dvec3(point.position) - hit;
        const auto incident = reference::pointIncident(Rgb(point.color), point.intensity, glm::length(toLight), point.minDistance);
        expected += reference::evaluate(board, normal, toEye, toLight).direct(incident);
    }
    const auto hitClip = vp * glm::dvec4(hit, 1);
    const double expectedDepth = .5 * (hitClip.z / hitClip.w + 1.);
    float depth{};
    std::array<float,4> rgba{};
    hdr.bindRead();
    glReadPixels(pixel.x, pixel.y, 1, 1, GL_DEPTH_COMPONENT, GL_FLOAT, &depth);
    glReadPixels(pixel.x, pixel.y, 1, 1, GL_RGBA, GL_FLOAT, rgba.data());
    glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
    glReadBuffer(GL_BACK);
    c.require(glGetError() == GL_NO_ERROR, "receiver attachment readback");
    std::cout << std::setprecision(9) << "Receiver camera yaw=" << camera.yawDegrees() << " pitch=" << camera.pitchDegrees()
              << " distance=" << camera.distance() << " near=" << camera.nearPlane() << " far=" << camera.farPlane()
              << " probeNdc=" << ndc.x << ',' << ndc.y << ',' << ndc.z << " framebuffer=" << hdr.width() << 'x' << hdr.height()
              << " pixel(bottom-left)=" << pixel.x << ',' << pixel.y << " boardHit=" << hit.x << ',' << hit.y << ',' << hit.z
              << " sphereRayDistance=" << sphereDistance << " eyeDepth=" << hitClip.w << " expectedDepth=" << expectedDepth
              << " depth=" << depth << " HDR=" << rgba[0] << ',' << rgba[1] << ',' << rgba[2] << '\n';
    c.require(depth < 1.f && expectedDepth > 0. && expectedDepth < 1. && std::abs(depth - expectedDepth) < 2.e-5,
              "receiver camera depth");
    c.pixel("receiver camera HDR", Rgb(rgba[0], rgba[1], rgba[2]), expected);
    std::cout << "Receiver camera assertions=" << c.count << " PASS\n";
}

void verifyShadow(const std::filesystem::path& assets) {
    const auto shaders=assets/"shaders";
    Checks c;
    checkOwnership(shaders,c);
    ShadowMap map(shaders);
    map.resize(128);
    const auto vp=fitShadow({-1,-1,0},{1,1,.63},ray);
    ShadowSettings shadow;
    shadow.enabled=true;
    shadow.map=&map;
    shadow.resolution=map.resolution();
    shadow.pcf=false;
    shadow.bias=.008f;
    HdrTarget hdr;
    hdr.resize(width,width,GL_RGBA32F);
    const auto plane=quad(shaders,glm::vec3(0),glm::vec3(1));
    // Center moves 0.42 along X as the ray descends 0.6 m; the camera sees
    // the blocker at -0.42 while the shadow falls on the receiver at x=0.
    const auto blocker=quad(shaders,{-.42f,0,.6f},{.135f,.31f,.65f});
    const auto moved=quad(shaders,{.4f,0,.6f},{.135f,.31f,.65f});
    Lighting lights;
    lights.directional={true,ray,{1,1,1},1};

    map.begin(vp);
    const auto empty=readDepth(map);
    c.require(std::all_of(empty.values.begin(),empty.values.end(),[](float z){return z==1.f;}),"empty depth is one");
    checkPassStates(c,map,hdr);
    c.pixel("empty map lit",draw(hdr,plane,lights,shadow).at(),directional(center));

    map.begin(vp);
    plane.drawDepth(map);
    blocker.drawDepth(map);
    const auto depths=readDepth(map);
    const auto p=projected(map,{0,0,0});
    const int sx=static_cast<int>(p.x*depths.side), sy=static_cast<int>(p.y*depths.side);
    const auto blockerDepth=projected(map,{-.42,0,.6}).z;
    const double stored=depths.at(sx,sy);
    std::cout << "Shadow depth texel (" << sx << ',' << sy << ")=" << stored << " blocker=" << blockerDepth
              << " receiver=" << p.z << '\n';
    c.require(std::abs(stored-blockerDepth)<.008 && stored < p.z-.1,"transformed blocker depth");
    const auto bounds=std::minmax_element(depths.values.begin(),depths.values.end());
    c.require(*bounds.first>=0.f && *bounds.first<.9f && *bounds.second==1.f,"depth contains scene and clear");
    const auto hard=draw(hdr,plane,lights,shadow,{},&blocker);
    c.pixel("hard occluded",hard.at(),Rgb(0));
    const int exposed=pixelX(.55);
    c.pixel("hard lit",hard.at(exposed),directional(exposed));
    shadow.enabled=false;
    c.pixel("disabled restores directional",draw(hdr,plane,lights,shadow,{},&blocker).at(),directional(center));
    shadow.enabled=true;
    shadow.pcf=true;
    checkPcf(map,depths,draw(hdr,plane,lights,shadow,{},&blocker),shadow.bias,c);
    shadow.pcf=false;

    checkSourceIsolation(shaders,hdr,shadow,c);
    map.begin(vp);
    plane.drawDepth(map);
    moved.drawDepth(map);
    c.pixel("moved blocker restores light",draw(hdr,plane,lights,shadow,{},&moved).at(),directional(center));

    // Use normal incidence and a known physical separation to avoid bias
    // observations depending on neighboring texels of a slanted receiver.
    constexpr glm::vec3 down{0,0,-1};
    lights.directional.direction=down;
    const auto close=quad(shaders,{0,0,.001f},{.2f,.2f,1});
    map.begin(fitShadow({-1,-1,-.25},{1,1,.25},down));
    close.drawDepth(map);
    shadow.bias=0.f;
    c.pixel("zero bias retains near occluder",draw(hdr,plane,lights,shadow).at(),Rgb(0));
    shadow.bias=.01f;
    c.pixel("bias releases near occluder",draw(hdr,plane,lights,shadow).at(),directional(center,Rgb(down)));

    // All receiver pixels lie *behind* the fitted interval in light space.
    // A depth test lacking the Z-range check would shadow the central receiver.
    map.begin(fitShadow({-.3,-.3,.4},{.3,.3,.6},down));
    const auto near=quad(shaders,{0,0,.5},{.28f,.28f,1});
    near.drawDepth(map);
    c.require(projected(map,{0,0,0}).z>1.,"probe behind shadow far plane");
    c.pixel("outside light frustum",draw(hdr,plane,lights,shadow).at(),directional(center,Rgb(down)));
    glBindFramebuffer(GL_FRAMEBUFFER,0);
    c.require(glGetError()==GL_NO_ERROR,"depth and color operations complete");
    std::cout << "M5 shadow assertions=" << c.count << " PASS\n";
}

} // namespace renderlab
