#pragma once

#include "Animation/AnimationClip.hpp"
#include "Assets/AssetWriteGuard.hpp"
#include "Animation/AnimatorController.hpp"
#include "Assets/AssetRegistry.hpp"
#include "Gui/AssetSaveDialog.hpp"
#include "Serialization/Path.hpp"
#include "Undo/EditCommand.hpp"

#include <algorithm>
#include <filesystem>
#include <type_traits>

namespace Funke {

	// The panel selection can change between the start of a drag and its final event.
	template<typename Asset, typename Library>
	class AnimationAssetEdit final : public EditCommand {
	public:
		AnimationAssetEdit(uint64_t guid, const Asset& before, std::string label)
			: m_Guid(guid), m_Before(before), m_Label(std::move(label)) {}

		void Preview(const Asset& value) const { Library::Set(m_Guid, value); }

		bool Commit(Asset& value) {
			if (m_Before == value) {
				Preview(value);
				return false;
			}
			if (!Library::Save(m_Guid, value)) {
				value = m_Before;
				Preview(value);
				throw std::runtime_error("Could not save " + AssetRegistry::ResolvePath(m_Guid));
			}
			m_After = value;
			return true;
		}

		void Undo(Scene&) override { if (!Library::Save(m_Guid, m_Before)) throw std::runtime_error("Could not save " + m_Label); }
		void Redo(Scene&) override { if (!Library::Save(m_Guid, m_After)) throw std::runtime_error("Could not save " + m_Label); }
		const char* Name() const override { return std::is_same_v<Asset, AnimationClip> ? "Animation Clip" : "Animator Controller"; }
		bool ChangesScene() const override { return false; }
		std::string Label() const override { return m_Label; }

	private:
		const uint64_t m_Guid;
		Asset m_Before, m_After;
		std::string m_Label;
	};

	using ClipEditCommand = AnimationAssetEdit<AnimationClip, AnimationClipLibrary>;
	using ControllerEditCommand = AnimationAssetEdit<AnimatorController, AnimatorControllerLibrary>;

	struct CreatedAnimationClip {
		uint64_t Clip;
		uint64_t Controller;
	};

	// Prepare both files before changing the scene. The controller on disk can differ from the cached preview.
	inline CreatedAnimationClip CreateAnimationClip(const std::filesystem::path& file, const std::string& rootName,
		uint64_t previousClip, uint64_t controllerGuid) {
		AnimatorController controller;
		if (controllerGuid) {
			const auto path = AssetRegistry::ResolvePath(controllerGuid);
			if (path.empty() || !AnimatorControllerLibrary::LoadFromFile(path, controller))
				throw std::runtime_error("Could not read animator controller " + (path.empty() ? std::to_string(controllerGuid) : path));
		}

		const auto clipPath = Path::ToUtf8(file);
		AssetWriteGuard clipFile(clipPath);
		if (!clipFile.Ready() || !AnimationClipLibrary::SaveToFile(clipPath, AnimationClip{})) throw std::runtime_error("Could not write " + clipPath);
		clipFile.Written();
		const uint64_t guid = AssetRegistry::ImportAssetPathIncremental(clipPath);
		if (!guid) throw std::runtime_error("Could not import " + clipPath);
		AnimationClipLibrary::Invalidate(guid);

		auto addState = [&](uint64_t clip) {
			const auto path = AssetRegistry::ResolvePath(clip);
			const std::string name = path.empty() ? "Missing clip" : Path::ToUtf8(Path::FromUtf8(path).stem());
			AnimatorState state;
			state.Name = name;
			for (int i = 1; controller.FindState(state.Name) >= 0; ++i) state.Name = name + " " + std::to_string(i);
			state.Clip = clip;
			state.Position = { float(controller.States.size()) * 220.f, 0.f };
			controller.States.push_back(std::move(state));
		};
		if (controllerGuid) {
			if (std::none_of(controller.States.begin(), controller.States.end(), [guid](const AnimatorState& state) { return state.Clip == guid; })) {
				addState(guid);
				if (!AnimatorControllerLibrary::Save(controllerGuid, controller))
					throw std::runtime_error("Could not save " + AssetRegistry::ResolvePath(controllerGuid));
			}
		} else if (previousClip && previousClip != guid) {
			addState(previousClip);
			addState(guid);
			const auto controllerFile = AssetSaveDialog::UniquePath(file.parent_path(),
				rootName.empty() ? "New Controller" : rootName, k_AnimatorControllerExtension);
			const auto path = Path::ToUtf8(controllerFile);
			AssetWriteGuard controllerWrite(path);
			if (!controllerWrite.Ready() || !AnimatorControllerLibrary::SaveToFile(path, controller)) throw std::runtime_error("Could not write " + path);
			controllerWrite.Written();
			controllerGuid = AssetRegistry::ImportAssetPathIncremental(path);
			if (!controllerGuid) throw std::runtime_error("Could not import " + path);
			AnimatorControllerLibrary::Invalidate(controllerGuid);
			controllerWrite.Commit();
		}
		clipFile.Commit();
		return { guid, controllerGuid };
	}
}
