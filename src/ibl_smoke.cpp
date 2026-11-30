#include "ibl_smoke.hpp"
#include "asset_gpu.hpp"
#include "environment.hpp"
#include "hdr.hpp"
#include "ibl_reference.hpp"

#include <glm/ext/matrix_clip_space.hpp>
#include <glm/ext/matrix_transform.hpp>

#include <array>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <stdexcept>

namespace renderlab {
namespace {
using reference::Rgb;
constexpr glm::mat4 identity(1.f);
constexpr Rgb constant{2.0, .75, 4.0};
constexpr Rgb pedestal{1.5,1.25,1.75};
constexpr Rgb emission{.1,.2,.3};

struct Checks {
    int count{};
    void require(bool ok, const char* name) {
        ++count;
        if (!ok) throw std::runtime_error(std::string("IBL assertion failed: ") + name);
    }
    void pixel(const char* name, Rgb value, Rgb expected, double tolerance) {
        std::cout << std::setprecision(7) << "IBL " << name << " measured=" << value.r << ',' << value.g
                  << ',' << value.b << " expected=" << expected.r << ',' << expected.g << ',' << expected.b
                  << " +/-" << tolerance << '\n';
        require(glm::all(glm::lessThanEqual(glm::abs(value-expected),Rgb(tolerance))), name);
    }
};

Panorama makePanorama(bool directional) {
    Panorama p{128,64,{}};
    p.rgb.reserve(static_cast<std::size_t>(3*p.width*p.height));
    for (int y=0; y<p.height; ++y) {
        const double polar = std::numbers::pi * (y+.5)/p.height;
        for (int x=0; x<p.width; ++x) {
            const double longitude = 2*std::numbers::pi*((x+.5)/p.width-.5);
            const Rgb dir(std::cos(longitude)*std::sin(polar),std::cos(polar),
                          std::sin(longitude)*std::sin(polar));
            const auto rgb = directional ? pedestal+dir : constant;
            for (int k=0; k<3; ++k) p.rgb.push_back(static_cast<float>(rgb[k]));
        }
    }
    return p;
}

struct Image {
    int side;
    std::vector<float> rgba;
    Rgb at(int x, int y) const {
        const auto i = static_cast<std::size_t>(y*side+x)*4;
        return {rgba.at(i),rgba.at(i+1),rgba.at(i+2)};
    }
};

Image readTexture(GLuint id, GLenum imageTarget, int level) {
    const bool cube = imageTarget!=GL_TEXTURE_2D;
    const GLenum target = cube ? GL_TEXTURE_CUBE_MAP : GL_TEXTURE_2D;
    GLint previous{}, side{}, height{};
    glGetIntegerv(cube ? GL_TEXTURE_BINDING_CUBE_MAP : GL_TEXTURE_BINDING_2D, &previous);
    glBindTexture(target,id);
    glGetTexLevelParameteriv(imageTarget,level,GL_TEXTURE_WIDTH,&side);
    glGetTexLevelParameteriv(imageTarget,level,GL_TEXTURE_HEIGHT,&height);
    if (side<=0 || height!=side || side>1024) throw std::runtime_error("Unexpected IBL test texture dimensions");
    Image image{side,std::vector<float>(static_cast<std::size_t>(side)*side*4)};
    glGetTexImage(imageTarget,level,GL_RGBA,GL_FLOAT,image.rgba.data());
    glBindTexture(target,static_cast<GLuint>(previous));
    if (glGetError()!=GL_NO_ERROR) throw std::runtime_error("IBL GL texture float readback failed");
    return image;
}

void checkConstant(const Environment& env, Checks& checks) {
    for (int f=0; f<6; ++f) {
        const auto face = GL_TEXTURE_CUBE_MAP_POSITIVE_X+f;
        const auto input = readTexture(env.radiance(),face,0);
        checks.pixel("constant source",input.at(2,3),constant,.003);
        const auto diffuse = readTexture(env.irradiance(),face,0);
        checks.pixel("constant E over pi",diffuse.at(1,2),constant,.007);
        for (int mip=0; mip<env.levels(); ++mip) {
            const auto spec = readTexture(env.prefiltered(),face,mip);
            checks.pixel("constant GGX mip",spec.at(spec.side/2,spec.side/2),constant,.012);
        }
    }
}

void checkDirections(const Environment& env, Checks& checks) {
    // Find an off-axis ray using each OpenGL face's forward, screen-right,
    // and screen-up axes. This tests local face orientation as well as face order.
    struct Axes { Rgb forward, right, up; };
    constexpr Axes axes[] = {
        {{1,0,0},{0,0,-1},{0,-1,0}}, {{-1,0,0},{0,0,1},{0,-1,0}},
        {{0,1,0},{1,0,0},{0,0,1}}, {{0,-1,0},{1,0,0},{0,0,-1}},
        {{0,0,1},{1,0,0},{0,-1,0}}, {{0,0,-1},{-1,0,0},{0,-1,0}}
    };
    for (int f=0; f<6; ++f) {
        const auto face = GL_TEXTURE_CUBE_MAP_POSITIVE_X+f;
        for (bool diffuse : {false,true}) {
            const auto image = readTexture(diffuse ? env.irradiance() : env.radiance(),face,0);
            const int x=3*image.side/4, y=image.side/4;
            const double s=2*(x+.5)/image.side-1, t=2*(y+.5)/image.side-1;
            const auto dir = glm::normalize(axes[f].forward + axes[f].right*s + axes[f].up*t);
            // Integral of a first-order directional field against cos(theta)/pi scales it by 2/3.
            checks.pixel(diffuse ? "directional irradiance" : "cube face orientation",image.at(x,y),
                         pedestal+(diffuse ? 2./3. : 1.)*dir,diffuse ? .035 : .008);
        }
    }
    const auto sharp = readTexture(env.prefiltered(),GL_TEXTURE_CUBE_MAP_POSITIVE_Z,0);
    const auto rough = readTexture(env.prefiltered(),GL_TEXTURE_CUBE_MAP_POSITIVE_Z,env.levels()-1);
    // At alpha=1, V=N, GGX sampling produces a uniform L distribution; weighting by
    // N.L gives the same 2/3 first-harmonic factor. A box-filtered cube face misses it.
    checks.pixel("rough GGX convolution",rough.at(0,0),pedestal+Rgb(0,0,2./3.),.035);
    checks.require(sharp.at(sharp.side/2,sharp.side/2).b > rough.at(0,0).b+.22, "roughness changes prefilter");
}

void checkLut(const Environment& env, Checks& checks) {
    const auto lut = readTexture(env.lut(),GL_TEXTURE_2D,0);
    for (const auto location : {glm::dvec2(.3,.55),glm::dvec2(.73,.49),glm::dvec2(.56,.8)}) {
        const int x=static_cast<int>(location.x*lut.side), y=static_cast<int>(location.y*lut.side);
        const auto ab = reference::integrateEnvironmentBrdf((x+.5)/lut.side,(y+.5)/lut.side);
        const auto pixel = lut.at(x,y);
        checks.pixel("correlated LUT A B",{pixel.r,pixel.g,0},{ab.x,ab.y,0},.015);
    }
}

AssetGpu patch(const std::filesystem::path& shaders, glm::vec3 color, float metallic, float roughness,
               bool occluded, glm::vec3 emitted={}) {
    AssetData data;
    auto& material = data.materials.emplace_back();
    material.baseColorFactor = glm::vec4(color,1);
    material.metallicFactor = metallic;
    material.roughnessFactor = roughness;
    material.emissiveFactor = emitted;
    if (occluded) {
        data.images.push_back({"black AO",1,1,{0,0,0,255}});
        material.textures[static_cast<std::size_t>(TextureSlot::Occlusion)] = TextureBinding{};
    }
    auto& mesh = data.meshes.emplace_back().primitives.emplace_back().geometry;
    mesh.vertices = {{{-1,-1,0},{0,0,1},{0,0}},{{3,-1,0},{0,0,1},{1,0}},{{-1,3,0},{0,0,1},{0,1}}};
    mesh.indices = {0,1,2};
    data.nodes.emplace_back().mesh=0;
    return AssetGpu(shaders,data);
}

Rgb center(const HdrTarget& target) {
    target.bindRead();
    std::array<float,4> rgba{};
    glReadPixels(target.width()/2,target.height()/2,1,1,GL_RGBA,GL_FLOAT,rgba.data());
    return {rgba[0],rgba[1],rgba[2]};
}

void checkMaterial(const std::filesystem::path& shaders, const Environment& env,
                   const Environment& asymmetric, Checks& checks) {
    const glm::vec3 eye{.6f,0,.8f};
    const Rgb color{.4,.6,.8};
    Lighting lights;
    lights.directional={true,{0,0,-1},{1,1,1},1};
    const auto matte = patch(shaders,glm::vec3(color),0,.65f,false,glm::vec3(emission));
    const auto dark = patch(shaders,glm::vec3(color),0,.65f,true,glm::vec3(emission));
    const auto mirror = patch(shaders,{1,1,1},1,.1f,false);
    IblSettings s;
    s.environment=&env;
    HdrTarget out;
    out.resize(65,65,GL_RGBA32F);
    auto draw = [&](const AssetGpu& surface, MaterialView mode = MaterialView::Lit) {
        out.begin();
        surface.draw(identity,identity,mode,false,lights,eye,s);
        return center(out);
    };
    s.direct=false;
    s.specular=false;
    const auto diffuse = constant*color*.96;
    checks.pixel("material diffuse IBL",draw(matte,MaterialView::IblDiffuse),diffuse,.012);
    checks.pixel("AO modulates diffuse only",draw(dark,MaterialView::IblDiffuse),Rgb(0),.0001);
    s.diffuse=false;
    checks.pixel("emissive isolated",draw(dark),emission,.0001);
    checks.pixel("all off black",draw(mirror),Rgb(0),.0001);
    s.direct=true;
    const Rgb n(0,0,1);
    const auto direct = reference::evaluate({color,0,.65},n,Rgb(eye),n).direct();
    checks.pixel("AO preserves direct and emission",draw(dark),direct+emission,.001);
    s.direct=false;
    s.specular=true;
    const auto ab = reference::integrateEnvironmentBrdf(.8,.65);
    const auto spec = constant*(.04*ab.x+ab.y);
    checks.pixel("material split sum",draw(matte,MaterialView::IblSpecular),spec,.007);
    checks.pixel("AO preserves specular IBL",draw(dark,MaterialView::IblSpecular),spec,.007);
    s.direct=s.diffuse=true;
    checks.pixel("combined source sum",draw(matte),direct+emission+spec+diffuse,.014);
    s.intensity=2;
    checks.pixel("environment intensity only",draw(matte),direct+emission+2.*(spec+diffuse),.024);

    s.environment=&asymmetric;
    s.intensity=1;
    s.direct=s.diffuse=false;
    // For V=(.6,0,.8), N=+Z, reflected incident direction is (-.6,0,.8).
    // A 90-degree positive scene yaw moves the query to (-.8,0,-.6).
    // r=.1 is narrowly filtered; with F0=1 its white-furnace response is ~1.
    checks.pixel("reflection direction",draw(mirror),pedestal+Rgb(-.6,0,.8),.025);
    s.rotationDegrees=90;
    checks.pixel("rotated reflection",draw(mirror),pedestal+Rgb(-.8,0,-.6),.025);

    EnvironmentBackground background(shaders);
    auto sky = [&](const glm::mat4& view) {
        out.begin();
        background.draw(s,view,glm::perspective(glm::radians(55.f),1.f,.1f,50.f));
        return center(out);
    };
    checks.pixel("rotated sky",sky(identity),pedestal+Rgb(1,0,0),.012);
    checks.pixel("translation-invariant sky",sky(glm::translate(identity,{4,-3,12})),pedestal+Rgb(1,0,0),.012);
    s.background=false;
    out.begin();
    const auto clear=center(out);
    checks.pixel("background disabled",sky(identity),clear,.0001);
}

} // namespace

void verifyIbl(const std::filesystem::path& assets, const Environment& displayEnvironment) {
    const auto shaders = assets/"shaders";
    Checks checks;
    const BakeConfig fixture{32,8,32,32,256};
    const Environment fixed(shaders,makePanorama(false),fixture);
    checkConstant(fixed,checks);
    const Environment directional(shaders,makePanorama(true),fixture);
    checkDirections(directional,checks);
    checkLut(displayEnvironment,checks);
    checkMaterial(shaders,fixed,directional,checks);
    glBindFramebuffer(GL_FRAMEBUFFER,0);
    checks.require(glGetError()==GL_NO_ERROR,"texture and pixel readbacks");
    std::cout << "M4 IBL assertions=" << checks.count << " PASS\n";
}

} // namespace renderlab
