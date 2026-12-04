#include "range_colliders.hh"

#include <spear/model/gltf_loader.hh>

#include <iostream>

namespace spearhead
{

RangeColliders::RangeColliders(btDiscreteDynamicsWorld& world, const std::string& file_path)
    : m_world(world)
{
    spear::GLTFLoader loader;
    if (!loader.load(file_path, false))
        return;

    const auto& nodes = loader.getSkeleton()->nodes;
    for (const auto& node : nodes)
    {
        if (node.name.rfind("collider.", 0) != 0)
            continue;
        if (node.parent >= 0)
            std::cerr << "RangeColliders: " << node.name << " has a parent, its transform is ignored" << std::endl;

        Body body;
        body.shape = std::make_unique<btBoxShape>(btVector3(node.scale.x, node.scale.y, node.scale.z));
        btTransform transform;
        transform.setIdentity();
        transform.setOrigin(btVector3(node.translation.x, node.translation.y, node.translation.z));
        transform.setRotation(btQuaternion(node.rotation.x, node.rotation.y, node.rotation.z, node.rotation.w));
        body.motionState = std::make_unique<btDefaultMotionState>(transform);
        body.body = std::make_unique<btRigidBody>(
                btRigidBody::btRigidBodyConstructionInfo(0.0f, body.motionState.get(), body.shape.get()));
        m_world.addRigidBody(body.body.get());
        m_bodies.push_back(std::move(body));
    }
}

RangeColliders::~RangeColliders()
{
    for (auto& body : m_bodies)
        m_world.removeRigidBody(body.body.get());
}

} // namespace spearhead
