#include "asset_memory.hpp"

#include <iostream>
#include <stdexcept>
#include <string_view>
#include <utility>

#ifdef __APPLE__
#include <sys/resource.h>
#endif

namespace {
using namespace renderlab;

void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

void measure(const std::filesystem::path& path, bool release) {
    // Identical production importer and file for both cases: keep models as in
    // M5, or perform the same post-upload metadata extraction used by AssetScene.
    auto old = importAsset(path);
    const auto payload = assetPayloadCapacity(old);
    AssetMetadata metadata;
    if (release) metadata = takeAssetMetadata(std::move(old));
    const auto retained = assetPayloadCapacity(old);
    auto next = importAsset(path);
    const auto overlap = retained + assetPayloadCapacity(next);
    if (release) metadata = takeAssetMetadata(std::move(next));
    old = std::move(next);
    check(!release || metadata.releasedPayload == payload, "metadata remembers released CPU payload");
    std::cout << "mode=" << (release ? "release" : "keep") << " importedPayload=" << payload
              << " oldPlusCandidate=" << overlap << " retainedPayload=" << assetPayloadCapacity(old);
#ifdef __APPLE__
    rusage usage{};
    if (getrusage(RUSAGE_SELF, &usage) == 0) std::cout << " peakRSSBytes=" << usage.ru_maxrss;
#endif
    std::cout << '\n';
}

void checkPlan(const std::filesystem::path& models) {
    auto bottle = importAsset(models / "WaterBottle/WaterBottle.glb");
    const auto plan = planAssetUpload(bottle);
    check(plan.textures.size() == 4 && plan.storage.textureBytes == 89478480, "WaterBottle mip storage");
    check(plan.storage.vertexBytes == 2631 * sizeof(Vertex) && plan.storage.indexBytes == 4510 * 3 * 4,
          "uploaded split vertices and 32-bit indices");
    const auto capacity = assetPayloadCapacity(bottle);
    const auto info = takeAssetMetadata(std::move(bottle));
    check(info.releasedPayload == capacity && assetPayloadCapacity(bottle) == 0, "all payload capacity released");
    check(info.vertices == 2631 && info.triangles == 4510 && info.geometricNormalFaces == 80 &&
          info.imageSizes.size() == 4 && info.materials.at(0).texture(TextureSlot::Normal).has_value() &&
          info.imageSizes.at(0) == glm::ivec2(2048), "inspector facts preserved");

    auto diagnostic = importAsset(models / "diagnostic/diagnostic.gltf");
    const auto base = planAssetUpload(diagnostic);
    check(base.textures.size() == 3 && base.storage.textureBytes == 48 && base.storage.vertexBytes == 8*sizeof(Vertex) &&
          base.storage.indexBytes == 48, "texture semantics and node mesh sharing");
    const auto limit = plan.storage.total() + base.storage.total();
    check(planAssetUpload(diagnostic, plan.storage.total(), limit).storage.total() == base.storage.total(),
          "exact overlap budget accepted");
    bool rejected = false;
    try { (void)planAssetUpload(diagnostic, plan.storage.total(), limit - 1); }
    catch (const std::runtime_error& e) { rejected = std::string_view(e.what()).starts_with("Asset switch GPU budget exceeded"); }
    check(rejected, "overlap budget one byte short");

    AssetData rectangular;
    rectangular.images.push_back({"non-square", 7, 3, {}});
    rectangular.materials.emplace_back();
    rectangular.materials[0].textures[0] = TextureBinding{};
    check(planAssetUpload(rectangular).storage.textureBytes == (7*3 + 3*1 + 1)*4, "rectangular odd mip chain");
    rectangular.materials[0].textures[4] = TextureBinding{};
    check(planAssetUpload(rectangular).textures.size() == 1, "shared transfer function and sampler");
    rectangular.materials[0].textures[4]->sampler.wrapS = 33071;
    check(planAssetUpload(rectangular).textures.size() == 2, "distinct sampler needs independent storage");
    rectangular.images[0].width = 8192;
    rectangular.images[0].height = 8192;
    rejected = false;
    try { (void)planAssetUpload(rectangular); }
    catch (const std::runtime_error& e) { rejected = std::string_view(e.what()).find("512 MiB") != std::string_view::npos; }
    check(rejected, "per-model texture cap before GPU allocation");
}
} // namespace

int main(int argc, char** argv) {
    try {
        if (argc < 2 || argc > 3) throw std::invalid_argument("Expected models directory [keep|release]");
        const std::filesystem::path models(argv[1]);
        if (argc == 2) checkPlan(models);
        else {
            const std::string_view mode(argv[2]);
            if (mode != "keep" && mode != "release") throw std::invalid_argument("Expected keep or release");
            measure(models / "WaterBottle/WaterBottle.glb", mode == "release");
        }
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
