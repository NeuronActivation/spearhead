#include "held_item.hh"
#include "hud.hh"
#include "model_context.hh"
#include "pistol.hh"
#include "range_colliders.hh"
#include "steel_target.hh"

#include <spear/spear_vulkan.hh>

#include <glm/gtc/matrix_transform.hpp>

#include <cstdlib>
#include <limits>
#include <memory>
#include <random>
#include <string>
#include <vector>

namespace
{

// Game assets live in assets/. Engine assets are found with spear::getAssetPath().
std::string gameAsset(const std::string& file_name)
{
    return std::string(GAME_ASSETS) + "/" + file_name;
}

/// Render-only glTF model drawn as authored.
std::shared_ptr<spear::rendering::vulkan::GLTFModel> makeModel(const spearhead::ModelContext& context,
                                                               const std::string& file_path)
{
    return std::make_shared<spear::rendering::vulkan::GLTFModel>(
            context.device, context.physicalDevice, context.commandPool, context.graphicsQueue, file_path,
            context.descriptorPool, context.descriptorSetLayout,
            spear::physics::bullet::ObjectData({}, 0.0f, {}, glm::vec3(1.0f)));
}

/// Render-only glTF prop standing on position, scaled to height units tall.
std::shared_ptr<spear::rendering::vulkan::GLTFModel> makeProp(const spearhead::ModelContext& context,
                                                              const std::string& file_path,
                                                              const glm::vec3& position, float height,
                                                              float yaw_degrees = 0.0f)
{
    auto prop = makeModel(context, file_path);

    spear::GLTFLoader loader;
    glm::vec3 low(std::numeric_limits<float>::max());
    glm::vec3 high(std::numeric_limits<float>::lowest());
    if (loader.load(file_path, false))
        for (const auto& material : loader.getMaterials())
            for (const auto& vertex : material.vertices)
            {
                low = glm::min(low, vertex.position);
                high = glm::max(high, vertex.position);
            }
    const float scale = high.y > low.y ? height / (high.y - low.y) : 1.0f;
    const glm::vec3 foot((low.x + high.x) * 0.5f, low.y, (low.z + high.z) * 0.5f);
    glm::mat4 model = glm::translate(glm::mat4(1.0f), position);
    model = glm::rotate(model, glm::radians(yaw_degrees), glm::vec3(0.0f, 1.0f, 0.0f));
    model = glm::scale(model, glm::vec3(scale));
    prop->setModel(glm::translate(model, -foot));
    return prop;
}

} // namespace

int main()
{
    spear::VulkanWindow window("Spearhead", {1280, 720});
    window.setIcon(spear::getAssetPath("spear_icon.png"));
    window.setRelativeMouseMode(true);

    // Physics: the range's static boxes and the targets' plates.
    spear::physics::bullet::World bullet_world;
    std::shared_ptr<btDiscreteDynamicsWorld> physics_world(bullet_world.getDynamicsWorld(),
                                                           [](btDiscreteDynamicsWorld*) {});
    spearhead::RangeColliders colliders(*physics_world, gameAsset("range.gltf"));

    // The player starts under the roof behind the counter, facing downrange (-Z).
    // One unit is about half a metre.
    constexpr float eye_height = 3.0f;
    spear::Camera camera(glm::vec3(0.0f, eye_height, 6.0f), glm::vec3(0.0f, 1.0f, 0.0f), -90.0f, 0.0f, 9.0f, 0.1f,
                         70.0f);
    spear::MovementController movement_controller(camera, physics_world.get(), eye_height, -40.0f, 11.0f);

    spear::rendering::vulkan::Renderer renderer(window);
    renderer.init();
    renderer.setBackgroundColor(0.55f, 0.66f, 0.78f, 1.0f);
    renderer.setCamera(&camera);

    // Every glTF material and UI element uses one descriptor set from this pool.
    VkDevice device = renderer.getDevice();
    spearhead::ModelContext context;
    context.device = device;
    context.physicalDevice = renderer.getPhysicalDevice();
    context.commandPool = renderer.getCommandPool();
    context.graphicsQueue = renderer.getGraphicsQueue();
    context.descriptorPool = spear::rendering::vulkan::Texture::createDescriptorPool(device, 128);
    context.descriptorSetLayout = spear::rendering::vulkan::Texture::createDescriptorSetLayout(device);
    renderer.initializeTexturedPipeline(context.descriptorSetLayout);
    renderer.initializeUIPipeline(context.descriptorSetLayout);

    // Audio.
    spear::audio::AudioSystem audio;
    audio.init();
    auto load_sound = [&audio](const std::string& name, float volume)
    {
        auto sound = std::make_unique<spear::audio::Sound>(audio, gameAsset("sounds/" + name));
        sound->setVolume(volume);
        sound->setSpatialRange(25.0f, 400.0f);
        return sound;
    };
    auto shot_sound = load_sound("pistol_shot.wav", 0.9f);
    auto dry_fire_sound = load_sound("dry_fire.wav", 0.7f);
    auto mag_out_sound = load_sound("mag_out.wav", 0.6f);
    auto mag_in_sound = load_sound("mag_in.wav", 0.7f);
    auto slide_release_sound = load_sound("slide_release.wav", 0.7f);
    auto casing_sound = load_sound("casing.wav", 0.35f);
    auto steel_hit_sound = load_sound("steel_hit.wav", 1.0f);
    auto dirt_hit_sound = load_sound("dirt_hit.wav", 0.8f);
    auto target_reset_sound = load_sound("target_reset.wav", 0.8f);
    auto footstep_sound = load_sound("footstep.wav", 0.25f);

    // The range and its props.
    auto range = makeModel(context, gameAsset("range.gltf"));
    auto bong = makeProp(context, gameAsset("bong.gltf"), glm::vec3(-6.0f, 2.0f, -0.4f), 1.4f, 30.0f);

    // Steel targets downrange; a few slide side to side.
    const spearhead::SteelTarget::Sounds target_sounds{steel_hit_sound.get(), target_reset_sound.get()};
    struct TargetSpot
    {
        glm::vec3 base;
        float travel;
        float period;
    };
    const std::vector<TargetSpot> spots = {
            {{-6.0f, 0.0f, -12.0f}, 0.0f, 1.0f},
            {{0.0f, 0.0f, -15.0f}, 0.0f, 1.0f},
            {{6.0f, 0.0f, -12.0f}, 0.0f, 1.0f},
            {{-3.0f, 0.0f, -27.0f}, 4.0f, 5.0f},
            {{5.0f, 0.0f, -32.0f}, 0.0f, 1.0f},
            {{0.0f, 0.0f, -47.0f}, 7.0f, 6.5f},
            {{-7.0f, 0.0f, -58.0f}, 0.0f, 1.0f},
            {{7.0f, 0.0f, -60.0f}, 2.0f, 3.5f},
    };
    std::vector<std::shared_ptr<spearhead::SteelTarget>> targets;
    for (const auto& spot : spots)
        targets.push_back(std::make_shared<spearhead::SteelTarget>(context, gameAsset("target.gltf"), physics_world,
                                                                   spot.base, target_sounds, spot.travel,
                                                                   spot.period));

    // The pistol in the player's right hand. Drawn last, in view space. The model's muzzle
    // points along -X; a -90 degree yaw turns it forward, a little less angles it inward.
    auto gun = std::make_shared<spearhead::HeldItem>(context, gameAsset("colt1911_fp.gltf"), 0.5f);
    gun->setViewOffset(glm::vec3(0.52f, -0.44f, 1.75f));
    gun->setViewRotation(glm::vec3(0.0f, -86.0f, 0.0f));
    spearhead::Pistol pistol(gun, {shot_sound.get(), dry_fire_sound.get(), mag_out_sound.get(), mag_in_sound.get(),
                                   slide_release_sound.get(), casing_sound.get()});

    spear::Scene::Container scene_objects{range, bong};
    scene_objects.insert(scene_objects.end(), targets.begin(), targets.end());
    scene_objects.push_back(gun);

    // Lighting: afternoon sun, warm lamps under the roof and a light for muzzle flashes.
    auto& lights = renderer.getLights();
    lights.setAmbient(glm::vec3(0.32f, 0.33f, 0.36f));
    auto& sun = lights.getSun();
    sun.direction = glm::normalize(glm::vec3(-0.45f, 0.8f, 0.35f));
    sun.intensity = 0.85f;
    sun.shadowCenter = glm::vec3(0.0f, 0.0f, -28.0f);
    sun.shadowExtent = 55.0f;
    sun.shadowDistance = 90.0f;
    sun.shadowFar = 220.0f;

    for (float x : {-7.0f, 7.0f})
    {
        spear::rendering::PointLight lamp;
        lamp.position = glm::vec3(x, 6.4f, 4.0f);
        lamp.color = glm::vec3(1.0f, 0.82f, 0.6f);
        lamp.intensity = 5.0f;
        lamp.range = 16.0f;
        lamp.castsShadow = x < 0.0f;
        lights.addPointLight(lamp);
    }
    spear::rendering::PointLight flash_light;
    flash_light.color = glm::vec3(1.0f, 0.75f, 0.4f);
    flash_light.intensity = 0.0f;
    flash_light.range = 14.0f;
    const auto flash_light_id = lights.addPointLight(flash_light);
    float flash_time = 0.0f;

    // A lazy curl of smoke from the bong on the counter.
    spear::rendering::SmokeEmitter smoke;
    smoke.position = glm::vec3(-6.0f, 3.5f, -0.4f);
    smoke.radius = 0.05f;
    smoke.velocity = glm::vec3(0.0f, 0.6f, 0.0f);
    smoke.lifetime = 5.0f;
    smoke.opacity = 0.12f;
    smoke.startSize = 0.08f;
    smoke.endSize = 1.0f;
    smoke.rate = 12.0f;
    smoke.turbulence = 0.3f;
    renderer.getSmoke().addEmitter(smoke);

    spear::SceneManager scene_manager;
    auto scene_id = spear::createScene(scene_objects, [](spear::Scene::Container&) {}, scene_manager);
    scene_manager.loadScene(scene_id);

    // HUD.
    const auto window_size = window.getSize();
    spearhead::Hud hud(context, gameAsset("fonts/DejaVuSansMono-Bold.ttf"),
                       static_cast<float>(window_size.x) / static_cast<float>(window_size.y));
    renderer.setUIRenderer(&hud.getRenderer());

    // Input.
    spear::SDLInput input;
    spear::EventHandler event_handler;
    bool fire_requested = false;
    auto quit = [&device, &context]()
    {
        vkDeviceWaitIdle(device);
        vkDestroyDescriptorSetLayout(device, context.descriptorSetLayout, nullptr);
        vkDestroyDescriptorPool(device, context.descriptorPool, nullptr);
        std::exit(0);
    };
    event_handler.handleKeyPressed(SDLK_ESCAPE, quit);
    event_handler.handleKeyPressed(SDLK_R, [&pistol]()
                                   { pistol.reload(); });
    event_handler.registerCallback(SDL_EVENT_QUIT, [&quit](const SDL_Event&)
                                   { quit(); });
    event_handler.registerCallback(SDL_EVENT_MOUSE_MOTION, [&camera, &gun](const SDL_Event& event)
                                   {
        camera.rotate(event.motion.xrel, event.motion.yrel);
        gun->getMotion().look(event.motion.xrel, event.motion.yrel); });
    event_handler.registerCallback(SDL_EVENT_MOUSE_BUTTON_DOWN, [&fire_requested](const SDL_Event& event)
                                   {
        if (event.button.button == SDL_BUTTON_LEFT)
            fire_requested = true; });
    event_handler.registerCallback(SDL_EVENT_WINDOW_RESIZED, [&window, &renderer, &camera, &hud](const SDL_Event&)
                                   {
        window.resize();
        const auto size = window.getSize();
        renderer.setViewPort(size.x, size.y);
        const float aspect = static_cast<float>(size.x) / static_cast<float>(size.y);
        camera.setAspectRatio(aspect);
        hud.setAspectRatio(aspect); });

    std::mt19937 random(1911);
    std::uniform_real_distribution<float> spread(-1.0f, 1.0f);
    int shots = 0;
    int hits = 0;

    spear::Time time;
    glm::vec3 previous_position = camera.getPosition();
    float stride = 0.0f;
    while (true)
    {
        float delta_time = time.getDeltaTime();
        time.updateFromMain(delta_time);

        event_handler.handleEvents(input, movement_controller, delta_time);

        if (fire_requested && pistol.trigger())
        {
            ++shots;
            // Muzzle climb, then trace the shot along the view (after the kick: the round
            // leaves before the gun rises, so trace first).
            const glm::vec3 origin = camera.getPosition();
            const glm::vec3 direction = camera.getFront();
            camera.addRecoilOffset(1.8f + spread(random) * 0.4f, spread(random) * 0.6f);

            const auto hit = spear::physics::bullet::raycast(*physics_world, origin, origin + direction * 300.0f);
            if (hit)
            {
                auto* target = dynamic_cast<spearhead::SteelTarget*>(hit->object);
                if (target && target->hit())
                    ++hits;
                else if (!target)
                    dirt_hit_sound->playAt(hit->point);
            }

            flash_time = 0.06f;
            if (auto* light = lights.getPointLight(flash_light_id))
                light->position = origin + direction * 2.5f + camera.getRight() * 0.6f;
        }
        fire_requested = false;

        // Muzzle flash light fades out over a few frames.
        flash_time = std::max(0.0f, flash_time - delta_time);
        if (auto* light = lights.getPointLight(flash_light_id))
            light->intensity = flash_time > 0.0f ? 9.0f * flash_time / 0.06f : 0.0f;

        // Walk bob, sway and footsteps from how far the player moved this frame.
        const glm::vec3 position = camera.getPosition();
        const glm::vec3 velocity = delta_time > 0.0f ? (position - previous_position) / delta_time : glm::vec3(0.0f);
        previous_position = position;
        gun->getMotion().update(delta_time, velocity, movement_controller.isOnGround(), camera.getSpeed());
        const float moved = glm::length(glm::vec2(velocity.x, velocity.z)) * delta_time;
        if (movement_controller.isOnGround() && moved < 1.0f)
        {
            stride += moved;
            if (stride > 2.6f)
            {
                stride = 0.0f;
                footstep_sound->play();
            }
        }

        camera.updateRecoil(delta_time);
        pistol.update(delta_time);
        for (auto& target : targets)
            target->update(delta_time);

        audio.setListener(camera.getPosition(), camera.getFront(), camera.getUp());
        audio.update();

        hud.setAmmo(pistol.getRounds(), pistol.isReloading());
        hud.setScore(hits, shots);

        renderer.setScene(scene_manager.getCurrentScene());
        renderer.render();

        physics_world->stepSimulation(1.0f / 60.0f);
        window.update();
        time.delay(8);
    }
}
