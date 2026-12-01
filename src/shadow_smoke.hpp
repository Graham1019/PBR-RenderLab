#pragma once

#include <filesystem>

namespace renderlab {
enum class ReceiverPose;
class HdrTarget;
class PbrScene;

void verifyShadow(const std::filesystem::path& assets);
void setReceiverPose(PbrScene& gallery, ReceiverPose pose, float aspect);
void verifyReceiverPixel(const PbrScene& gallery, const HdrTarget& hdr, ReceiverPose pose);
}
