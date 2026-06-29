# Gravity-Simulator
Gravity simulator written in C++ with OpenGL and GLM. Briefly, gravity is evolved using the first Post-Newtonian approximation of the Einstein-Infeld-Hoffmann equations of motion. Light distortion is implemented using a form of raytracer in which the rays are integrated through the Schwarzchild geodesic. These approximations of numerical relativity are made such that the program can run in-time.
# Project Setup and Body Configuration

This project uses a `Sphere` struct to represent celestial bodies such as planets, stars, and black holes.

## Sphere Struct

```cpp
struct Sphere {
    glm::dvec3 position;
    glm::dvec3 velocity;
    glm::dvec3 acceleration;

    float radius;
    glm::vec3 color;
    double mass;

    Mesh* mesh;

    glm::dvec3 old_acc = glm::dvec3(0.0, 0.0, 0.0);
    glm::dvec3 old_velocity = glm::dvec3(0.0);

    bool black_hole = false;
    bool sun = false;
};
```

## Adding More Bodies

To add a new body, create a `Sphere` instance and add it to the `Spheres` vector.

Example: adding Neptune.

```cpp
Sphere neptune = Sphere{
    glm::dvec3(1.0, 1.0, 1.0),          // position
    glm::dvec3(0.0),                    // velocity
    glm::dvec3(0.0),                    // acceleration
    0.100f,                             // radius
    glm::vec3(0.20f, 0.35f, 0.90f),     // color
    5.151e-5,                           // mass
    &sphereMesh                         // mesh
};

std::vector<Sphere*> Spheres;
Spheres.push_back(&neptune);
```

## Black Holes

Black holes are created when a body is added where its defined radius is smaller than or equal to its Schwarzchild's radius
The Schwarzchild radius is calculated based on the defined mass and real radius relative to the sun. More information on this is given in the comments where bodies are added.

## Controls

You can move around using WASD, shift, and space (similar to Minecraft)

G Toggles a rubber sheet grid

O Pauses the physics and mouse movement of the simulation

B Increases the observer's movement speed

ESC Exits the simulation

## Dependencies

The project requires:

* GLM
* OpenGL
* GLFW 3.3 Core
* glad



  * Download from: https://glad.dav1d.de/
* g++ 64-bit
