#pragma once
#include "Assets/AssetKind.hpp"

namespace Funke::UIEditor {
	inline const char* AssetTypeLabel(AssetKind kind) {
		switch (kind) {
		case AssetKind::Mesh: return "Mesh";
		case AssetKind::Material: return "Material";
		case AssetKind::Texture: return "Texture";
		case AssetKind::Audio: return "Audio";
		case AssetKind::Video: return "Video";
		case AssetKind::Font: return "Font";
		case AssetKind::Scene: return "Scene";
		case AssetKind::Prefab: return "Prefab";
		case AssetKind::AnimationClip: return "Animation Clip";
		case AssetKind::AnimatorController: return "Animator Controller";
		case AssetKind::DataAsset: return "Data Asset";
		case AssetKind::Shader: return "Shader";
		case AssetKind::Script: return "Script";
		default: return "Asset";
		}
	}
}
