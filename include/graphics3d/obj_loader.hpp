#pragma once

#include "graphics3d/mesh3d.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace graphics3d {

struct ObjLoadLimits {
    std::size_t maxPositions = 200000;
    std::size_t maxNormals = 200000;
    std::size_t maxTriangles = 400000;
};

namespace obj_detail {

struct FaceCorner {
    int position = -1;
    int normal = -1;
};

[[noreturn]] inline void fail(std::size_t line, const std::string& message) {
    throw std::invalid_argument("OBJ 第 " + std::to_string(line) + " 行：" + message);
}

inline int parseIndex(const std::string& token, std::size_t count, std::size_t line) {
    if (token.empty()) fail(line, "索引为空");
    std::size_t used = 0;
    long long raw = 0;
    try {
        raw = std::stoll(token, &used);
    } catch (const std::exception&) {
        fail(line, "索引不是整数：" + token);
    }
    if (used != token.size()) fail(line, "索引格式错误：" + token);
    if (raw == 0) fail(line, "OBJ 索引不能为 0");
    const long long resolved = raw > 0 ? raw - 1 : static_cast<long long>(count) + raw;
    if (resolved < 0 || resolved >= static_cast<long long>(count))
        fail(line, "索引超出当前数据范围：" + token);
    return static_cast<int>(resolved);
}

inline bool finitePosition(const Vec3& value) {
    return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z)
        && std::abs(value.x) <= 1000000 && std::abs(value.y) <= 1000000
        && std::abs(value.z) <= 1000000;
}

} // namespace obj_detail

// Minimal OBJ reader: v / vn / f only. vt, mtllib and usemtl are ignored.
// Faces may be polygons and are triangulated as a fan; negative indices are
// relative to the data read so far. Missing or zero normals are generated from
// area-weighted face normals (the Lab 5 challenge task).
inline Mesh loadObj(std::istream& input, const ObjLoadLimits& limits = {}) {
    std::vector<Vec3> positions;
    std::vector<Vec3> normals;
    std::vector<std::array<obj_detail::FaceCorner, 3>> faces;
    std::string line;
    std::size_t lineNumber = 0;

    while (std::getline(input, line)) {
        ++lineNumber;
        const auto comment = line.find('#');
        if (comment != std::string::npos) line.erase(comment);
        std::istringstream stream(line);
        std::string tag;
        if (!(stream >> tag)) continue;

        if (tag == "v") {
            Vec3 point;
            if (!(stream >> point.x >> point.y >> point.z)) obj_detail::fail(lineNumber, "v 需要三个坐标");
            if (!obj_detail::finitePosition(point)) obj_detail::fail(lineNumber, "顶点坐标必须是有限数");
            positions.push_back(point);
            if (positions.size() > limits.maxPositions) obj_detail::fail(lineNumber, "顶点数量超过限制");
        } else if (tag == "vn") {
            Vec3 normal;
            if (!(stream >> normal.x >> normal.y >> normal.z)) obj_detail::fail(lineNumber, "vn 需要三个分量");
            if (!std::isfinite(normal.x) || !std::isfinite(normal.y) || !std::isfinite(normal.z))
                obj_detail::fail(lineNumber, "法线必须是有限数");
            normals.push_back(normal);
            if (normals.size() > limits.maxNormals) obj_detail::fail(lineNumber, "法线数量超过限制");
        } else if (tag == "f") {
            std::vector<obj_detail::FaceCorner> corners;
            std::string token;
            while (stream >> token) {
                const auto firstSlash = token.find('/');
                const std::string positionToken = token.substr(0, firstSlash);
                std::string normalToken;
                if (firstSlash != std::string::npos) {
                    const auto secondSlash = token.find('/', firstSlash + 1);
                    if (secondSlash != std::string::npos) normalToken = token.substr(secondSlash + 1);
                }
                obj_detail::FaceCorner corner;
                corner.position = obj_detail::parseIndex(positionToken, positions.size(), lineNumber);
                corner.normal = normalToken.empty()
                    ? -1 : obj_detail::parseIndex(normalToken, normals.size(), lineNumber);
                corners.push_back(corner);
                if (corners.size() > 128) obj_detail::fail(lineNumber, "单个面最多 128 个顶点");
            }
            if (corners.size() < 3) obj_detail::fail(lineNumber, "面至少需要 3 个顶点");
            for (std::size_t i = 1; i + 1 < corners.size(); ++i) {
                faces.push_back({corners[0], corners[i], corners[i + 1]});
                if (faces.size() > limits.maxTriangles) obj_detail::fail(lineNumber, "三角形数量超过限制");
            }
        }
    }

    if (positions.empty()) throw std::invalid_argument("OBJ 中没有顶点 v");
    if (faces.empty()) throw std::invalid_argument("OBJ 中没有三角面 f");

    bool missingNormals = false;
    for (const auto& face : faces)
        for (const auto& corner : face)
            if (corner.normal < 0) missingNormals = true;

    std::vector<Vec3> generated(positions.size());
    if (missingNormals) {
        for (const auto& face : faces) {
            const Vec3& p0 = positions[static_cast<std::size_t>(face[0].position)];
            const Vec3& p1 = positions[static_cast<std::size_t>(face[1].position)];
            const Vec3& p2 = positions[static_cast<std::size_t>(face[2].position)];
            const Vec3 normal = cross(p1 - p0, p2 - p0);
            if (!(length(normal) > 1e-18)) continue;
            generated[static_cast<std::size_t>(face[0].position)] += normal;
            generated[static_cast<std::size_t>(face[1].position)] += normal;
            generated[static_cast<std::size_t>(face[2].position)] += normal;
        }
        for (auto& normal : generated) {
            normal = normalize(normal);
            if (length(normal) < 0.5) normal = {0, 0, 1};
        }
    }

    Mesh mesh;
    mesh.normalsProvided = !missingNormals;
    std::map<std::pair<int, int>, std::uint32_t> lookup;
    const auto vertexFor = [&](const obj_detail::FaceCorner& corner) {
        const std::pair<int, int> key{corner.position, corner.normal};
        const auto found = lookup.find(key);
        if (found != lookup.end()) return found->second;
        Vec3 normal{0, 0, 1};
        if (corner.normal >= 0) {
            normal = normalize(normals[static_cast<std::size_t>(corner.normal)]);
            if (length(normal) < 0.5) normal = generated[static_cast<std::size_t>(corner.position)];
        } else {
            normal = generated[static_cast<std::size_t>(corner.position)];
        }
        if (length(normal) < 0.5) normal = {0, 0, 1};
        const auto index = static_cast<std::uint32_t>(mesh.vertices.size());
        mesh.vertices.push_back({positions[static_cast<std::size_t>(corner.position)], normal});
        lookup.emplace(key, index);
        return index;
    };

    for (const auto& face : faces) {
        const auto a = vertexFor(face[0]);
        const auto b = vertexFor(face[1]);
        const auto c = vertexFor(face[2]);
        if (a != b && b != c && a != c) mesh.triangles.push_back({a, b, c});
    }
    if (mesh.triangles.empty()) throw std::invalid_argument("OBJ 中没有有效三角形");
    mesh.updateBounds();
    return mesh;
}

inline Mesh loadObjFile(const std::string& path, const ObjLoadLimits& limits = {}) {
    std::ifstream file(std::filesystem::u8path(path), std::ios::binary);
    if (!file) throw std::runtime_error("无法打开 OBJ 模型文件：" + path);
    try {
        return loadObj(file, limits);
    } catch (const std::exception& error) {
        throw std::runtime_error(path + "：" + error.what());
    }
}

} // namespace graphics3d
