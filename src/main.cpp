#include <iostream>
#include <glad/glad.h>
#include <GLFW/glfw3.h>

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>

#include <vector>
#include <cmath>
#include <cstdint>
// ENSURE GNU compiler is pointed to the correct 64 bit installation "command": "C:\\msys64\\ucrt64\\bin\\g++.exe"
/*
Define vertices in an object, then, needs to be sent to the vertex shader, it creates memory on the GPU.
This is managed through the VBO (vertex buffer objects)

EBO - element buffer object, 
*/
/*
VAO must be bound before VBO
texel = pixel from a texture

skybox is a huge cube around the camera 
*/

// For normal objects
const char *vertexShaderSource = "#version 330 core\n"
    "layout (location = 0) in vec3 aPos;\n"
    "layout (location = 1) in vec3 aNormal;\n"
    "\n"
    "out vec3 Normal;\n"
    "out vec3 FragPos;\n"
    "\n"
    "uniform mat4 model;\n"
    "uniform mat4 view;\n"
    "uniform mat4 projection;\n"
    "\n"
    "void main()\n"
    "{\n"
    "   FragPos = vec3(model * vec4(aPos, 1.0));\n"
    "   Normal = mat3(transpose(inverse(model))) * aNormal;\n"
    "   gl_Position = projection * view * vec4(FragPos, 1.0);\n"
    "}\0";

const char *fragmentShaderSource = "#version 330 core\n"
    "out vec4 FragColor;\n"
    "\n"
    "in vec3 Normal;\n"
    "in vec3 FragPos;\n"
    "\n"
    "uniform vec3 uColor;\n"
    "uniform vec3 lightPos;\n"
    "\n"
    "void main()\n"
    "{\n"
    "   vec3 norm = normalize(Normal);\n"
    "   vec3 lightDir = normalize(lightPos - FragPos);\n"
    "\n"
    "   float diff = max(dot(norm, lightDir), 0.0);\n"
    "\n"
    "   vec3 ambient = 0.15 * uColor;\n"
    "   vec3 diffuse = diff * uColor;\n"
    "\n"
    "   FragColor = vec4(ambient + diffuse, 1.0);\n"
    "}\0";

const char *sunFragmentShaderSource = "#version 330 core\n"
    "out vec4 FragColor;\n"
    "\n"
    "in vec3 Normal;\n"
    "in vec3 FragPos;\n"
    "\n"
    "uniform vec3 uColor;\n"
    "uniform float time;\n"
    "\n"
    "float fakeNoise(vec3 p)\n"
    "{\n"
    "   return sin(p.x * 12.0 + time * 1.5) *\n"
    "          sin(p.y * 10.0 + time * 1.2) *\n"
    "          sin(p.z * 14.0 + time * 1.8);\n"
    "}\n"
    "\n"
    "void main()\n"
    "{\n"
    "   vec3 n = normalize(Normal);\n"
    "\n"
    "   float noise1 = fakeNoise(n);\n"
    "   float noise2 = fakeNoise(n * 2.3 + vec3(4.0, 1.0, 2.0));\n"
    "\n"
    "   float surface = 0.5 + 0.5 * noise1;\n"
    "   float detail = 0.5 + 0.5 * noise2;\n"
    "\n"
    "   vec3 darkOrange = vec3(1.0, 0.35, 0.02);\n"
    "   vec3 yellow = vec3(1.0, 0.85, 0.10);\n"
    "   vec3 whiteHot = vec3(1.0, 0.95, 0.55);\n"
    "\n"
    "   vec3 color = mix(darkOrange, yellow, surface);\n"
    "   color = mix(color, whiteHot, detail * 0.35);\n"
    "\n"
    "   FragColor = vec4(color, 1.0);\n"
    "}\0";

// For the star skybox
const char *vertexShaderSourceSkybox = "#version 330 core\n"
    "layout (location = 0) in vec3 aPos;\n"
    "out vec3 vDir;\n"
    "uniform mat4 view;\n"
    "uniform mat4 projection;\n"
    "void main()\n"
    "{\n"
    "vDir = aPos;\n"
    "vec4 pos = projection * view * vec4(aPos, 1.0);\n"
    "   gl_Position = pos.xyww;\n"
    "}\0";


//fract gives x - floor(x), mix(a,b,t) is linear interpolation mix(a,b,t)=a*(1-t)+b*t
const char *fragmentShaderSourceSkybox = R"GLSL(
#version 330 core

in vec3 vDir;
out vec4 FragColor;

uniform vec3 uCameraPos;

uniform vec3 uBlackHolePos;
uniform float uBlackHoleRadius;
// 1.0 = use uBlackHoleRadius as the Schwarzschild radius in the geodesic equation
// Values above 1.0 exaggerate curvature and are no longer physically scaled
uniform float uLensingStrength;

uniform vec3 uLightPos;
uniform float uTime;
uniform int uEnableLensing;

const int MAX_LENSED_OBJECTS = 16;
uniform int uObjectCount;
uniform vec4 uObjectPosRadius[MAX_LENSED_OBJECTS]; // xyz = position, w = radius
uniform vec4 uObjectColorType[MAX_LENSED_OBJECTS]; // rgb = color, a = type: 0 planet, 1 sun/emissive

const float PI = 3.14159265359;
const float FAR_TRACE_DISTANCE = 2000.0;

// The ray is reduced to its orbital plane and the null geodesic equation
//     U'' + U = 1.5 U^2, where U = Rs / r
const int GEODESIC_STEPS = 16000; // change for performance if needed, most get culled regardless
const float MIN_DPHI = 0.001;
const float MAX_DPHI = 0.004;
const float LENSING_WINDOW_RS = 800.0;

float hash(vec2 p)
{
    p = fract(p * vec2(123.34, 456.21));
    p += dot(p, p + 45.32);
    return fract(p.x * p.y);
}

vec3 starField(vec3 dir)
{
    dir = normalize(dir);

    float u = atan(dir.z, dir.x) / (2.0 * PI) + 0.5;
    float v = asin(clamp(dir.y, -1.0, 1.0)) / PI + 0.5;
    vec2 uv = vec2(u, v);

    vec3 color = vec3(0.0);

    for (int layer = 0; layer < 3; ++layer)
    {
        float gridSize = layer == 0 ? 90.0 : (layer == 1 ? 160.0 : 260.0);
        float threshold = layer == 0 ? 0.975 : (layer == 1 ? 0.985 : 0.992);

        vec2 grid = uv * gridSize;
        vec2 cell = floor(grid);
        vec2 local = fract(grid) - 0.5;

        float rnd = hash(cell + float(layer) * 91.7);
        float exists = step(threshold, rnd);

        float size = mix(0.05, 0.16, hash(cell + 17.0 + float(layer)));
        float distToStar = length(local);

        float star = smoothstep(size, 0.0, distToStar) * exists;
        float brightness = mix(0.35, 1.8, hash(cell + 31.0));

        color += vec3(1.0) * star * brightness;
    }

    float band = exp(-pow(abs(dir.y) * 4.0, 2.0));
    color += vec3(0.035, 0.055, 0.11) * band;

    return color;
}

// Returns the first hit on a precomputed segment, or -1.0 when there is no hit.
// Passing the segment and its squared length avoids rebuilding them for every
// object during every geodesic step.
float segmentSphereHitT(
    vec3 segmentStart,
    vec3 segment,
    float segmentLengthSq,
    vec3 center,
    float radius)
{
    vec3 oc = segmentStart - center;

    // Algebraically equivalent to the full quadratic, with the common factors
    // of two removed: discriminant = halfB^2 - A*C.
    float halfB = dot(oc, segment);
    float C = dot(oc, oc) - radius * radius;
    float discriminant = halfB * halfB - segmentLengthSq * C;

    if (discriminant < 0.0 || segmentLengthSq < 0.0000001)
    {
        return -1.0;
    }

    float sqrtD = sqrt(discriminant);
    float invA = 1.0 / segmentLengthSq;

    float t = (-halfB - sqrtD) * invA;
    if (t >= 0.0 && t <= 1.0)
    {
        return t;
    }

    t = (-halfB + sqrtD) * invA;
    return (t >= 0.0 && t <= 1.0) ? t : -1.0;
}

float fakeSunNoise(vec3 p)
{
    return sin(p.x * 12.0 + uTime * 1.5) *
           sin(p.y * 10.0 + uTime * 1.2) *
           sin(p.z * 14.0 + uTime * 1.8);
}

vec3 shadeSunObject(vec3 hitPoint, vec3 rayDir, vec3 center, vec3 baseColor)
{
    vec3 n = normalize(hitPoint - center);

    float noise1 = fakeSunNoise(n);
    float noise2 = fakeSunNoise(n * 2.3 + vec3(4.0, 1.0, 2.0));

    float surface = 0.5 + 0.5 * noise1;
    float detail = 0.5 + 0.5 * noise2;

    vec3 darkOrange = vec3(1.0, 0.35, 0.02) * max(baseColor, vec3(0.35));
    vec3 yellow = vec3(1.0, 0.85, 0.10);
    vec3 whiteHot = vec3(1.0, 0.95, 0.55);

    vec3 color = mix(darkOrange, yellow, surface);
    color = mix(color, whiteHot, detail * 0.35);

    float facing = max(dot(n, -rayDir), 0.0);
    float limbGlow = pow(1.0 - facing, 2.0);

    return color * (1.3 + 0.45 * limbGlow) * 6.0;
}

vec3 shadePlanetObject(vec3 hitPoint, vec3 rayDir, vec3 center, vec3 baseColor)
{
    vec3 n = normalize(hitPoint - center);
    vec3 lightDir = normalize(uLightPos - hitPoint);

    float diffuse = max(dot(n, lightDir), 0.0);
    float ambient = 0.12;

    float rim = pow(1.0 - max(dot(n, -rayDir), 0.0), 2.0) * 0.12;

    return baseColor * (ambient + diffuse * 0.95 + rim);
}

vec3 shadeLensedObject(int objectIndex, vec3 hitPoint, vec3 rayDir)
{
    vec3 center = uObjectPosRadius[objectIndex].xyz;
    vec3 baseColor = uObjectColorType[objectIndex].rgb;
    int objectType = int(uObjectColorType[objectIndex].a + 0.5);

    if (objectType == 1)
    {
        return shadeSunObject(hitPoint, rayDir, center, baseColor);
    }

    return shadePlanetObject(hitPoint, rayDir, center, baseColor);
}

vec3 traceObjectsOrStars(vec3 origin, vec3 dir)
{
    dir = normalize(dir);

    vec3 raySegment = dir * FAR_TRACE_DISTANCE;
    float raySegmentLengthSq = dot(raySegment, raySegment);

    int closestIndex = -1;
    float closestT = 2.0;
    vec3 closestHit = vec3(0.0);

    int objectCount = min(max(uObjectCount, 0), MAX_LENSED_OBJECTS);

    for (int objectIndex = 0; objectIndex < MAX_LENSED_OBJECTS; ++objectIndex)
    {
        if (objectIndex >= objectCount)
        {
            break;
        }

        vec3 center = uObjectPosRadius[objectIndex].xyz;
        float radius = uObjectPosRadius[objectIndex].w;

        // Prevent immediate self-hit when the camera starts inside/very close to an object.
        if (length(origin - center) <= radius * 1.05)
        {
            continue;
        }

        float hitT = segmentSphereHitT(
            origin,
            raySegment,
            raySegmentLengthSq,
            center,
            radius);

        if (hitT >= 0.0 && hitT < closestT)
        {
            closestT = hitT;
            closestIndex = objectIndex;
            closestHit = origin + hitT * raySegment;
        }
    }

    if (closestIndex >= 0)
    {
        return shadeLensedObject(closestIndex, closestHit, dir);
    }

    return starField(dir);
}

float schwarzschildAcceleration(float U)
{
    U = max(U, 0.0);

    // U = Rs/r. Schwarzschild null geodesic:
    //     d2U/dphi2 + U = 3/2 U^2
    return 1.5 * U * U - U;
}

void rk4SchwarzschildStep(inout float U, inout float Q, float h)
{
    // Scalar form of the same RK4 integration. This avoids constructing and
    // copying temporary vec2 values in the hottest loop.
    float halfH = 0.5 * h;

    float k1U = Q;
    float k1Q = schwarzschildAcceleration(U);

    float k2U = Q + halfH * k1Q;
    float k2Q = schwarzschildAcceleration(U + halfH * k1U);

    float k3U = Q + halfH * k2Q;
    float k3Q = schwarzschildAcceleration(U + halfH * k2U);

    float k4U = Q + h * k3Q;
    float k4Q = schwarzschildAcceleration(U + h * k3U);

    float sixthH = h / 6.0;
    U += sixthH * (k1U + 2.0 * k2U + 2.0 * k3U + k4U);
    Q += sixthH * (k1Q + 2.0 * k2Q + 2.0 * k3Q + k4Q);
}

void geodesicBasisAt(float phi, vec3 eR0, vec3 ePhi0, out vec3 eR, out vec3 ePhi)
{
    // Evaluated once per step. The original path evaluated this basis twice.
    float c = cos(phi);
    float s = sin(phi);

    eR = c * eR0 + s * ePhi0;
    ePhi = -s * eR0 + c * ePhi0;
}

vec3 traceSchwarzschildGeodesic(vec3 origin, vec3 dir)
{
    dir = normalize(dir);

    float horizonRs = max(uBlackHoleRadius, 0.00001);

    // For a physically scaled render, keep uLensingStrength at 1.0.
    // Increasing this scales the effective Schwarzschild radius used by the
    // geodesic equation while the drawn horizon remains horizonRs.
    float curvatureRs = horizonRs * max(uLensingStrength, 0.0001);

    vec3 rel = origin - uBlackHolePos;
    float r0 = length(rel);

    if (r0 <= horizonRs * 1.001)
    {
        return vec3(0.0);
    }

    // Treating rays far away as being in flat space to skip integration.
    vec3 toBH = uBlackHolePos - origin;
    float tClosest = dot(toBH, dir);
    vec3 closestFlatPoint = origin + dir * max(tClosest, 0.0);
    float flatImpact = length(uBlackHolePos - closestFlatPoint);

    if (tClosest <= 0.0 || flatImpact > horizonRs * LENSING_WINDOW_RS)
    {
        return traceObjectsOrStars(origin, dir);
    }

    vec3 eR0 = rel / r0;
    float radialComponent = dot(dir, eR0);
    vec3 tangentComponent = dir - radialComponent * eR0;
    float tangentialComponent = length(tangentComponent);

    // Pure radial ray. Inward radial photons are captured; outward ones escape.
    if (tangentialComponent < 0.00001)
    {
        if (radialComponent < 0.0)
        {
            return vec3(0.0);
        }
        return traceObjectsOrStars(origin, dir);
    }

    // ePhi0 is chosen so that phi increases in the current tangential direction.
    vec3 ePhi0 = tangentComponent / tangentialComponent;

    float U = curvatureRs / r0;
    float Q = -U * radialComponent / tangentialComponent; // dU/dphi
    float phi = 0.0;

    vec3 previousPoint = origin;
    vec3 previousDir = dir;

    float nearRadius = horizonRs * 3.0;
    float farRadius = horizonRs * 18.0;

    // The camera/object self-hit test and orbital-plane test are invariant
    // across the whole geodesic. Cache their result as a bit mask instead of
    // repeating them during every integration step.
    int objectCount = min(max(uObjectCount, 0), MAX_LENSED_OBJECTS);
    uint activeObjectMask = 0u;
    vec3 orbitalPlaneNormal = normalize(cross(eR0, ePhi0));

    for (int objectIndex = 0; objectIndex < MAX_LENSED_OBJECTS; ++objectIndex)
    {
        if (objectIndex >= objectCount)
        {
            break;
        }

        vec4 sphere = uObjectPosRadius[objectIndex];

        // Every integrated point lies in the plane through the black hole
        // spanned by eR0/ePhi0. A sphere wholly outside it cannot be hit.
        float planeDistance =
            abs(dot(sphere.xyz - uBlackHolePos, orbitalPlaneNormal));
        float planeCullRadius = sphere.w + max(sphere.w, 1.0) * 0.000001;

        bool outsideCameraObject =
            length(origin - sphere.xyz) > sphere.w * 1.05;
        bool intersectsOrbitalPlane = planeDistance <= planeCullRadius;

        if (outsideCameraObject && intersectsOrbitalPlane)
        {
            activeObjectMask |= (1u << uint(objectIndex));
        }
    }

    for (int stepIndex = 0; stepIndex < GEODESIC_STEPS; ++stepIndex)
    {
        float currentR = curvatureRs / max(U, 0.000001);

        // Take smaller angular steps near the photon-sphere/horizon region.
        float nearHole = 1.0 - smoothstep(nearRadius, farRadius, currentR);
        float dPhi = mix(MAX_DPHI, MIN_DPHI, nearHole);

        rk4SchwarzschildStep(U, Q, dPhi);
        phi += dPhi;

        if (U <= 0.000001)
        {
            return starField(previousDir);
        }

        float r = curvatureRs / U;

        // Event horizon capture. Test before evaluating the orbital basis.
        if (r <= horizonRs)
        {
            return vec3(0.0);
        }

        vec3 eR;
        vec3 ePhi;
        geodesicBasisAt(phi, eR0, ePhi0, eR, ePhi);

        vec3 currentPoint = uBlackHolePos + eR * r;

        // Check whether the curved light path crossed any visible object.
        if (activeObjectMask != 0u)
        {
            vec3 segment = currentPoint - previousPoint;
            float segmentLengthSq = dot(segment, segment);

            for (int objectIndex = 0; objectIndex < MAX_LENSED_OBJECTS; ++objectIndex)
            {
                if (objectIndex >= objectCount)
                {
                    break;
                }

                uint objectBit = 1u << uint(objectIndex);
                if ((activeObjectMask & objectBit) == 0u)
                {
                    continue;
                }

                vec4 sphere = uObjectPosRadius[objectIndex];
                float hitT = segmentSphereHitT(
                    previousPoint,
                    segment,
                    segmentLengthSq,
                    sphere.xyz,
                    sphere.w);

                if (hitT >= 0.0)
                {
                    vec3 hitPoint = previousPoint + hitT * segment;
                    vec3 segmentDir = segment * inversesqrt(segmentLengthSq);
                    return shadeLensedObject(objectIndex, hitPoint, segmentDir);
                }
            }
        }

        // Reuse the already-evaluated basis instead of recomputing sin/cos.
        vec3 currentDir =
            normalize((-Q / max(U, 0.000001)) * eR + ePhi);

        // Escaped far from the black hole while moving outward.
        if (r > FAR_TRACE_DISTANCE && Q < 0.0)
        {
            return starField(currentDir);
        }

        previousPoint = currentPoint;
        previousDir = currentDir;
    }

    return starField(previousDir);
}

void main()
{
    vec3 rayDir = normalize(vDir);

    vec3 color;

    if (uEnableLensing == 0)
    {
        color = traceObjectsOrStars(uCameraPos, rayDir);
    }
    else
    {
        color = traceSchwarzschildGeodesic(uCameraPos, rayDir);
    }

    color = color / (color + vec3(1.0));

    FragColor = vec4(color, 1.0);
}
)GLSL";


// grid for flamm parabola
const char* lineVertexShaderSource = "#version 330 core\n"
    "layout (location = 0) in vec3 aPos;\n"
    "uniform mat4 model;\n"
    "uniform mat4 view;\n"
    "uniform mat4 projection;\n"
    "void main()\n"
    "{\n"
    "    gl_Position = projection * view * model * vec4(aPos, 1.0);\n"
    "}\0";

const char* lineFragmentShaderSource = "#version 330 core\n"
    "out vec4 FragColor;\n"
    "uniform vec3 uColor;\n"
    "void main()\n"
    "{\n"
    "    FragColor = vec4(uColor, 1.0);\n"
    "}\0";

struct Mesh {
    unsigned int VAOmesh = 0;
    unsigned int VBOmesh = 0;
    unsigned int vertexCount = 0;
};

struct LineMesh {
    unsigned int VAO = 0;
    unsigned int VBO = 0;
    unsigned int vertexCount = 0;
};

struct Sphere {
    glm::dvec3 position; //double
    glm::dvec3 velocity; //double
    glm::dvec3 acceleration; //double
    float radius;
    glm::vec3 color;
    double mass;
    Mesh* mesh;
    glm::dvec3 old_acc = glm::dvec3(0.0, 0.0, 0.0);
    bool black_hole = false;
    bool sun = false;
    glm::dvec3 old_velocity = glm::dvec3(0.0);
};


// camera setup
glm::vec3 cameraPos = glm::vec3(0.0f, 0.0f,  3.0f);
glm::vec3 cameraFront = glm::vec3(0.0f, 0.0f, -1.0f);
glm::vec3 cameraUp = glm::vec3(0.0f, 1.0f,  0.0f);
float deltaTime = 0.0f;
float lastFrame = 0.0f;

// Mouse movement and rotation setup (Euler angles)
float pitch = 0.0f;
float yaw = -90.0f;
bool firstMouse = true;
float lastX = 0.0f;
float lastY = 0.0f;

void drawSphere(const Sphere& sphere, unsigned int shaderProgram, int modelLoc, int colorLoc) {
    glm::mat4 model = glm::mat4(1.0f);

    model = glm::translate(model, glm::vec3(sphere.position));
    model = glm::scale(model, glm::vec3(sphere.radius));

    glUseProgram(shaderProgram);
    glUniformMatrix4fv(modelLoc, 1, GL_FALSE, glm::value_ptr(model));

    glUniform3fv(colorLoc, 1, glm::value_ptr(sphere.color));

    glBindVertexArray(sphere.mesh->VAOmesh);
    glDrawArrays(GL_TRIANGLES, 0, sphere.mesh->vertexCount);
}

std::vector<float> createSphereVertices(int sectors, int stacks) {
    std::vector<float> vertices;
    const float PI = 3.14159265359f;

    auto pointOnSphere = [&](int i, int j) {
        float phi = PI * static_cast<float>(i) / stacks;
        float theta = 2.0f * PI * static_cast<float>(j) / sectors;

        float x = sin(phi) * cos(theta);
        float y = cos(phi);
        float z = sin(phi) * sin(theta);

        return glm::vec3(x, y, z);
    };

    auto pushVertex = [&](const glm::vec3& p) {
    glm::vec3 normal = glm::normalize(p);

        // position
        vertices.push_back(p.x);
        vertices.push_back(p.y);
        vertices.push_back(p.z);

        // normal
        vertices.push_back(normal.x);
        vertices.push_back(normal.y);
        vertices.push_back(normal.z);
    };

    for (int i = 0; i < stacks; i++) {
        for (int j = 0; j < sectors; j++) {
            glm::vec3 p1 = pointOnSphere(i, j);
            glm::vec3 p2 = pointOnSphere(i + 1, j);
            glm::vec3 p3 = pointOnSphere(i, j + 1);
            glm::vec3 p4 = pointOnSphere(i + 1, j + 1);

            if (i != 0) {
                pushVertex(p1);
                pushVertex(p2);
                pushVertex(p3);
            }

            if (i != stacks - 1) {
                pushVertex(p3);
                pushVertex(p2);
                pushVertex(p4);
            }
        }
    }

    return vertices;
}
int escape = 0;
int display_grid = 0;
int boost = 0;
bool gWasPressed = false;
bool oWasPressed = false;
bool bWasPressed = false;
void processInput(GLFWwindow *window) {
    const float cameraSpeed = static_cast<float>(2.5f * deltaTime);

    if (glfwGetKey(window, GLFW_KEY_ESCAPE) == GLFW_PRESS)
        glfwSetWindowShouldClose(window, true);

    bool gIsPressed = glfwGetKey(window, GLFW_KEY_G) == GLFW_PRESS;
    if (gIsPressed && !gWasPressed)
        display_grid ^= 1;
    gWasPressed = gIsPressed;

    bool oIsPressed = glfwGetKey(window, GLFW_KEY_O) == GLFW_PRESS;
    if (oIsPressed && !oWasPressed)
        escape ^= 1;
    oWasPressed = oIsPressed;

    bool bIsPressed = glfwGetKey(window, GLFW_KEY_B) == GLFW_PRESS;
    if (bIsPressed && !bWasPressed)
        boost ^= 1;
    bWasPressed = bIsPressed;
    
    if (glfwGetKey(window, GLFW_KEY_W) == GLFW_PRESS)
        cameraPos += (cameraSpeed + 4*cameraSpeed*boost) * cameraFront;
    if (glfwGetKey(window, GLFW_KEY_S) == GLFW_PRESS)
        cameraPos -= (cameraSpeed + 4*cameraSpeed*boost) * cameraFront;
    if (glfwGetKey(window, GLFW_KEY_A) == GLFW_PRESS)
        cameraPos -= glm::normalize(glm::cross(cameraFront, cameraUp)) * (cameraSpeed + 4*cameraSpeed*boost);
    if (glfwGetKey(window, GLFW_KEY_D) == GLFW_PRESS)
        cameraPos += glm::normalize(glm::cross(cameraFront, cameraUp)) * (cameraSpeed + 4*cameraSpeed*boost);
    if (glfwGetKey(window, GLFW_KEY_SPACE) == GLFW_PRESS)
        cameraPos.y += (cameraSpeed + 4*cameraSpeed*boost);
    if (glfwGetKey(window, GLFW_KEY_LEFT_SHIFT) == GLFW_PRESS)
        cameraPos.y -= (cameraSpeed + 4*cameraSpeed*boost);
    }

Sphere* findActiveBlackHole(const std::vector<Sphere*>& spheres) {
    for (Sphere* sphere : spheres) {
        if (sphere != nullptr && sphere->black_hole) {
            return sphere;
        }
    }

    return nullptr;
}


void mouse_callback(GLFWwindow* window, double xpos, double ypos) {
    if (firstMouse) {
        lastX = xpos;
        lastY = ypos;
        firstMouse = false;
    }
  
    float xoffset = xpos - lastX;
    float yoffset = lastY - ypos; 
    lastX = xpos;
    lastY = ypos;

    float sensitivity = 0.1f;
    xoffset *= sensitivity;
    yoffset *= sensitivity;

    yaw += xoffset;
    pitch += yoffset;

    if(pitch > 89.0f)
        pitch = 89.0f;
    if(pitch < -89.0f)
        pitch = -89.0f;

    glm::vec3 direction;
    direction.x = cos(glm::radians(yaw)) * cos(glm::radians(pitch));
    direction.y = sin(glm::radians(pitch));
    direction.z = sin(glm::radians(yaw)) * cos(glm::radians(pitch));
    cameraFront = glm::normalize(direction);
}  

// Some required universal constants
constexpr double PI = 3.14159265358979;
constexpr double G = 4*PI*PI; // assuming use of AU and mass in solar masses
constexpr double C = 63241.0770843; //AU per year
const double c_sq = C * C;
const double eps_sq = 1e-18;
const double speedFactor = 10.0;
//double dt = static_cast<double>(deltaTime*speedFactor)/(365.25 *24.0*3600.0);
const double dt = speedFactor / 365.25 / 24.0;


void Accelerate(std::vector<Sphere*>& Spheres) {
    //std::vector<glm::dvec3> base_acc(Spheres.size(), glm::dvec3(0.0));
    std::vector<glm::dvec3> newtonian_acc(Spheres.size(), glm::dvec3(0.0));
    std::vector<double> potential(Spheres.size(), 0.0);

    // Newtonian acceleration and gravitational potential
    for (size_t a = 0; a < Spheres.size(); ++a) {
        Sphere* sphere_a = Spheres[a];
        for (size_t b = 0; b < Spheres.size(); ++b) {
            if (a == b)
                continue;
            Sphere* sphere_b = Spheres[b];
            glm::dvec3 rab = sphere_a->position - sphere_b->position;
            double r_ab_sq = glm::dot(rab, rab);
            if (r_ab_sq <= eps_sq)
                continue;
            double r_ab = std::sqrt(r_ab_sq);
            glm::dvec3 n_ab = rab / r_ab;
            double gm_b = G * sphere_b->mass;
            newtonian_acc[a] -= n_ab * (gm_b / r_ab_sq);
            potential[a] += gm_b / r_ab;
        }
    }

    // Newtonian + 1PN/EIH correction
    for (size_t a = 0; a < Spheres.size(); ++a) {
        Sphere* sphere_a = Spheres[a];
        glm::dvec3 temp_acc = newtonian_acc[a];
        glm::dvec3 pn_acc = glm::dvec3(0.0);
        glm::dvec3 v_a = sphere_a->velocity;
        double v_a_sq = glm::dot(v_a, v_a);
        for (size_t b = 0; b < Spheres.size(); ++b) {
            if (a == b)
                continue;

            Sphere* sphere_b = Spheres[b];
            glm::dvec3 rab = sphere_a->position - sphere_b->position;
            double r_ab_sq = glm::dot(rab, rab);
            if (r_ab_sq <= eps_sq)
                continue;

            double r_ab = std::sqrt(r_ab_sq);
            glm::dvec3 n_ab = rab / r_ab;
            glm::dvec3 v_b = sphere_b->velocity;
            double gm_b = G * sphere_b->mass;
            double factor = gm_b / r_ab_sq;
            double v_b_sq = glm::dot(v_b, v_b);
            double v_a_dot_v_b = glm::dot(v_a, v_b);
            double n_dot_v_b = glm::dot(n_ab, v_b);
            double n_dot_a_b_newtonian = glm::dot(n_ab, newtonian_acc[b]);
            double bracket = -v_a_sq- 2.0 * v_b_sq+ 4.0 * v_a_dot_v_b+ 1.5 * n_dot_v_b * n_dot_v_b +
                            4.0 * potential[a]+ potential[b]+ 0.5 * r_ab * n_dot_a_b_newtonian;
            glm::dvec3 term1 = n_ab * (factor * bracket);
            double velocity_factor = glm::dot(n_ab, v_a * 4.0 - v_b * 3.0);
            glm::dvec3 term2 = (v_a - v_b) * (factor * velocity_factor);
            glm::dvec3 term3 = newtonian_acc[b] * (3.5 * gm_b / r_ab);
            pn_acc += term1 + term2 + term3;
        }

        temp_acc += pn_acc / c_sq; 
        if (sphere_a->sun == true) {
            //temp_acc = glm::dvec3(0.0,0.0,0.0);
            temp_acc += 0;
        }
        static bool catcher = false;
        if (escape == 1) {
            catcher = true;
            sphere_a->old_velocity = sphere_a->velocity;
            sphere_a->acceleration = glm::dvec3(0.0);
            sphere_a->velocity = glm::dvec3(0.0);
        }
        else {
            if (catcher == true) {
                sphere_a->velocity = sphere_a->old_velocity;
                sphere_a->old_velocity = glm::dvec3(0.0);
                catcher = false;
            }
            sphere_a->acceleration = temp_acc;
        }
    }
}
std::vector<float> createFlammGridVertices(double visualRs,double maxR,int radialSegments,
                                            int angularSegments,double depthScale) {
    std::vector<float> vertices;

    auto addPoint = [&](double r, double theta) {
        double x = r * std::cos(theta);
        double y = r * std::sin(theta);

        // Flamm paraboloid: z = -2 sqrt(rs(r - rs))
        double z = -depthScale * 2.0 * std::sqrt(visualRs * (r - visualRs));

        vertices.push_back(static_cast<float>(x));
        vertices.push_back(static_cast<float>(y));
        vertices.push_back(static_cast<float>(z));
    };

    double rMin = visualRs * 1.001;

    // Circular rings
    for (int i = 0; i <= radialSegments; ++i) {
        double t = static_cast<double>(i) / radialSegments;
        double r = rMin + t * (maxR - rMin);

        for (int j = 0; j < angularSegments; ++j) {
            double theta1 = 2.0 * PI * j / angularSegments;
            double theta2 = 2.0 * PI * (j + 1) / angularSegments;

            addPoint(r, theta1);
            addPoint(r, theta2);
        }
    }

    // Radial spokes
    for (int j = 0; j < angularSegments; ++j) {
        double theta = 2.0 * PI * j / angularSegments;

        for (int i = 0; i < radialSegments; ++i) {
            double t1 = static_cast<double>(i) / radialSegments;
            double t2 = static_cast<double>(i + 1) / radialSegments;

            double r1 = rMin + t1 * (maxR - rMin);
            double r2 = rMin + t2 * (maxR - rMin);

            addPoint(r1, theta);
            addPoint(r2, theta);
        }
    }

    return vertices;
}

std::vector<float> createGravityPotentialGridVertices(
    const std::vector<Sphere*>& bodies,
    double halfSize,
    int resolution,
    double depthScale,
    double softening,
    double massThreshold,
    double maxDepth
) {
    std::vector<float> vertices;

    if (resolution <= 0)
        return vertices;

    auto heightAt = [&](double x, double z) {
        double height = 0.0;

        for (Sphere* body : bodies) {
            if (body == nullptr)
                continue;

            if (body->mass < massThreshold)
                continue;

            // Grid is in the X-Z plane, so compare against body x/z
            double dx = x - body->position.x;
            double dz = z - body->position.z;

            double r = std::sqrt(dx * dx + dz * dz + softening * softening);

            // Fake visual mass scaling so smaller planets can still show dents
            double visualMass = std::pow(body->mass, 0.4);

            height -= depthScale * G * visualMass / r;
        }

        if (height < -maxDepth)
            height = -maxDepth;

        return height;
    };

    auto addPoint = [&](double x, double z) {
        double y = heightAt(x, z);

        vertices.push_back(static_cast<float>(x));
        vertices.push_back(static_cast<float>(y)); // dent goes on Y axis
        vertices.push_back(static_cast<float>(z));
    };

    double step = (2.0 * halfSize) / static_cast<double>(resolution);

    // Lines parallel to X
    for (int i = 0; i <= resolution; ++i) {
        double z = -halfSize + i * step;

        for (int j = 0; j < resolution; ++j) {
            double x1 = -halfSize + j * step;
            double x2 = -halfSize + (j + 1) * step;

            addPoint(x1, z);
            addPoint(x2, z);
        }
    }

    // Lines parallel to Z
    for (int i = 0; i <= resolution; ++i) {
        double x = -halfSize + i * step;

        for (int j = 0; j < resolution; ++j) {
            double z1 = -halfSize + j * step;
            double z2 = -halfSize + (j + 1) * step;

            addPoint(x, z1);
            addPoint(x, z2);
        }
    }

    return vertices;
}

int main() {
    const uint16_t x_size = 1920;
    const uint16_t y_size = 1080;

    glfwInit();
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);

    GLFWwindow* window = glfwCreateWindow(x_size, y_size, "Gravity Sim", NULL, NULL);
    glfwMakeContextCurrent(window);

    gladLoadGL();
    glViewport(0,0,x_size,y_size);
    
    // Basic shader
    unsigned int vertexShader;
    vertexShader = glCreateShader(GL_VERTEX_SHADER);
    // compilation of shader
    // input of: shader object, how many strings of source code (1), actual code, NULL
    glShaderSource(vertexShader, 1, &vertexShaderSource, NULL);
    glCompileShader(vertexShader);

    // For the fragment shader
    unsigned int fragmentShader;
    fragmentShader = glCreateShader(GL_FRAGMENT_SHADER);
    glShaderSource(fragmentShader, 1, &fragmentShaderSource, NULL);
    glCompileShader(fragmentShader);

    // Creating a Shader program
    unsigned int shaderProgram;
    shaderProgram = glCreateProgram();
    glAttachShader(shaderProgram, vertexShader);
    glAttachShader(shaderProgram, fragmentShader);
    glLinkProgram(shaderProgram);

    // Using?? shader program
    glUseProgram(shaderProgram);

    unsigned int vertexShaderSky;
    vertexShaderSky = glCreateShader(GL_VERTEX_SHADER);
    glShaderSource(vertexShaderSky, 1, &vertexShaderSourceSkybox, NULL);
    glCompileShader(vertexShaderSky);
    unsigned int fragmentShaderSky;
    fragmentShaderSky = glCreateShader(GL_FRAGMENT_SHADER);
    glShaderSource(fragmentShaderSky, 1, &fragmentShaderSourceSkybox, NULL);
    glCompileShader(fragmentShaderSky);
    // creating the shader program / pipeline
    unsigned int skyboxShaderProgram;
    skyboxShaderProgram = glCreateProgram();
    glAttachShader(skyboxShaderProgram, vertexShaderSky);
    glAttachShader(skyboxShaderProgram, fragmentShaderSky);
    glLinkProgram(skyboxShaderProgram);

    unsigned int fragmentShaderSun;
    fragmentShaderSun = glCreateShader(GL_FRAGMENT_SHADER);
    glShaderSource(fragmentShaderSun, 1, &sunFragmentShaderSource, NULL);
    glCompileShader(fragmentShaderSun);
    unsigned int sunShaderProgram;
    sunShaderProgram = glCreateProgram();
    glAttachShader(sunShaderProgram, vertexShader);
    glAttachShader(sunShaderProgram, fragmentShaderSun);
    glLinkProgram(sunShaderProgram);

    // grid lines
    unsigned int lineVertexShader;
    lineVertexShader = glCreateShader(GL_VERTEX_SHADER);
    glShaderSource(lineVertexShader, 1, &lineVertexShaderSource, NULL);
    glCompileShader(lineVertexShader);
    unsigned int lineFragmentShader;
    lineFragmentShader = glCreateShader(GL_FRAGMENT_SHADER);
    glShaderSource(lineFragmentShader, 1, &lineFragmentShaderSource, NULL);
    glCompileShader(lineFragmentShader);
    unsigned int lineShaderProgram;
    lineShaderProgram = glCreateProgram();
    glAttachShader(lineShaderProgram, lineVertexShader);
    glAttachShader(lineShaderProgram, lineFragmentShader);
    glLinkProgram(lineShaderProgram);


    float skyboxVertices[] = {
    -1.0f,  1.0f, -1.0f,
    -1.0f, -1.0f, -1.0f,
     1.0f, -1.0f, -1.0f,
     1.0f, -1.0f, -1.0f,
     1.0f,  1.0f, -1.0f,
    -1.0f,  1.0f, -1.0f,

    -1.0f, -1.0f,  1.0f,
    -1.0f, -1.0f, -1.0f,
    -1.0f,  1.0f, -1.0f,
    -1.0f,  1.0f, -1.0f,
    -1.0f,  1.0f,  1.0f,
    -1.0f, -1.0f,  1.0f,

     1.0f, -1.0f, -1.0f,
     1.0f, -1.0f,  1.0f,
     1.0f,  1.0f,  1.0f,
     1.0f,  1.0f,  1.0f,
     1.0f,  1.0f, -1.0f,
     1.0f, -1.0f, -1.0f,

    -1.0f, -1.0f,  1.0f,
    -1.0f,  1.0f,  1.0f,
     1.0f,  1.0f,  1.0f,
     1.0f,  1.0f,  1.0f,
     1.0f, -1.0f,  1.0f,
    -1.0f, -1.0f,  1.0f,

    -1.0f,  1.0f, -1.0f,
     1.0f,  1.0f, -1.0f,
     1.0f,  1.0f,  1.0f,
     1.0f,  1.0f,  1.0f,
    -1.0f,  1.0f,  1.0f,
    -1.0f,  1.0f, -1.0f,

    -1.0f, -1.0f, -1.0f,
    -1.0f, -1.0f,  1.0f,
     1.0f, -1.0f, -1.0f,
     1.0f, -1.0f, -1.0f,
    -1.0f, -1.0f,  1.0f,
     1.0f, -1.0f, 1.0f
    };

    std::vector<float> vertices = createSphereVertices(64, 32);
    Mesh sphereMesh;
    glGenVertexArrays(1, &sphereMesh.VAOmesh);
    glGenBuffers(1, &sphereMesh.VBOmesh);
    glBindVertexArray(sphereMesh.VAOmesh);
    glBindBuffer(GL_ARRAY_BUFFER, sphereMesh.VBOmesh);
    glBufferData(GL_ARRAY_BUFFER, vertices.size()*sizeof(float), vertices.data(), GL_DYNAMIC_DRAW);
    // position attribute
    glVertexAttribPointer(0,3,GL_FLOAT,GL_FALSE, 6 * sizeof(float),(void*)0);
    glEnableVertexAttribArray(0);

    // normal attribute
    glVertexAttribPointer(1, 3, GL_FLOAT,GL_FALSE, 6 * sizeof(float),(void*)(3 * sizeof(float)));
    glEnableVertexAttribArray(1);
    sphereMesh.vertexCount = static_cast<unsigned int>(vertices.size()/6);

    // For the star skybox
    unsigned int skyboxVAO;
    unsigned int skyboxVBO;
    glGenVertexArrays(1, &skyboxVAO);
    glGenBuffers(1, &skyboxVBO);
    glBindVertexArray(skyboxVAO);
    glBindBuffer(GL_ARRAY_BUFFER, skyboxVBO);
    glBufferData(GL_ARRAY_BUFFER, sizeof(skyboxVertices), skyboxVertices, GL_STATIC_DRAW);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 3*sizeof(float), (void*)0);
    glEnableVertexAttribArray(0);

    // For flamm rendering
    // Flamm paraboloid visual grid
    LineMesh gravityGrid;

    glGenVertexArrays(1, &gravityGrid.VAO);
    glGenBuffers(1, &gravityGrid.VBO);

    glBindVertexArray(gravityGrid.VAO);
    glBindBuffer(GL_ARRAY_BUFFER, gravityGrid.VBO);

    glBufferData(GL_ARRAY_BUFFER, 0, nullptr, GL_DYNAMIC_DRAW);

    glVertexAttribPointer(0,3,GL_FLOAT,GL_FALSE,3 * sizeof(float),(void*)0);

    glEnableVertexAttribArray(0);
    /* old renderer
     // For the VAO (vertex array object) - remembers how vertex data should be read and fed into the shader
    unsigned int VAO;
    unsigned int VBO;
    glGenVertexArrays(1, &VAO);
    glGenBuffers(1, &VBO);

    glBindVertexArray(VAO);
    glBindBuffer(GL_ARRAY_BUFFER, VBO);

    // GL_STATIC_DRAW GL_STREAM_DRAW GL_DYNAMIC_DRAW
    glBufferData(GL_ARRAY_BUFFER, sizeof(vertices), vertices, GL_STATIC_DRAW);
    // glVertexAttribPointer: which attribute were configuring (location=0 in the vertex shader)
    // ,size of attribute (vec3 so 3 values), type of data, whether we want it to be normalised, stride
    // which is the space between vertex attributes (for instance //position for x, y, z, R, G, B) would
    // want it to be 3*sizeof(float) to filter for colour),   
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 3*sizeof(float), (void*)0);
    glEnableVertexAttribArray(0);
    */

    // no longer needed in ram is now in vram
    glDeleteShader(vertexShader);
    glDeleteShader(fragmentShader);
    glDeleteShader(vertexShaderSky);
    glDeleteShader(fragmentShaderSky);
    glDeleteShader(fragmentShaderSun);
    glDeleteShader(lineFragmentShader);
    glDeleteShader(lineVertexShader);
    // Going 3D (apparently)
    glm::mat4 model = glm::mat4(1.0f);
    // transforming vertex coords to world coords
    //model = glm::rotate(model, glm::radians(-55.0f), glm::vec3(1.0f,0.0f,0.0f));
    // For the view matrix - Camera
    glm::vec3 cameraTarget = glm::vec3(0.0f, 0.0f, 0.0f);
    glm::vec3 cameraDirection = glm::normalize(cameraPos - cameraTarget);
    glm::vec3 up = glm::vec3(0.0f, 1.0f, 0.0f); 
    glm::vec3 cameraRight = glm::normalize(glm::cross(up, cameraDirection));
    glm::vec3 cameraUp = glm::cross(cameraDirection, cameraRight);
    glm::mat4 view;

    // for the projection matrix (zooming out is the same as moving everything "further away")
    glm::mat4 projection;
    projection = glm::perspective(glm::radians(45.0f), static_cast<float>(x_size)/static_cast<float>(y_size), 0.1f, 100.0f);

    // stops funny business with overlapping triangles
    glEnable(GL_DEPTH_TEST);

    // For the mouse movement
    glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_DISABLED);
    glfwSetCursorPosCallback(window, mouse_callback);

    // Setting the uniforms correctly
    int modelLoc = glGetUniformLocation(shaderProgram, "model");
    int viewLoc = glGetUniformLocation(shaderProgram, "view");
    int projectionLoc = glGetUniformLocation(shaderProgram, "projection");
    // For the skybox
    int skyboxViewLoc = glGetUniformLocation(skyboxShaderProgram, "view");
    int skyboxProjectionLoc = glGetUniformLocation(skyboxShaderProgram, "projection");
    int skyboxCameraPosLoc = glGetUniformLocation(skyboxShaderProgram, "uCameraPos");
    int skyboxBlackHolePosLoc = glGetUniformLocation(skyboxShaderProgram, "uBlackHolePos");
    int skyboxBlackHoleRadiusLoc = glGetUniformLocation(skyboxShaderProgram, "uBlackHoleRadius");
    int skyboxLensingStrengthLoc = glGetUniformLocation(skyboxShaderProgram, "uLensingStrength");
    int skyboxLightPosLoc = glGetUniformLocation(skyboxShaderProgram, "uLightPos");
    int skyboxObjectCountLoc = glGetUniformLocation(skyboxShaderProgram, "uObjectCount");
    int skyboxObjectPosRadiusLoc = glGetUniformLocation(skyboxShaderProgram, "uObjectPosRadius[0]");
    int skyboxObjectColorTypeLoc = glGetUniformLocation(skyboxShaderProgram, "uObjectColorType[0]");
    int skyboxTimeLoc = glGetUniformLocation(skyboxShaderProgram, "uTime");
    int skyboxEnableLensingLoc = glGetUniformLocation(skyboxShaderProgram, "uEnableLensing");
    // for the sun
    int sunModelLoc = glGetUniformLocation(sunShaderProgram, "model");
    int sunViewLoc = glGetUniformLocation(sunShaderProgram, "view");
    int sunProjectionLoc = glGetUniformLocation(sunShaderProgram, "projection");
    int sunColorLoc = glGetUniformLocation(sunShaderProgram, "uColor");
    int sunTimeLoc = glGetUniformLocation(sunShaderProgram, "time");
    // for flamm grid
    int lineModelLoc = glGetUniformLocation(lineShaderProgram, "model");
    int lineViewLoc = glGetUniformLocation(lineShaderProgram, "view");
    int lineProjectionLoc = glGetUniformLocation(lineShaderProgram, "projection");
    int lineColorLoc = glGetUniformLocation(lineShaderProgram, "uColor");
    // Sphere(position, velocity, acceleration, radius, color, mass in multiples of the sun, mesh, old_acc not used, is blackhole, is sun)
    /*
    Sphere earth = Sphere{glm::dvec3(1.0, 0.0, 0.0), glm::dvec3(0.0, 2.0*PI, 0.0), glm::dvec3(0.0), 0.05, glm::vec3(0.0f, 0.5f, 0.0f), 3.003e-6, &sphereMesh};
    Sphere sun = Sphere{glm::dvec3(0.0, 0.0, 0.0), glm::dvec3(0.0), glm::dvec3(0.0), 0.5, glm::vec3(1.0f, 0.75f, 0.15f), 1.0, &sphereMesh, glm::dvec3(0.0),false, true};
    sun.velocity = -earth.mass / sun.mass * earth.velocity;
    Sphere blackhole1 = Sphere{glm::dvec3(5.0, 0.0, 0.0),  glm::dvec3(-4.0*PI, 0.0, 4.0*PI), glm::dvec3(0.0), 0.25,
                             glm::vec3(1.0f, 1.0f, 1.0f), 200.0, &sphereMesh, glm::dvec3(0.0), true};
    Sphere blackhole2 = Sphere{glm::dvec3(-5.0, 0.0, 0.0),  glm::dvec3(4.0*PI, 0.0, -4.0*PI), glm::dvec3(0.0), 0.25,
                             glm::vec3(1.0f, 1.0f, 1.0f), 200.0, &sphereMesh, glm::dvec3(0.0), true};
    std::vector<Sphere*> Spheres;
    Spheres.push_back(&earth);
    Spheres.push_back(&sun);
    Spheres.push_back(&blackhole1);
    Spheres.push_back(&blackhole2);
    // UPDATE WHEN ADDING NEW BODIES !!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!
    */

    /**
    struct Sphere {
    glm::dvec3 position; //double
    glm::dvec3 velocity; //double
    glm::dvec3 acceleration; //double
    float radius;
    glm::vec3 color;
    double mass;
    Mesh* mesh;
    glm::dvec3 old_acc = glm::dvec3(0.0, 0.0, 0.0);
    bool black_hole = false;
    bool sun = false;
    glm::dvec3 old_velocity = glm::dvec3(0.0);
    };
    */

    Sphere sun     = Sphere{glm::dvec3(0.0, 0.0, 0.0),                 glm::dvec3(0.0, 0.0, 0.0),                    glm::dvec3(0.0), 0.6f, glm::vec3(1.0f, 0.75f, 0.15f), 1.0,       &sphereMesh, glm::dvec3(0.0), false, true}; //0.35
    //Sphere sun1     = Sphere{glm::dvec3(4.0, 0.0, 0.0),                 glm::dvec3(-0.5, 0.0, 5.05),                    glm::dvec3(0.0), 0.35f, glm::vec3(1.0f, 0.75f, 0.15f), 3.0,       &sphereMesh, glm::dvec3(0.0), false, true};
    Sphere mercury = Sphere{glm::dvec3(0.3130895768, 0.2274728926, 0.0), glm::dvec3(-5.9366722220, 8.1711283142, 0.0), glm::dvec3(0.0), 0.025f, glm::vec3(0.55f, 0.52f, 0.48f), 1.651e-7, &sphereMesh};
    Sphere venus   = Sphere{glm::dvec3(-0.4249687374, 0.5849192869, 0.0), glm::dvec3(-5.9781714244, -4.3433957795, 0.0), glm::dvec3(0.0), 0.040f, glm::vec3(0.90f, 0.65f, 0.35f), 2.447e-6, &sphereMesh};
    Sphere earth   = Sphere{glm::dvec3(-0.8090169944, -0.5877852523, 0.0), glm::dvec3(3.6931636610, -5.0832036923, 0.0), glm::dvec3(0.0), 0.045f, glm::vec3(0.00f, 0.45f, 1.00f), 3.003e-6, &sphereMesh};
    Sphere mars    = Sphere{glm::dvec3(0.8957847245, -1.2329418994, 0.0), glm::dvec3(4.1176082884, 2.9916175352, 0.0), glm::dvec3(0.0), 0.035f, glm::vec3(0.80f, 0.25f, 0.10f), 3.213e-7, &sphereMesh};
    Sphere jupiter = Sphere{glm::dvec3(1.6078154217, 4.9483470543, 0.0), glm::dvec3(-2.6197465733, 0.8512072608, 0.0), glm::dvec3(0.0), 0.160f, glm::vec3(0.85f, 0.65f, 0.45f), 9.545e-4, &sphereMesh};//9.545e-4
    Sphere saturn  = Sphere{glm::dvec3(-9.0702259959, 2.9470950754, 0.0), glm::dvec3(-0.6287186469, -1.9349970292, 0.0), glm::dvec3(0.0), 0.140f, glm::vec3(0.95f, 0.80f, 0.50f), 2.858e-4, &sphereMesh};
    Sphere uranus  = Sphere{glm::dvec3(-5.9303451390, -18.2517256042, 0.0), glm::dvec3(1.3640723041, -0.4432139587, 0.0), glm::dvec3(0.0), 0.100f, glm::vec3(0.55f, 0.85f, 0.90f), 4.366e-5, &sphereMesh};
    Sphere neptune = Sphere{glm::dvec3(28.5982694450, -9.2921410209, 0.0), glm::dvec3(0.3540752075, 1.0897314372, 0.0), glm::dvec3(0.0), 0.100f, glm::vec3(0.20f, 0.35f, 0.90f), 5.151e-5, &sphereMesh};//5.151e-5

    Sphere blackhole1 = Sphere{glm::dvec3(100.0, 0.0, 0.0),  glm::dvec3(80.0, 0.0,0.0), glm::dvec3(0.0), 0.1486,
                            glm::vec3(0.0f, 0.0f, 0.0f), 100000.0, &sphereMesh, glm::dvec3(0.0), false, false}; //m is supposed to be 100k
    
    Sphere huh = Sphere{glm::dvec3(6.0, 0.0, 0.0),  glm::dvec3(0.0, 0.0,0.0), glm::dvec3(0.0), 0.1486,
                            glm::vec3(0.0f, 0.0f, 0.0f), -100000.0, &sphereMesh, glm::dvec3(0.0), false, false}; 

    Sphere blackhole2 = Sphere{glm::dvec3(100.0, 80.0, 0.0),  glm::dvec3(0.0, 0.0, 0.0), glm::dvec3(0.0), 0.1486,
                            glm::vec3(0.0f, 0.0f, 0.0f), 100000.0, &sphereMesh, glm::dvec3(0.0), false, false}; //m is supposed to be 100k
    // for black hole radius scaling in proportion to sun, real sun radius is 0.00465AU so
    // for 100k bh you get 0.0019742/0.00465 = 0.4245 - for the radius, 0.35*0.4245=0.1486

    std::vector<Sphere*> Spheres;

    Spheres.push_back(&sun);

    Spheres.push_back(&mercury);
    
    Spheres.push_back(&venus);
    Spheres.push_back(&earth);
    Spheres.push_back(&mars);
    Spheres.push_back(&jupiter);
    Spheres.push_back(&saturn);
    Spheres.push_back(&uranus);
    Spheres.push_back(&neptune);
    Spheres.push_back(&blackhole1);
    Spheres.push_back(&blackhole2);
    //Spheres.push_back(&huh);


    // Put the system in the center-of-mass frame
    // This stops the whole solar system drifting away

    glm::dvec3 totalMomentum(0.0);

    static int blackhole_count = 0; 
    for (Sphere* s : Spheres)
    {
        double rs = (2.0 * G * s->mass / (C*C)) * (0.6/0.00465047);
        if ((s->radius <= rs) && (s->mass > 0)) {
            if (blackhole_count == 0) {
                std::cout << s->mass << std::endl;
                s->black_hole = true;
                s->sun = false;
                s->color = glm::dvec3(0.0);
                blackhole_count++;
            } else {
                // fragment shader can only handle one blackhole with lensing
                // other bodies that can be a blackhole are rendered as white
                s->black_hole = false;
                s->sun = false;
                s->color = glm::dvec3(1.0,1.0,1.0);
            }
        }
        if (s->mass < 0) {
            s->color = glm::dvec3(1.0, 1.0, 1.0);
            s->black_hole = false;
            s->sun = false;
        }
        if (!(s->sun) && !(s->black_hole)) {
            totalMomentum += s->mass * s->velocity;
        }
    }

    sun.velocity = -totalMomentum / sun.mass;
    while (!glfwWindowShouldClose(window)) {
        glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        
        glUseProgram(shaderProgram);
        int lightPosLoc = glGetUniformLocation(shaderProgram, "lightPos");
        glUniform3fv(lightPosLoc, 1, glm::value_ptr(glm::vec3(sun.position)));
        // For consistent frames across systems
        float currentFrame = glfwGetTime();
        deltaTime = currentFrame - lastFrame;
        lastFrame = currentFrame;

        // specifies colour
        int colorLoc = glGetUniformLocation(shaderProgram, "uColor");
        glUniform3f(colorLoc, 1.0f, 0.0f, 0.0f);

        processInput(window);
        view = glm::lookAt(cameraPos, cameraPos + cameraFront, cameraUp);
        // for rotating the triangle
        //glm::mat4 model = glm::mat4(1.0f);
        //model = glm::rotate(model, (float)glfwGetTime()*glm::radians(20.0f), glm::vec3(1.0f, 1.0f, 1.0f));

        
        glUniformMatrix4fv(modelLoc, 1, GL_FALSE, glm::value_ptr(model));
        glUniformMatrix4fv(viewLoc, 1, GL_FALSE, glm::value_ptr(view));
        glUniformMatrix4fv(projectionLoc, 1, GL_FALSE, glm::value_ptr(projection));

        // triangles, start at vertex, use 3 vertices
        //glDrawArrays(GL_TRIANGLES, 0, 36);
        //drawSphere(const Sphere& sphere, unsigned int shaderProgram, int modelLoc, int colorLoc)
        //earth.position += glm::vec3(0.0f, static_cast<float>(1*deltaTime), 0.0f);
        //earth.position = glm::vec3(cos(currentFrame)*4.0f, 0.0f, sin(currentFrame)*4.0f);


        const size_t N = Spheres.size();

        std::vector<glm::dvec3> x0(N);
        std::vector<glm::dvec3> v0(N);

        std::vector<glm::dvec3> k1_x(N), k1_v(N);
        std::vector<glm::dvec3> k2_x(N), k2_v(N);
        std::vector<glm::dvec3> k3_x(N), k3_v(N);
        std::vector<glm::dvec3> k4_x(N), k4_v(N);

        // RK4 numerical integrator
        for (size_t i = 0; i < N; ++i) {
            x0[i] = Spheres[i]->position;
            v0[i] = Spheres[i]->velocity;
        }

        // Stage 1
        Accelerate(Spheres);

        for (size_t i = 0; i < N; ++i) {
            k1_x[i] = Spheres[i]->velocity;
            k1_v[i] = Spheres[i]->acceleration;
        }

        // Stage 2
        for (size_t i = 0; i < N; ++i) {
            Spheres[i]->position = x0[i] + 0.5 * dt * k1_x[i];
            Spheres[i]->velocity = v0[i] + 0.5 * dt * k1_v[i];
        }

        Accelerate(Spheres);

        for (size_t i = 0; i < N; ++i) {
            k2_x[i] = Spheres[i]->velocity;
            k2_v[i] = Spheres[i]->acceleration;
        }

        // Stage 3
        for (size_t i = 0; i < N; ++i) {
            Spheres[i]->position = x0[i] + 0.5 * dt * k2_x[i];
            Spheres[i]->velocity = v0[i] + 0.5 * dt * k2_v[i];
        }

        Accelerate(Spheres);

        for (size_t i = 0; i < N; ++i) {
            k3_x[i] = Spheres[i]->velocity;
            k3_v[i] = Spheres[i]->acceleration;
        }

        // Stage 4
        for (size_t i = 0; i < N; ++i) {
            Spheres[i]->position = x0[i] + dt * k3_x[i];
            Spheres[i]->velocity = v0[i] + dt * k3_v[i];
        }

        Accelerate(Spheres);

        for (size_t i = 0; i < N; ++i) {
            k4_x[i] = Spheres[i]->velocity;
            k4_v[i] = Spheres[i]->acceleration;
        }

        for (size_t i = 0; i < N; ++i) {
            Spheres[i]->position = x0[i]+(dt / 6.0)*(k1_x[i]+2.0*k2_x[i]+2.0*k3_x[i]+k4_x[i]);
            Spheres[i]->velocity = v0[i]+ (dt / 6.0) *(k1_v[i]+2.0*k2_v[i]+2.0*k3_v[i]+k4_v[i]);
        }

        static bool mouseCaptured = true;

        if (escape == 1 && mouseCaptured) {
            glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_NORMAL);
            mouseCaptured = false;
            firstMouse = true;
        }

        if (escape == 0 && !mouseCaptured) {
            glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_DISABLED);
            mouseCaptured = true;
            firstMouse = true;
        }
        if (display_grid == 1) {
            // for the grid
            std::vector<float> gridVertices = createGravityPotentialGridVertices(
                Spheres,
                15.0,       // size
                200,       // resolution
                0.15,     // depthScale
                0.3,      // softening
                1e-5,      // massThreshold
                100.0        // maxDepth
            );

            gravityGrid.vertexCount = static_cast<unsigned int>(gridVertices.size() / 3);

            glBindBuffer(GL_ARRAY_BUFFER, gravityGrid.VBO);
            glBufferData(GL_ARRAY_BUFFER,gridVertices.size()*sizeof(float),gridVertices.data(),GL_DYNAMIC_DRAW);
            glUseProgram(lineShaderProgram);
            glm::mat4 gridModel = glm::mat4(1.0f);
            glUniformMatrix4fv(lineModelLoc, 1, GL_FALSE, glm::value_ptr(gridModel));
            glUniformMatrix4fv(lineViewLoc, 1, GL_FALSE, glm::value_ptr(view));
            glUniformMatrix4fv(lineProjectionLoc, 1, GL_FALSE, glm::value_ptr(projection));
            glUniform3f(lineColorLoc, 0.2f, 0.6f, 1.0f);
            glBindVertexArray(gravityGrid.VAO);
            glDrawArrays(GL_LINES, 0, gravityGrid.vertexCount);
        }

        Sphere* activeBlackHole = findActiveBlackHole(Spheres);
        bool hasBlackHole = activeBlackHole != nullptr;

        // through curvedray marching to avoid unbent duplicates
        bool wantRasterObjects = !hasBlackHole;
        if (wantRasterObjects) {
            for (Sphere* sphere : Spheres) {
                if (sphere == nullptr) {
                    continue;
                }

                if (sphere->black_hole) {
                    continue;
                }

                if (sphere->sun) {
                    glUseProgram(sunShaderProgram);

                    glUniformMatrix4fv(sunViewLoc, 1, GL_FALSE, glm::value_ptr(view));
                    glUniformMatrix4fv(sunProjectionLoc, 1, GL_FALSE, glm::value_ptr(projection));
                    glUniform1f(sunTimeLoc, currentFrame);

                    drawSphere(*sphere, sunShaderProgram, sunModelLoc, sunColorLoc);
                } else {
                    glUseProgram(shaderProgram);

                    glUniformMatrix4fv(viewLoc, 1, GL_FALSE, glm::value_ptr(view));
                    glUniformMatrix4fv(projectionLoc, 1, GL_FALSE, glm::value_ptr(projection));

                    drawSphere(*sphere, shaderProgram, modelLoc, colorLoc);
                }
            }
        }
        
        // Draw the skybox last. With a black hole, this pass bends background stars
        // and all non-black-hole spheres. Without a black hole, it is just a normal starfield
        glDepthFunc(GL_LEQUAL);
        glUseProgram(skyboxShaderProgram);

        glm::mat4 skyboxView = glm::mat4(glm::mat3(view));
        glUniformMatrix4fv(skyboxViewLoc, 1, GL_FALSE, glm::value_ptr(skyboxView));
        glUniformMatrix4fv(skyboxProjectionLoc, 1, GL_FALSE, glm::value_ptr(projection));

        const int MAX_LENSED_OBJECTS = 16;
        glm::vec4 objectPosRadius[MAX_LENSED_OBJECTS];
        glm::vec4 objectColorType[MAX_LENSED_OBJECTS];
        int objectCount = 0;

        if (hasBlackHole) {
            for (Sphere* sphere : Spheres) {
                if (sphere == nullptr || sphere->black_hole) {
                    continue;
                }

                if (objectCount >= MAX_LENSED_OBJECTS) {
                    break;
                }

                float visualRadius = sphere->radius;
                if (!sphere->sun) {
                    visualRadius *= 1.5f;
                }

                float objectType = sphere->sun ? 1.0f : 0.0f;

                objectPosRadius[objectCount] = glm::vec4(glm::vec3(sphere->position), visualRadius);
                objectColorType[objectCount] = glm::vec4(sphere->color, objectType);
                ++objectCount;
            }
        }

        glUniform3fv(skyboxCameraPosLoc, 1, glm::value_ptr(cameraPos));
        glUniform3fv(skyboxLightPosLoc, 1, glm::value_ptr(glm::vec3(sun.position)));
        glUniform1i(skyboxObjectCountLoc, objectCount);
        glUniform1f(skyboxTimeLoc, currentFrame);
        glUniform1i(skyboxEnableLensingLoc, hasBlackHole ? 1 : 0);

        if (hasBlackHole) {
            glm::vec3 bhPos = glm::vec3(activeBlackHole->position);

            // Visual tuning values. The physically scaled Schwarzschild radius is
            // too small to see clearly at this scene scale
            float visualHorizonRadius = activeBlackHole->radius * 1.0f;
            // Schwarzschild geodesic curvature scale. 1.0 means the shader uses
            // visualHorizonRadius as Rs in U'' + U = 1.5U^2. Higher values are
            // more dramatic but no longer physically scaled to the drawn horizon.
            float lensingStrength = 1.0f;

            glUniform3fv(skyboxBlackHolePosLoc, 1, glm::value_ptr(bhPos));
            glUniform1f(skyboxBlackHoleRadiusLoc, visualHorizonRadius);
            glUniform1f(skyboxLensingStrengthLoc, lensingStrength);

            if (objectCount > 0) {
                glUniform4fv(skyboxObjectPosRadiusLoc, objectCount, glm::value_ptr(objectPosRadius[0]));
                glUniform4fv(skyboxObjectColorTypeLoc, objectCount, glm::value_ptr(objectColorType[0]));
            }
        } else {
            glUniform3f(skyboxBlackHolePosLoc, 0.0f, 0.0f, 0.0f);
            glUniform1f(skyboxBlackHoleRadiusLoc, 0.0f);
            glUniform1f(skyboxLensingStrengthLoc, 0.0f);
        }

        glDepthMask(GL_FALSE);
        glBindVertexArray(skyboxVAO);
        glDrawArrays(GL_TRIANGLES, 0, 36);
        glDepthMask(GL_TRUE);

        glDepthFunc(GL_LESS);

        glfwSwapBuffers(window);
        glfwPollEvents();
    }

    glfwDestroyWindow(window);
    glfwTerminate();
    return 0;
}