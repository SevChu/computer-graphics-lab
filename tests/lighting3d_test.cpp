#include "graphics3d/camera3d.hpp"
#include "graphics3d/lighting3d.hpp"
#include "graphics3d/obj_loader.hpp"
#include "graphics3d/render3d.hpp"

#include <cmath>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>

using namespace graphics3d;

namespace {

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
bool near(double a, double b, double epsilon = 1e-9) { return std::abs(a - b) <= epsilon; }
template <class F> void rejects(F action) {
    bool failed = false;
    try { action(); } catch (const std::exception&) { failed = true; }
    require(failed, "invalid input was accepted");
}
std::uint32_t pixelAt(const graphics::Canvas& canvas, int x, int y) {
    return canvas.pixels()[static_cast<std::size_t>(y) * canvas.width() + x];
}
Mesh triangleMesh(Vec3 a, Vec3 b, Vec3 c, Vec3 normal) {
    Mesh mesh;
    mesh.vertices = {{a, normal}, {b, normal}, {c, normal}};
    mesh.triangles = {{0, 1, 2}};
    mesh.updateBounds();
    return mesh;
}

} // namespace

int main() {
    try {
        // Matrices and camera.
        const Mat4 identity = Mat4::identity();
        const Vec4 transformed = identity * Vec4{1, 2, 3, 1};
        require(near(transformed.x, 1) && near(transformed.y, 2) && near(transformed.z, 3)
            && near(transformed.w, 1), "identity matrix");
        const Mat4 moved = Mat4::translation({2, 3, 4}) * Mat4::scaling({2, 2, 2});
        const Vec4 point = moved * Vec4{1, 1, 1, 1};
        require(near(point.x, 4) && near(point.y, 5) && near(point.z, 6), "matrix composition");

        OrbitCamera camera;
        camera.yaw = 0;
        camera.pitch = 0;
        camera.distance = 3;
        const Vec3 eye = camera.eye();
        require(near(eye.x, 0) && near(eye.y, 0) && near(eye.z, 3), "orbit camera eye");
        const Vec4 center = camera.projection(1.0) * camera.view() * Vec4{0, 0, 0, 1};
        require(center.w > 0 && near(center.x / center.w, 0) && near(center.y / center.w, 0),
                "camera looks at target");
        camera.orbit(1000, 1000);
        require(camera.pitch <= 1.45 && camera.pitch >= -1.45, "pitch clamp");
        camera.zoom(100);
        require(camera.distance >= 0.15, "zoom clamp");
        camera.pitch = 0;
        camera.yaw = 0;
        camera.distance = 3;

        // OBJ: quads, vn, negative indices and automatic normals.
        const std::string cube =
            "v -1 -1 1\nv 1 -1 1\nv 1 1 1\nv -1 1 1\n"
            "v -1 -1 -1\nv 1 -1 -1\nv 1 1 -1\nv -1 1 -1\n"
            "vn 0 0 1\nvn 0 0 -1\nvn 1 0 0\nvn -1 0 0\nvn 0 1 0\nvn 0 -1 0\n"
            "f 1//1 2//1 3//1 4//1\n"
            "f 5//2 8//2 7//2 6//2\n"
            "f 2//3 6//3 7//3 3//3\n"
            "f 1//4 4//4 8//4 5//4\n"
            "f 4//5 3//5 7//5 8//5\n"
            "f 1//6 5//6 6//6 2//6\n";
        std::istringstream cubeInput(cube);
        const Mesh parsedCube = loadObj(cubeInput);
        require(parsedCube.vertices.size() == 24, "cube must duplicate corners by normal");
        require(parsedCube.triangles.size() == 12, "cube must have 12 triangles");
        require(parsedCube.normalsProvided, "cube normals are provided");
        for (const auto& vertex : parsedCube.vertices)
            require(near(length(vertex.normal), 1.0), "cube normals normalized");

        std::istringstream negative(
            "v 0 0 0\nv 1 0 0\nv 0 1 0\nf -3 -2 -1\n");
        const Mesh negativeMesh = loadObj(negative);
        require(negativeMesh.triangles.size() == 1, "negative indices");
        require(!negativeMesh.normalsProvided, "missing normals detected");
        for (const auto& vertex : negativeMesh.vertices)
            require(near(length(vertex.normal), 1.0), "generated normals normalized");
        require(negativeMesh.vertices[0].normal.z > 0.9, "generated triangle normal points +z");

        rejects([] {
            std::istringstream input("v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 9\n");
            (void)loadObj(input);
        });
        rejects([] {
            std::istringstream input("v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2\n");
            (void)loadObj(input);
        });
        rejects([] {
            std::istringstream input("f 1 2 3\n");
            (void)loadObj(input);
        });

        // Lambert and Phong.
        Material white;
        white.color = {255, 255, 255};
        white.ambient = 0;
        white.diffuse = 0.5;
        white.specular = 0.5;
        white.shininess = 32;
        DirectionalLight light;
        light.towardLight = {0, 0, 1};
        light.color = {255, 255, 255};
        light.intensity = 1;
        const Vec3 eye3{0, 0, 3};
        const Vec3 origin{0, 0, 0};
        const auto lambert = shadePixel({0, 0, 1}, origin, eye3, white, light, ShadingModel::Lambert);
        const auto phong = shadePixel({0, 0, 1}, origin, eye3, white, light, ShadingModel::Phong);
        require(lambert.red == 128 || lambert.red == 127, "Lambert diffuse value");
        require(phong.red == 255, "Phong adds specular");
        const auto ambientOnly = shadePixel({1, 0, 0}, origin, eye3, white, light, ShadingModel::Phong);
        require(ambientOnly.red == 0, "perpendicular surface receives no diffuse");

        // Rasterization, background and depth ordering.
        graphics::Canvas canvas(64, 64);
        RenderOptions options;
        options.shading = ShadingModel::Phong;
        options.backfaceCull = true;
        options.background = {10, 20, 30};
        const Mesh front = triangleMesh({-1, -1, 0}, {1, -1, 0}, {0, 1, 0}, {0, 0, 1});
        const auto stats = renderMesh(front, camera, white, light, canvas, options);
        require(stats.pixels > 100 && stats.culled == 0, "front triangle rasterized");
        require(pixelAt(canvas, 32, 32) != 0x0A141E, "center pixel covered");
        require(pixelAt(canvas, 0, 0) == 0x0A141E, "background outside triangle");

        graphics::Canvas depthCanvas(64, 64);
        Mesh layered = front;
        MeshVertex far0{{-1, -1, -0.5}, {0, 0, -1}};
        MeshVertex far1{{1, -1, -0.5}, {0, 0, -1}};
        MeshVertex far2{{0, 1, -0.5}, {0, 0, -1}};
        layered.vertices.push_back(far0);
        layered.vertices.push_back(far1);
        layered.vertices.push_back(far2);
        layered.triangles.push_back({3, 4, 5});
        layered.updateBounds();
        options.backfaceCull = false;
        (void)renderMesh(layered, camera, white, light, depthCanvas, options);
        require(pixelAt(depthCanvas, 32, 32) != 0x0A141E, "layered triangle visible");
        require(pixelAt(depthCanvas, 32, 32) == pixelAt(canvas, 32, 32),
                "near triangle wins depth test");

        // A triangle crossing the near plane must not corrupt the buffer.
        graphics::Canvas clipCanvas(64, 64);
        const Mesh crossing = triangleMesh({-1, -1, 0}, {1, -1, 0}, {0, 1, 5}, {0, 0, 1});
        const auto clipStats = renderMesh(crossing, camera, white, light, clipCanvas, options);
        require(clipStats.rasterized >= 1, "near plane clipping retains geometry");
        require(clipStats.pixels > 0, "clipped triangle writes pixels");

        // Determinism.
        graphics::Canvas again(64, 64);
        (void)renderMesh(front, camera, white, light, again, options);
        require(again.pixels() == canvas.pixels(), "render is deterministic");

        std::cout << "Lighting 3D tests passed: math, OBJ, generated normals, Lambert/Phong, "
                     "depth buffer and near clipping.\n";
    } catch (const std::exception& error) {
        std::cerr << "Lighting 3D test failed: " << error.what() << '\n';
        return 1;
    }
    return 0;
}
