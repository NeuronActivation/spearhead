#ifndef SPEARHEAD_RANGE_COLLIDERS_HH
#define SPEARHEAD_RANGE_COLLIDERS_HH

#include <btBulletDynamicsCommon.h>

#include <memory>
#include <string>
#include <vector>

namespace spearhead
{

/// Static physics boxes read from a glTF file: every node whose name starts with "collider." is a
/// box with the node's position and rotation, and its scale as half extents (see
/// tools/build_range.py). The bodies stay in the world for the lifetime of this object.
class RangeColliders
{
public:
    RangeColliders(btDiscreteDynamicsWorld& world, const std::string& file_path);
    ~RangeColliders();

    RangeColliders(const RangeColliders&) = delete;
    RangeColliders& operator=(const RangeColliders&) = delete;

    size_t size() const
    {
        return m_bodies.size();
    }

private:
    struct Body
    {
        std::unique_ptr<btBoxShape> shape;
        std::unique_ptr<btDefaultMotionState> motionState;
        std::unique_ptr<btRigidBody> body;
    };

    btDiscreteDynamicsWorld& m_world;
    std::vector<Body> m_bodies;
};

} // namespace spearhead

#endif
