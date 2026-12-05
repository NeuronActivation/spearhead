#include "drill.hh"
#include "held_item.hh"
#include "hud.hh"
#include "impacts.hh"
#include "model_context.hh"
#include "pause_menu.hh"
#include "range_colliders.hh"
#include "steel_target.hh"
#include "weapon.hh"

#include <spear/spear_vulkan.hh>

#include <glm/gtc/matrix_transform.hpp>

#include <cmath>
#include <cstdlib>
#include <limits>
#include <memory>
#include <random>
#include <string>
#include <utility>
#include <vector>

namespace
{

constexpr float kHipFov = 70.0f;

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
                         kHipFov);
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
    context.descriptorPool = spear::rendering::vulkan::Texture::createDescriptorPool(device, 256);
    context.descriptorSetLayout = spear::rendering::vulkan::Texture::createDescriptorSetLayout(device);
    renderer.initializeTexturedPipeline(context.descriptorSetLayout);
    renderer.initializeUIPipeline(context.descriptorSetLayout);

    // Audio. Each sound keeps its own level, scaled by the master volume from the menu.
    spear::audio::AudioSystem audio;
    audio.init();
    std::vector<std::pair<spear::audio::Sound*, float>> sound_levels;
    auto load_sound = [&audio, &sound_levels](const std::string& name, float volume) {
        auto sound = std::make_unique<spear::audio::Sound>(audio, gameAsset("sounds/" + name));
        sound->setVolume(volume);
        sound->setSpatialRange(25.0f, 400.0f);
        sound_levels.emplace_back(sound.get(), volume);
        return sound;
    };
    auto set_master_volume = [&sound_levels](float master) {
        for (auto& [sound, level] : sound_levels)
            sound->setVolume(level * master);
    };
    auto shot_sound = load_sound("pistol_shot.mp3", 0.9f);
    auto dry_fire_sound = load_sound("dry_fire.wav", 0.7f);
    auto mag_out_sound = load_sound("mag_out.wav", 0.6f);
    auto mag_in_sound = load_sound("mag_in.wav", 0.7f);
    auto slide_release_sound = load_sound("slide_release.mp3", 0.7f);
    auto casing_sound = load_sound("casing.wav", 0.35f);
    auto steel_hit_sound = load_sound("steel_hit.wav", 1.0f);
    auto dirt_hit_sound = load_sound("dirt_hit.wav", 0.8f);
    auto target_reset_sound = load_sound("target_reset.wav", 0.8f);
    auto footstep_sound = load_sound("footstep.wav", 0.25f);
    auto shotgun_sound = load_sound("12gauge.mp3", 1.0f);
    auto pump_sound = load_sound("pump.wav", 0.75f);
    auto shell_in_sound = load_sound("shell_in.wav", 0.6f);
    auto beep_sound = load_sound("start_beep.wav", 0.5f);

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

    // Weapons in the player's right hand, drawn last, in view space. The models' muzzles point
    // along -X; a -90 degree yaw turns them forward, a little less angles them inward. Aimed,
    // the sights line up with the screen center.
    struct WeaponSlot
    {
        spearhead::Weapon weapon;
        /// Field of view while aimed.
        float aimFov;
    };
    std::vector<WeaponSlot> weapons;

    auto pistol_model = std::make_shared<spearhead::HeldItem>(context, gameAsset("colt1911_fp.gltf"), 0.5f);
    pistol_model->setViewOffset(glm::vec3(0.52f, -0.44f, 1.75f));
    pistol_model->setViewRotation(glm::vec3(0.0f, -86.0f, 0.0f));
    pistol_model->setAimPose(glm::vec3(0.0f, -0.25f, 1.65f), glm::vec3(0.0f, -90.0f, 0.0f));
    spearhead::WeaponSpec pistol_spec;
    pistol_spec.capacity = 7;
    pistol_spec.fireInterval = 0.11f;
    pistol_spec.spread = 0.6f;
    pistol_spec.recoilPitch = 1.8f;
    pistol_spec.recoilYaw = 0.6f;
    // Moments in the reload clips (authored at 60 fps in tools/rig_colt1911.py).
    pistol_spec.magOutTime = 15.0f / 60.0f;
    pistol_spec.magInTime = 67.0f / 60.0f;
    pistol_spec.slideReleaseTime = 81.0f / 60.0f;
    pistol_spec.casingDelay = 0.42f;
    weapons.push_back({spearhead::Weapon(pistol_model, pistol_spec,
                                         {shot_sound.get(), dry_fire_sound.get(), mag_out_sound.get(),
                                          mag_in_sound.get(), slide_release_sound.get(), casing_sound.get()}),
                       55.0f});

    auto shotgun_model = std::make_shared<spearhead::HeldItem>(context, gameAsset("shotgun_fp.gltf"), 0.5f);
    shotgun_model->setViewOffset(glm::vec3(0.62f, -0.6f, 3.4f));
    shotgun_model->setViewRotation(glm::vec3(3.0f, -86.0f, 0.0f));
    shotgun_model->setAimPose(glm::vec3(0.0f, -0.33f, 3.0f), glm::vec3(0.0f, -90.0f, 0.0f));
    spearhead::WeaponSpec shotgun_spec;
    shotgun_spec.capacity = 5;
    shotgun_spec.fireInterval = 0.75f;
    shotgun_spec.pellets = 8;
    shotgun_spec.spread = 3.5f;
    shotgun_spec.recoilPitch = 5.5f;
    shotgun_spec.recoilYaw = 1.5f;
    shotgun_spec.reload = spearhead::WeaponSpec::Reload::PerShell;
    // Moments in the clips (authored at 60 fps in tools/rig_shotgun.py).
    shotgun_spec.shellInTime = 17.0f / 60.0f;
    shotgun_spec.pumpTime = 6.0f / 60.0f;
    shotgun_spec.firePumpTime = 16.0f / 60.0f;
    shotgun_spec.casingDelay = -1.0f;
    spearhead::WeaponSounds shotgun_sounds;
    shotgun_sounds.shot = shotgun_sound.get();
    shotgun_sounds.dryFire = dry_fire_sound.get();
    shotgun_sounds.pump = pump_sound.get();
    shotgun_sounds.shellIn = shell_in_sound.get();
    weapons.push_back({spearhead::Weapon(shotgun_model, shotgun_spec, shotgun_sounds), 60.0f});
    shotgun_model->setVisible(false);
    size_t current_weapon = 0;

    spearhead::Impacts impacts(context, renderer.getSmoke());
    spearhead::Drill drill(targets, beep_sound.get());

    spear::Scene::Container scene_objects{range, bong};
    scene_objects.insert(scene_objects.end(), targets.begin(), targets.end());
    scene_objects.insert(scene_objects.end(), impacts.getObjects().begin(), impacts.getObjects().end());
    for (auto& slot : weapons)
        scene_objects.push_back(slot.weapon.getViewModel());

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

    // HUD and the pause menu over it.
    const auto window_size = window.getSize();
    spearhead::Hud hud(context, gameAsset("fonts/DejaVuSansMono-Bold.ttf"),
                       static_cast<float>(window_size.x) / static_cast<float>(window_size.y));
    renderer.setUIRenderer(&hud.getRenderer());
    spearhead::PauseMenu menu(context, hud.getRenderer(), {camera.getMouseSensitivity(), 1.0f});

    // Input.
    spear::SDLInput input;
    spear::EventHandler event_handler;
    bool fire_requested = false;
    bool aim_requested = false;
    auto quit = [&device, &context]() {
        vkDeviceWaitIdle(device);
        vkDestroyDescriptorSetLayout(device, context.descriptorSetLayout, nullptr);
        vkDestroyDescriptorPool(device, context.descriptorPool, nullptr);
        std::exit(0);
    };
    auto pause = [&]() {
        if (menu.isOpen())
            return;
        menu.open();
        window.setRelativeMouseMode(false);
        event_handler.clearMovementKeys();
        fire_requested = false;
        aim_requested = false;
    };
    auto resume = [&]() {
        menu.close();
        window.setRelativeMouseMode(true);
    };
    auto switch_weapon = [&](size_t index) {
        if (index == current_weapon || index >= weapons.size())
            return;
        weapons[current_weapon].weapon.getViewModel()->setVisible(false);
        current_weapon = index;
        weapons[current_weapon].weapon.getViewModel()->setVisible(true);
        weapons[current_weapon].weapon.draw();
    };
    event_handler.registerCallback(SDL_EVENT_KEY_DOWN, [&](const SDL_Event& event) {
        if (event.key.repeat)
            return;
        if (menu.isOpen())
        {
            switch (menu.keyPressed(event.key.key))
            {
                case spearhead::PauseMenu::Action::Resume:
                    resume();
                    break;
                case spearhead::PauseMenu::Action::Changed:
                    camera.setMouseSensitivity(menu.getSettings().sensitivity);
                    set_master_volume(menu.getSettings().volume);
                    break;
                case spearhead::PauseMenu::Action::Quit:
                    quit();
                    break;
                case spearhead::PauseMenu::Action::None:
                    break;
            }
            return;
        }
        switch (event.key.key)
        {
            case SDLK_ESCAPE:
                pause();
                break;
            case SDLK_R:
                weapons[current_weapon].weapon.reload();
                break;
            case SDLK_T:
                drill.start();
                break;
            case SDLK_1:
                switch_weapon(0);
                break;
            case SDLK_2:
                switch_weapon(1);
                break;
            default:
                break;
        }
    });
    event_handler.registerCallback(SDL_EVENT_QUIT, [&quit](const SDL_Event&) { quit(); });
    event_handler.registerCallback(SDL_EVENT_WINDOW_FOCUS_LOST, [&pause](const SDL_Event&) { pause(); });
    event_handler.registerCallback(SDL_EVENT_MOUSE_MOTION, [&](const SDL_Event& event) {
        if (menu.isOpen())
            return;
        camera.rotate(event.motion.xrel, event.motion.yrel);
        weapons[current_weapon].weapon.getViewModel()->getMotion().look(event.motion.xrel, event.motion.yrel);
    });
    event_handler.registerCallback(SDL_EVENT_MOUSE_BUTTON_DOWN, [&](const SDL_Event& event) {
        if (menu.isOpen())
            return;
        if (event.button.button == SDL_BUTTON_LEFT)
            fire_requested = true;
        else if (event.button.button == SDL_BUTTON_RIGHT)
            aim_requested = true;
    });
    // Scrolling down picks the next weapon, up the previous one, wrapping around. Whole wheel
    // ticks only, so a touchpad swipe does not flick through them.
    event_handler.registerCallback(SDL_EVENT_MOUSE_WHEEL, [&](const SDL_Event& event) {
        if (menu.isOpen())
            return;
        int ticks = event.wheel.integer_y;
        if (event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED)
            ticks = -ticks;
        if (ticks == 0)
            return;
        const size_t count = weapons.size();
        switch_weapon(ticks < 0 ? (current_weapon + 1) % count : (current_weapon + count - 1) % count);
    });
    event_handler.registerCallback(SDL_EVENT_MOUSE_BUTTON_UP, [&aim_requested](const SDL_Event& event) {
        if (event.button.button == SDL_BUTTON_RIGHT)
            aim_requested = false;
    });
    event_handler.registerCallback(SDL_EVENT_WINDOW_RESIZED, [&window, &renderer, &camera, &hud](const SDL_Event&) {
        window.resize();
        const auto size = window.getSize();
        renderer.setViewPort(size.x, size.y);
        const float aspect = static_cast<float>(size.x) / static_cast<float>(size.y);
        camera.setAspectRatio(aspect);
        hud.setAspectRatio(aspect);
    });

    std::mt19937 random(1911);
    std::uniform_real_distribution<float> spread(-1.0f, 1.0f);
    std::uniform_real_distribution<float> unit(0.0f, 1.0f);
    int shots = 0;
    int hits = 0;
    // 0 at the hip, 1 aimed down the sights.
    float aim = 0.0f;

    spear::Time time;
    glm::vec3 previous_position = camera.getPosition();
    float stride = 0.0f;
    while (true)
    {
        float delta_time = time.getDeltaTime();
        time.updateFromMain(delta_time);

        const bool paused = menu.isOpen();
        event_handler.handleEvents(input, movement_controller, delta_time, !paused);

        auto& slot = weapons[current_weapon];
        auto& weapon = slot.weapon;
        const auto& spec = weapon.getSpec();
        auto view_model = weapon.getViewModel();

        if (!paused)
        {
            // Ease in and out of the sights; the view narrows and the mouse slows to match.
            aim += ((aim_requested ? 1.0f : 0.0f) - aim) * (1.0f - std::exp(-delta_time / 0.06f));
            view_model->setAim(aim);
            const float fov = glm::mix(kHipFov, slot.aimFov, aim);
            camera.setFov(fov);
            camera.setMouseSensitivity(menu.getSettings().sensitivity * fov / kHipFov);

            if (fire_requested && weapon.trigger())
            {
                ++shots;
                // Trace every pellet along the view within the weapon's cone (tighter when aimed),
                // then kick the muzzle up: the shot leaves before the gun rises.
                const glm::vec3 origin = camera.getPosition();
                const glm::vec3 front = camera.getFront();
                const glm::vec3 right = camera.getRight();
                const glm::vec3 up = camera.getUp();
                const float cone = glm::radians(spec.spread * glm::mix(1.0f, 0.4f, aim));
                bool knocked_down = false;
                bool dirt_sound = false;
                for (int pellet = 0; pellet < spec.pellets; ++pellet)
                {
                    // Uniform over the cone's disc.
                    const float radius = std::tan(cone * std::sqrt(unit(random)));
                    const float angle = unit(random) * 6.28318530718f;
                    const glm::vec3 direction = glm::normalize(
                            front + (right * std::cos(angle) + up * std::sin(angle)) * radius);
                    const auto hit =
                            spear::physics::bullet::raycast(*physics_world, origin, origin + direction * 300.0f);
                    if (!hit)
                        continue;
                    if (auto* target = dynamic_cast<spearhead::SteelTarget*>(hit->object))
                    {
                        // A downed plate has left the world, so later pellets pass over it.
                        knocked_down = target->hit() || knocked_down;
                        impacts.add(spearhead::Impacts::Surface::Steel, hit->point, hit->normal, direction);
                        continue;
                    }
                    impacts.add(spearhead::Impacts::Surface::Ground, hit->point, hit->normal, direction);
                    if (!dirt_sound)
                        dirt_hit_sound->playAt(hit->point);
                    dirt_sound = true;
                }
                if (knocked_down)
                {
                    ++hits;
                    hud.flashHitMarker();
                }
                drill.recordShot(knocked_down);
                camera.addRecoilOffset(spec.recoilPitch * (1.0f + 0.22f * spread(random)) * glm::mix(1.0f, 0.7f, aim),
                                       spec.recoilYaw * spread(random));

                flash_time = 0.06f;
                if (auto* light = lights.getPointLight(flash_light_id))
                    light->position = origin + front * 2.5f + right * 0.6f;
            }
            fire_requested = false;

            // Muzzle flash light fades out over a few frames.
            flash_time = std::max(0.0f, flash_time - delta_time);
            if (auto* light = lights.getPointLight(flash_light_id))
                light->intensity = flash_time > 0.0f ? 9.0f * flash_time / 0.06f : 0.0f;

            // Walk bob, sway and footsteps from how far the player moved this frame.
            const glm::vec3 position = camera.getPosition();
            const glm::vec3 velocity =
                    delta_time > 0.0f ? (position - previous_position) / delta_time : glm::vec3(0.0f);
            previous_position = position;
            view_model->getMotion().update(delta_time, velocity, movement_controller.isOnGround(),
                                           camera.getSpeed());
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
            weapon.update(delta_time);
            for (auto& target : targets)
                target->update(delta_time);
            drill.update(delta_time);
            impacts.update(delta_time, camera.getPosition());
        }

        audio.setListener(camera.getPosition(), camera.getFront(), camera.getUp());
        audio.update();

        // A per shell reload keeps showing the count as it climbs.
        hud.setAmmo(weapon.getRounds(), weapon.isReloading() && spec.reload == spearhead::WeaponSpec::Reload::Magazine);
        hud.setScore(hits, shots);
        hud.setStatus(drill.getStatus());
        hud.setCrosshairVisible(!paused && aim < 0.5f);
        hud.update(delta_time);

        renderer.setScene(scene_manager.getCurrentScene());
        renderer.render();

        if (!paused)
            physics_world->stepSimulation(1.0f / 60.0f);
        window.update();
        time.delay(8);
    }
}
