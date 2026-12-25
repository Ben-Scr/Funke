#pragma once
#include "Panels.hpp"
#include "Gui/WidgetCanvasData.hpp"
#include "Scene/ComponentRegistry.hpp"
#include "Scene/SceneManager.hpp"
#include "Scene/Scene.hpp"
#include "Scene/Entity.hpp"

namespace Funke::UIEditor::CanvasEdit {
	using namespace WidgetCanvasData;

	struct Target {
		uint64_t SceneId;
		EntityHandle Owner;
		uint64_t Key;
	};

	// Menus and dialogs can outlive their selection. Resolve the original owner and
	// widget again and only replace the field that the user changed.
	template<class F>
	bool Change(ShellHost& host, Target target, F change) {
		auto& context = host.Context();
		auto* scene = context.GetEditedScene();
		if (context.IsPlaying() || !scene || uint64_t(scene->GetSceneId()) != target.SceneId || !scene->IsValid(target.Owner)) return false;
		const auto* info = SceneManager::GetComponentRegistryOrBuiltIn().FindBySerializedName("WidgetCanvas");
		auto entity = scene->GetEntity(target.Owner);
		if (!info || !info->serialize || !info->deserialize || !info->has || !info->has(entity)) return false;
		auto data = info->serialize(entity);
		auto* list = data.FindMember("widgets");
		if (!list || !list->IsArray()) return false;
		auto& rows = list->GetArray();
		size_t index = 0;
		while (index < rows.size() && Number(rows[index], "id") != target.Key) ++index;
		if (target.Key && index == rows.size()) return false;
		if (!change(data, rows, index)) return false;
		std::string error;
		if (info->restoreContract.Validate && !info->restoreContract.Validate(data, error)) {
			host.ShowStatus(error, StatusTone::Warning);
			return false;
		}
		context.RecordStructure("Edit Widget Canvas", { target.Owner }, [&] {
			info->deserialize(entity, data);
			if (info->restoreContract.OnRestored) info->restoreContract.OnRestored(entity);
			scene->MarkUIDirty();
			return std::vector<EntityHandle>{ target.Owner };
		});
		host.Invalidate();
		return true;
	}

	inline void EditText(ShellHost& host, Target target) {
		if (!target.Key) return;
		Change(host, target, [&](Value&, auto& rows, size_t i) {
			const auto& row = rows[i];
			const auto* text = row.FindMember("text");
			const int kind = int(Number(row, "kind"));
			const auto label = HasChoices(kind) ? "Options (one per line)" : kind == k_Path ? "Path data (SVG)" : "Label";
			host.AskText("Edit " + Title(row), label, text ? text->AsStringOr() : std::string{},
				[&host, target](const std::string& value) {
					Change(host, target, [&](Value&, auto& items, size_t index) {
						auto& item = items[index];
						item.AddMember("text", Value(value));
						if (HasChoices(int(Number(item, "kind")))) {
							const auto last = std::count(value.begin(), value.end(), '\\n');
							if (auto* selected = item.FindMember("Value"); selected && selected->AsDoubleOr(0) > last)
								*selected = Value(double(last));
						}
						return true;
					});
				}, true);
			return false;
		});
	}
}
