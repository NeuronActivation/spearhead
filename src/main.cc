#include "held_item.hh"

#include <spear/spear_vulkan.hh>

#include <string>

namespace
{

// Game assets live in assets/. Engine assets are found with spear::getAssetPath().
std::string gameAsset(const std::string& file_name)
{
    return std::string(GAME_ASSETS) + "/" + file_name;
}

} // namespace

int main()
{
    spear::VulkanWindow window("Stoner Sim", {1280, 720});
    window.setIcon(spear::getAssetPath("spear_icon.png"));

    // Physics world with a static floor to walk on.
    spear::physics::bullet::World bullet_world;
    auto physics_world = std::make_shared<btDiscreteDynamicsWorld>(*bullet_world.getDynamicsWorld());

    btTransform floor_transform;
    floor_transform.setIdentity();
    floor_transform.setOrigin(btVector3(0.0f, -3.0f, 0.0f));
    btBoxShape floor_shape(btVector3(1000.0f, 1.0f, 1000.0f));
    btDefaultMotionState floor_motion_state(floor_transform);
    btRigidBody floor_body(btRigidBody::btRigidBodyConstructionInfo(0.0f, &floor_motion_state, &floor_shape));
    physics_world->addRigidBody(&floor_body);

    spear::Camera camera(glm::vec3(0.0f, 1.0f, 8.0f));
    spear::MovementController movement_controller(camera, physics_world.get());

    spear::rendering::vulkan::Renderer renderer(window);
    renderer.init();
    renderer.setBackgroundColor(0.1f, 0.1f, 0.15f, 1.0f);
    renderer.setCamera(&camera);

    VkDevice device = renderer.getDevice();
    VkPhysicalDevice physical_device = renderer.getPhysicalDevice();
    const auto unit_size = glm::vec3(1.0f);

    // Textured pipeline for glTF and OBJ models. Each model material uses one descriptor set.
    VkDescriptorPool descriptor_pool = spear::rendering::vulkan::Texture::createDescriptorPool(device, 16);
    VkDescriptorSetLayout descriptor_set_layout = spear::rendering::vulkan::Texture::createDescriptorSetLayout(device);
    renderer.initializeTexturedPipeline(descriptor_set_layout);

    // Scene: a floor and a box.
    auto floor = std::make_shared<spear::rendering::vulkan::Cube>(
            device, physical_device, spear::physics::bullet::ObjectData(physics_world, 0.0f, glm::vec3(0.0f), unit_size),
            glm::vec4(0.45f, 0.42f, 0.38f, 1.0f));
    floor->translate(glm::vec3(0.0f, -2.0f, 0.0f));
    floor->scale(glm::vec3(30.0f, 0.1f, 30.0f));

    auto box = std::make_shared<spear::rendering::vulkan::Cube>(
            device, physical_device,
            spear::physics::bullet::ObjectData(physics_world, 0.0f, glm::vec3(2.0f, -1.0f, -2.0f), unit_size),
            glm::vec4(0.3f, 0.5f, 0.3f, 1.0f));

    // The bong in the player's hand. Drawn last, in view space.
    auto bong = std::make_shared<stoner::HeldItem>(device, physical_device, renderer.getCommandPool(),
                                                   renderer.getGraphicsQueue(), gameAsset("bong.gltf"),
                                                   descriptor_pool, descriptor_set_layout, 1.1f);

    spear::Scene::Container scene_objects{floor, box, bong};

    // Lighting.
    auto& lights = renderer.getLights();
    lights.setAmbient(glm::vec3(0.2f));
    auto& sun = lights.getSun();
    sun.intensity = 0.4f;
    sun.shadowCenter = glm::vec3(0.0f);
    sun.shadowExtent = 30.0f;
    sun.shadowDistance = 60.0f;
    sun.shadowFar = 150.0f;

    spear::rendering::PointLight lamp;
    lamp.position = glm::vec3(1.0f, 3.0f, 1.0f);
    lamp.color = glm::vec3(1.0f, 0.7f, 0.4f);
    lamp.intensity = 10.0f;
    lamp.range = 20.0f;
    lamp.castsShadow = true;
    lights.addPointLight(lamp);

    // Smoke.
    spear::rendering::SmokeEmitter smoke;
    smoke.position = glm::vec3(-2.0f, -1.9f, -2.0f);
    renderer.getSmoke().addEmitter(smoke);

    spear::SceneManager scene_manager;
    auto scene_id = spear::createScene(scene_objects, [](spear::Scene::Container&) {}, scene_manager);
    scene_manager.loadScene(scene_id);

    // clang-format off
    spear::SDLInput input;
    spear::EventHandler event_handler;
    auto quit = [&device, &descriptor_pool, &descriptor_set_layout]()
    {
        vkDeviceWaitIdle(device);
        vkDestroyDescriptorSetLayout(device, descriptor_set_layout, nullptr);
        vkDestroyDescriptorPool(device, descriptor_pool, nullptr);
        exit(0);
    };
    event_handler.handleInput(SDLK_ESCAPE, quit);
    event_handler.registerCallback(SDL_EVENT_QUIT, [&quit](const SDL_Event&) { quit(); });
    event_handler.registerCallback(SDL_EVENT_MOUSE_MOTION, [&camera](const SDL_Event& event)
                                   { camera.rotate(event.motion.xrel, event.motion.yrel); });
    event_handler.registerCallback(SDL_EVENT_WINDOW_RESIZED, [&window, &renderer](const SDL_Event&)
    {
        window.resize();
        auto size = window.getSize();
        renderer.setViewPort(size.x, size.y);
    });
    // clang-format on

    spear::Time time;
    glm::vec3 previous_position = camera.getPosition();
    while (true)
    {
        float delta_time = time.getDeltaTime();
        time.updateFromMain(delta_time);

        event_handler.handleEvents(input, movement_controller, delta_time);

        // Walk bob from how far the player moved this frame.
        const glm::vec3 position = camera.getPosition();
        const glm::vec3 velocity = delta_time > 0.0f ? (position - previous_position) / delta_time : glm::vec3(0.0f);
        previous_position = position;
        bong->updateAnimation(delta_time, velocity, movement_controller.isOnGround(), camera.getSpeed());

        renderer.setScene(scene_manager.getCurrentScene());
        renderer.render();

        physics_world->stepSimulation(1.0f / 60.0f);
        window.update();
        time.delay(16);
    }
}
