#pragma once

#include "fried/editor/viewport.h"
#include "fried/editor/viewport3d.h"

#include <array>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace fried::editor
{
    // The six sides of the cube, named by the direction of their normal in the world: x right, y up and z forward.
    enum class ViewFace
    {
        Right,
        Left,
        Top,
        Bottom,
        Back,
        Front
    };

    // A face of the cube that faces the camera, as a quad in frame pixels.
    struct ViewCubeFace
    {
        ViewFace m_face = ViewFace::Front;
        std::array<std::pair<double, double>, 4> m_corners;
        std::string m_label;
    };

    // A small cube in the corner of the 3D view that turns as the camera does: clicking a face looks at the scene from that side.
    class ViewCube
    {
    public:
        static constexpr double s_halfEdge = 28;
        static constexpr double s_margin = 14;

        static std::vector<ViewCubeFace> faces(const Viewport3D &camera);
        static std::optional<ViewFace> hit(const std::vector<ViewCubeFace> &faces, double frameX, double frameY);
        static DrawList draw(const std::vector<ViewCubeFace> &faces);

        // Moves the camera to look at what it targets from the face's side, keeping its distance.
        static void snap(Viewport3D &camera, ViewFace face);
    };
}
