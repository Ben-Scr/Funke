#pragma once
// Precompiled for every CLI TU, including the editor sources compiled into funke.exe (forced in with /FI,
// see premake5.lua). Only add headers that most of those files include and that change rarely.
#include "pch.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>

#include "Project/FunkeProject.hpp"
#include "Serialization/Json.hpp"
#include "Serialization/Path.hpp"
#include "Utils/Process.hpp"
