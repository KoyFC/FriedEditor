#pragma once

#include "fried/editor/player_session.h"
#include "fried/editor/viewport3d.h"

#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace fried::editor
{
    // How far along a ray it meets the box of an object's mesh in the object's own axes, or nothing when it misses. From inside the box it is where the ray leaves it.
    std::optional<double> rayHitsBox(const double *origin, const double *direction, const ObjectBounds3D &object);

    // The object seen under a point of the frame: the one whose box the ray through it meets first. An object without a mesh is its marker on the frame, at the distance of its origin.
    std::optional<std::string> pick3D(const Viewport3D &view, const std::vector<ObjectBounds3D> &objects, double frameX, double frameY,
                                      const std::function<bool(const std::string &)> &isPickable);
}
