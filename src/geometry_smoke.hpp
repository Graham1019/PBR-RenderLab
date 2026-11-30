#pragma once

namespace renderlab {

class GeometryProgram;

// Uses the production render state, viewport and default double-buffered framebuffer.
// Call on the last smoke frame, before ImGui or buffer swap.
void verifyGeometryPixels(const GeometryProgram& program, int width, int height);

} // namespace renderlab
