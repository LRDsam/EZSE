#pragma once

#include "EZSE/Physics/Ray.h"

#include "EZSE/Math/Aabb.h"

#include <cstdint>
#include <optional>
#include <span>
#include <unordered_map>
#include <vector>

namespace ezse {

// Finds what lies near a place: cubic cells of cellSize meters in a hash table, and every id in
// the cells its bounding box touches. It knows ids and their Aabb, nothing else: the precise
// test against a shape is up to the user. The ids come from the user: small and close together
// (0, 1, 2 and on, reused after Remove), because the hash keeps data per id in vectors indexed by
// the id.
class SpatialHash {
public:
    // cellSize in meters, above 0.
    explicit SpatialHash(float cellSize);

    // Adds id with the cells that bounds touches. Once per id until Remove (asserts).
    void Insert(std::uint32_t id, const Aabb& bounds);

    // New bounds for an id that was inserted. Only stores them if it touches the same cells.
    void Move(std::uint32_t id, const Aabb& bounds);

    // Takes id out of all its cells. The id may be inserted again afterwards.
    void Remove(std::uint32_t id);

    // Clears out and fills it with every id whose Aabb overlaps bounds (touching counts), each
    // once, from low to high. The cells only make it fast: an id that shares a cell without
    // overlapping is left out. Changes nothing, so several threads may query at once while no
    // other function changes the hash.
    void Query(const Aabb& bounds, std::vector<std::uint32_t>& out) const;

    class RayWalk;

    // The cells along ray, nearest first, up to maxDistance (finite, in meters). See RayWalk.
    RayWalk WalkRay(const Ray& ray, float maxDistance) const;

private:
    // A cell: floor(position / cellSize) on each axis.
    struct Cell {
        std::int32_t x = 0;
        std::int32_t y = 0;
        std::int32_t z = 0;

        bool operator==(const Cell&) const = default;
    };

    // The cells an Aabb touches: from the cell of min up to and including the cell of max.
    struct CellRange {
        Cell min;
        Cell max;

        bool operator==(const CellRange&) const = default;
    };

    // What the hash knows about one id.
    struct Entry {
        Aabb bounds;           // for the overlap test in Query
        CellRange cells;       // where the id is, so Move and Remove only touch these cells
        bool inserted = false; // false before Insert and after Remove
    };

    float m_cellSize = 0.0f;
    std::unordered_map<std::uint64_t, std::vector<std::uint32_t>> m_cells; // key: KeyOf(cell)
    std::vector<Entry> m_entries;                                          // index: id

    Cell CellOf(const Vec3& position) const;      // floor(position / m_cellSize) per axis
    CellRange CellsOf(const Aabb& bounds) const;  // CellOf(min) and CellOf(max)
    static std::uint64_t KeyOf(const Cell& cell); // 21 bits per axis in one number
    void AddToCells(std::uint32_t id, const CellRange& cells);
    void RemoveFromCells(std::uint32_t id, const CellRange& cells);
};

// Walks a ray through the cells of a SpatialHash, one cell at a time, from near to far:
//
//     SpatialHash::RayWalk walk = hash.WalkRay(ray, maxDistance);
//     while (const auto ids = walk.Next()) {
//         for (const std::uint32_t id : *ids) {
//             // the precise test; on a hit: walk.ClipTo(hit.distance);
//         }
//     }
//
// Only valid while the hash does not change: Next gives a view into a cell.
class SpatialHash::RayWalk {
public:
    // The ids in the next cell that holds any, or nothing once the ray is past its end. A shape
    // can lie in several cells along the ray, so its id can come more than once.
    std::optional<std::span<const std::uint32_t>> Next();

    // Shortens the ray to distance (when that is shorter): after a hit, cells that start further
    // away cannot hold anything nearer. The cell given last may still hold a nearer one.
    void ClipTo(float distance);

private:
    friend class SpatialHash;

    RayWalk(const SpatialHash& hash, const Ray& ray, float maxDistance);

    static void StartAxis(float origin, float direction, std::int32_t cell, float cellSize,
                          std::int32_t& step, float& nextBoundary, float& boundaryDistance);

    const SpatialHash* m_hash = nullptr;
    Cell m_cell;                  // the cell Next looks at
    Cell m_step;                  // per axis +1 or -1 (0 when the ray does not move on it)
    Vec3 m_nextBoundary;          // distance along the ray to the next cell boundary, per axis
    Vec3 m_boundaryDistance;      // distance along the ray from one boundary to the next, per axis
    float m_entryDistance = 0.0f; // where the ray enters m_cell
    float m_maxDistance = 0.0f;   // the end of the ray, made shorter by ClipTo
};

} // namespace ezse
