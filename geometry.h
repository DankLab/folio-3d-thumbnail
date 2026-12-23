#pragma once
#include <QVector3D>
#include <array>
#include <vector>

using Face = std::array<QVector3D,3>;
using Mesh = std::vector<Face>;
static_assert(sizeof(Face) == 9 * sizeof(float));
static_assert(std::is_trivially_copyable_v<Face>);
constexpr int maxTriangles = 500000;
constexpr int maxFileBytes = 64 * 1024 * 1024;
