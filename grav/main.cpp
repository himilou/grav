#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <memory>
#include <vector>
#include <iostream> 

const int WIDTH = 800;
const int HEIGHT = 600;

// What the player wants to do this frame. Game objects read this
// and never look at the keyboard themselves.
struct Input {
    bool left = false;
    bool right = false;
    bool thrust = false;
    bool fire = false;
};

// The only place that knows which key does what.
Input readInput() {
    const bool* keys = SDL_GetKeyboardState(nullptr);

    Input input;
    input.left  = keys[SDL_SCANCODE_LEFT]  || keys[SDL_SCANCODE_A];
    input.right = keys[SDL_SCANCODE_RIGHT] || keys[SDL_SCANCODE_D];
    input.thrust = keys[SDL_SCANCODE_UP]   || keys[SDL_SCANCODE_W];
    input.fire   = keys[SDL_SCANCODE_SPACE];
    return input;
}

class World;

// Lets an object tell what it has collided with.
enum class Kind { Ship, Bolder, Missle };

// Base class for everything on screen.
class Object {
public:
    Object(Kind kind, float startX, float startY) : x(startX), y(startY), kind(kind) {}
    virtual ~Object() = default;

    // Does nothing by default, for objects that never change.
    // Use world to spawn new objects.
    virtual void update(const Input& /*input*/, float /*dt*/, World& /*world*/) {}

    // Every object must provide its own draw.
    virtual void draw(SDL_Renderer* renderer) const = 0;

    // Called once for each object this one is touching, every frame they
    // overlap. Does nothing by default. Use world to spawn new objects.
    virtual void onCollision(const Object& /*other*/, World& /*world*/) {}

    // True if the two objects' circles touch. Compares squared distances,
    // which avoids a square root.
    bool overlaps(const Object& other) const {
        const float dx = other.x - x;
        const float dy = other.y - y;
        const float reach = hit_radius + other.hit_radius;
        return dx * dx + dy * dy <= reach * reach;
    }

    Kind getKind() const { return kind; }

    // The world removes dead objects at the end of the frame.
    bool isDead() const { return dead; }

protected:
    // Call this when the object is destroyed or times out.
    void destroy() { dead = true; }

    // Move by the current velocity, wrapping around at the window edges.
    void move(float dt) {
        x += velX * dt;
        y += velY * dt;

        // Go fully off one side before coming back on the other
        if (x < -hit_radius)         x = WIDTH + hit_radius;
        if (x > WIDTH + hit_radius)  x = -hit_radius;
        if (y < -hit_radius)         y = HEIGHT + hit_radius;
        if (y > HEIGHT + hit_radius) y = -hit_radius;
    }

    // Distance from the center to the farthest shape point. Call this once,
    // in the constructor, after setting shape_points.
    float calculate_hit_radius() const {
        float farthest = 0.0f;
        for (const SDL_FPoint& point : shape_points) {
            farthest = std::max(farthest, std::hypot(point.x, point.y));
        }
        return farthest;
    }

    float x, y;
    float velX = 0.0f, velY = 0.0f;  // pixels per second
    std::vector<SDL_FPoint> shape_points;  // outline around (0, 0)
    float hit_radius = 0.0f;         // size of the collision circle

private:
    Kind kind;
    bool dead = false;
};

// Owns every object in the game.
class World {
public:
    // Create a new object, e.g. world.spawn<Missle>(x, y, angle).
    // It joins the game after this frame's updates, so it is safe to call
    // from inside an object's update.
    template <typename T, typename... Args>
    void spawn(Args&&... args) {
        spawned.push_back(std::make_unique<T>(std::forward<Args>(args)...));
    }

    void update(const Input& input, float dt) {
        // update() may call spawn(), but that only touches `spawned`,
        // so `objects` stays valid while we go through it.
        for (auto& object : objects) {
            object->update(input, dt, *this);
        }

        // Bring in this frame's new objects.
        for (auto& object : spawned) {
            objects.push_back(std::move(object));
        }
        spawned.clear();

        checkCollisions();

        // Remove dead objects. unique_ptr deletes them for us.
        objects.erase(
                        std::remove_if(objects.begin(), objects.end(), isObjectDead),
                                    objects.end());
    }

    // Drawn in order, so later objects appear on top.
    void draw(SDL_Renderer* renderer) const {
        for (const auto& object : objects) {
            object->draw(renderer);
        }
    }

private:
    // Test every pair of objects once, and tell both when they touch.
    void checkCollisions() {
        for (std::size_t i = 0; i < objects.size(); ++i) {
            for (std::size_t j = i + 1; j < objects.size(); ++j) {
                Object& a = *objects[i];
                Object& b = *objects[j];

                // Something already destroyed can't hit anything else
                if (a.isDead() || b.isDead()) continue;

                if (a.overlaps(b)) {
                    a.onCollision(b, *this);
                    b.onCollision(a, *this);
                }
            }
        }
    }

    // Used by remove_if in update(). Static, so remove_if can call it
    // without a World object.
    static bool isObjectDead(const std::unique_ptr<Object>& object) {
        return object->isDead();
    }

    std::vector<std::unique_ptr<Object>> objects;
    std::vector<std::unique_ptr<Object>> spawned;  // waiting to join
};

class Bolder : public Object
{
public:
    Bolder(float startx, float starty, float angle) : Object(Kind::Bolder, startx, starty) {
        shape_points = initialize_shape();
        hit_radius = calculate_hit_radius();
        this->angle = angle;
        velX += std::cos(angle) * thrust;
        velY += std::sin(angle) * thrust;
    }

    void update(const Input& input, float dt, World& world) override {
        (void) input;
        (void) world;

        angle += 0.01;
        if(angle >= 360) {angle = 0;}
        
        if(expires){
            time_till_expiry -= dt;
            if (time_till_expiry < 0) {
                destroy();
            }
        }
        
        move(dt);
    }

    void onCollision(const Object& other, World& world) override {
        (void) world;
        if (other.getKind() == Kind::Missle) {
            destroy();
        }
    }

    void draw(SDL_Renderer* renderer) const override {
        unsigned count = shape_points.size();

        SDL_SetRenderDrawColor(renderer, color.r, color.g, color.b, color.a);
        const float c = std::cos(angle);
        const float s = std::sin(angle);
        std::cout << "angle:" << angle << std::endl;
        std::vector<SDL_FPoint> points(count);
        for (std::size_t i = 0; i < count; ++i) {
            points[i].x = x + shape_points[i].x * c - shape_points[i].y * s;
            points[i].y = y + shape_points[i].x * s + shape_points[i].y * c;
        }
        SDL_RenderLines(renderer, points.data(), static_cast<int>(count));
    }


private:
    // Outline centered on (0, 0). The last point repeats the
    // first one to close the shape.
    static std::vector<SDL_FPoint> initialize_shape() {
        return {
            { 17.5f, 7.5f },
            { 10.5f, -17.5f },
            { -7.5f, -7.5f },
            { -17.5f, 2.5f },
            { -11.5f, 9.5f },
            { 2.5f, 17.5f },
            { 17.5f, 7.5f },
        };
    }

    float angle = 0;
    float thrust =  100.00;
    bool expires = true;
    float time_till_expiry = 10.0f;  // seconds
     SDL_Color color = { 140, 50, 120, 255 };

};

class Missle : public Object
{
public:
    Missle(float startx, float starty, float angle) : Object(Kind::Missle, startx, starty) {
        shape_points = initialize_shape();
        hit_radius = calculate_hit_radius();
        this->angle = angle;
        velX += std::cos(angle) * thrust;
        velY += std::sin(angle) * thrust;
    }

    void update(const Input& input, float dt, World& world) override {
        (void) input;
        (void) world;
 
        time_till_expiry -= dt;
        if (time_till_expiry < 0) {
            destroy();
        }

        move(dt);
    }

    void onCollision(const Object& other, World& world) override {
        (void) world;
        if (other.getKind() == Kind::Bolder) {
            destroy();
        }
    }

    void draw(SDL_Renderer* renderer) const override {
        unsigned count = shape_points.size();

        SDL_SetRenderDrawColor(renderer, color.r, color.g, color.b, color.a);
        const float c = std::cos(angle);
        const float s = std::sin(angle);

        std::vector<SDL_FPoint> points(count);
        for (std::size_t i = 0; i < count; ++i) {
            points[i].x = x + shape_points[i].x * c - shape_points[i].y * s;
            points[i].y = y + shape_points[i].x * s + shape_points[i].y * c;
        }
        SDL_RenderLines(renderer, points.data(), static_cast<int>(count));
    }


private:
    // Outline around (0, 0), nose pointing right. The last point repeats the
    // first one to close the shape.
    static std::vector<SDL_FPoint> initialize_shape() {
        return {
            { 10.0f, 0.0f },
            { 0.0f, 0.0f },
            { -5.0f, -5.0f },
            { -5.0f, 5.0f },
            { 0.0f, 0.0f },
        };
    }

    float angle = 0;
    float thrust =  500.00;
    float time_till_expiry = 1.5f;  // seconds
     SDL_Color color = { 100, 100, 255, 255 };

};

class Ship : public Object
{
public:
    Ship(float startX, float startY) : Object(Kind::Ship, startX, startY) {
        shape_points = initialize_shape();
        hit_radius = calculate_hit_radius();
    }

    void update(const Input& input, float dt, World& world) override {
        engine_on = input.thrust;

        // Fire from the nose, no faster than once per fire_delay
        fire_timer -= dt;
        if (input.fire && fire_timer <= 0.0f) {
            fire_timer = fire_delay;
            const float noseX = x + std::cos(angle) * 17.0f;
            const float noseY = y + std::sin(angle) * 17.0f;
            world.spawn<Missle>(noseX, noseY, angle);
        }

        if (input.left)  angle -= turnSpeed * dt;
        if (input.right) angle += turnSpeed * dt;

        if (input.thrust) {
            // Speed up in the direction the nose points
            velX += std::cos(angle) * thrustPower * dt;
            velY += std::sin(angle) * thrustPower * dt;

            // Switch between the small and large flame
            flame_timer += dt;
            if (flame_timer >= flame_time) {
                flame_timer = 0.0f;
                big_flame = !big_flame;
            }
        }

        // Drag slowly brings the ship to a stop
        const float slow = std::exp(-drag * dt);
        velX *= slow;
        velY *= slow;

        move(dt);
    }

    void onCollision(const Object& other, World& world) override {
        (void) world;
        if (other.getKind() == Kind::Bolder) {
            destroy();
        }
    }

    void draw(SDL_Renderer* renderer) const override {
        const SDL_FPoint exhaust_sm[3] = {
            { -9.0f, -2.0f }, { -14.0f, 0.0f }, { -9.0f, 2.0f }
        };
        const SDL_FPoint exhaust_lg[3] = {
            { -10.0f, -4.0f }, { -20.0f, 0.0f }, { -10.0f, 4.0f }
        };

        SDL_SetRenderDrawColor(renderer, color.r, color.g, color.b, color.a);
        drawShape(renderer, shape_points.data(), shape_points.size());

        if (engine_on) {
            drawShape(renderer, big_flame ? exhaust_lg : exhaust_sm, 3);
        }
    }

private:
    // Outline around (0, 0), nose pointing right. The last point repeats the
    // first one to close the shape.
    static std::vector<SDL_FPoint> initialize_shape() {
        return {
            { 17.0f, 0.0f },
            { -12.0f, -11.0f },
            { -7.0f, 0.0f },
            { -12.0f, 11.0f },
            { 17.0f, 0.0f },
        };
    }

    // Rotate an outline, move it to the ship's position, and draw it.
    void drawShape(SDL_Renderer* renderer, const SDL_FPoint* shape, std::size_t count) const {
        const float c = std::cos(angle);
        const float s = std::sin(angle);

        std::vector<SDL_FPoint> points(count);
        for (std::size_t i = 0; i < count; ++i) {
            points[i].x = x + shape[i].x * c - shape[i].y * s;
            points[i].y = y + shape[i].x * s + shape[i].y * c;
        }
        SDL_RenderLines(renderer, points.data(), static_cast<int>(count));
    }

    bool engine_on = false;
    bool big_flame = false;
    float flame_timer = 0.0f;        // seconds since the flame last changed
    float flame_time = 0.05f;        // seconds between changes
    float fire_timer = 0.0f;         // seconds until the ship can fire again
    float fire_delay = 0.25f;        // seconds between shots
    float angle = -SDL_PI_F / 2.0f;  // radians: 0 points right, so this is up
    float turnSpeed = 4.0f;          // radians per second
    float thrustPower = 250.0f;      // pixels per second, gained each second
    float drag = 0.5f;               // higher stops the ship sooner
    SDL_Color color = { 120, 220, 255, 255 };
};

int main(int argc, char* argv[]) {
    (void) argc;
    (void) argv;

    if (!SDL_Init(SDL_INIT_VIDEO)) {
        SDL_Log("SDL_Init failed: %s", SDL_GetError());
        return 1;
    }

    SDL_Window* window = nullptr;
    SDL_Renderer* renderer = nullptr;

    if (!SDL_CreateWindowAndRenderer("SDL3 + Code::Blocks", WIDTH, HEIGHT, 0, &window, &renderer)) {
        SDL_Log("Window/Renderer creation failed: %s", SDL_GetError());
        SDL_Quit();
        return 1;
    }

    SDL_SetRenderVSync(renderer, 1);

    World world;
    world.spawn<Ship>(WIDTH / 2.0f, HEIGHT / 2.0f);
    world.spawn<Bolder>(WIDTH / 3.0f, HEIGHT / 3.0f, 90);

    bool running = true; 
    SDL_Event event;
    Uint64 lastTime = SDL_GetTicksNS();

    while (running) {
        // 1. Events
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_EVENT_QUIT) {
                running = false;
            }
        }

        // 2. Update
        const Uint64 now = SDL_GetTicksNS();
        float dt = static_cast<float>(now - lastTime) / 1.0e9f;  // seconds since the last frame
        lastTime = now;
        if (dt > 0.05f) dt = 0.05f;  // don't jump ahead after a stall

        world.update(readInput(), dt);

        // 3. Draw
        SDL_SetRenderDrawColor(renderer, 8, 10, 18, 255);
        SDL_RenderClear(renderer);
        world.draw(renderer);
        SDL_RenderPresent(renderer);
    }
    //end run loop

    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}
