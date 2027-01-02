// Gives a model the shape its pictures show: stones that stand out of a wall. The heights come from a picture made for it on the player's own computer
// (docs/plan-enhancements.md); the model is the player's own, changed when it is loaded and never written down. Rules of our own (I):
//  - every surface with a picture of heights is cut into small triangles, and each corner goes out or in along the way the surface faces there;
//  - edges are cut by their length alone, so that two surfaces that share one are cut alike, and corners in one place go to one place: nothing opens;
//  - an edge that only one surface has (a neighbouring model may meet it, or the ground) stays where it is, and what is near it moves less.
#pragma once

#include "ash/Export.h"
#include "ash/nif/NifScene.h"

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace ash::nif {

struct HeightPicture {
    uint32_t width = 0, height = 0;
    std::vector<uint8_t> high;  // width * height, rows from the top; the lighter the farther out
};

struct ReliefOptions {
    float depth = 5.f;        // from the deepest joint to the farthest stone, in the data's units (1.4 cm)
    float surface = 0.85f;    // how high of that the model's own surface is: nearly all goes inwards, so that no stone comes through a door frame before it
    float edge = 3.f;         // no edge longer than this
    float keep = 5.f;         // so far from a fixed edge before it moves as much as it should
    size_t mostCorners = 60000;  // for a part; with more the triangles are larger
};

// heights: the picture for a texture by the name the model has for it, or null. The parts are changed in place, with new normals. False, and nothing changed,
// if none has heights.
ASH_API bool raiseRelief(std::vector<MeshPart>& parts, const std::function<const HeightPicture*(const std::string& texture)>& heights, const ReliefOptions& options = {});

// The raised ones of the parts as bytes for a file of ours, each with its place among them, and back again: false, and nothing changed, if it is not one
// of these, or is of other parts.
ASH_API std::vector<uint8_t> packRelief(const std::vector<MeshPart>& parts, const std::vector<bool>& raised);
ASH_API bool unpackRelief(const std::vector<uint8_t>& bytes, std::vector<MeshPart>& parts);

}  // namespace ash::nif
