#pragma once
// Precompiled for every engine test TU (forced in with /FI, see premake5.lua). Without it each of the
// ~130 test files re-parsed doctest, the STL and the scene/ECS headers, about 80% of the suite's compile time.
// Only add headers that most test files include and that change rarely.
#include "pch.hpp"

#include <doctest/doctest.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <fstream>

#include <glm/glm.hpp>

#include "Core/Application.hpp"
#include "Scene/Entity.hpp"
#include "Scene/Scene.hpp"
#include "Scene/SceneManager.hpp"
#include "Serialization/File.hpp"
#include "Serialization/Json.hpp"
#include "Serialization/Path.hpp"
