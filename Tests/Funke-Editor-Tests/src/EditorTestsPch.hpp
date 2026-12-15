#pragma once
// Precompiled for every editor test TU and the editor sources compiled into this suite (forced in with /FI,
// see premake5.lua). Only add headers that most of those files include and that change rarely.
#include "pch.hpp"

#include <doctest/doctest.h>

#include <algorithm>
#include <chrono>
#include <fstream>

#include <glm/glm.hpp>

#include "Core/Application.hpp"
#include "Scene/Entity.hpp"
#include "Scene/Scene.hpp"
#include "Scene/SceneManager.hpp"
#include "Serialization/File.hpp"
#include "Serialization/Path.hpp"
