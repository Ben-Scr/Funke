#pragma once

#include "Editor/FunkePackageInstaller.hpp"

#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace Funke {

	// Keep disk order for display and first-match lookups. Module resolution uses project overrides.
	class PackageManifestIndex {
	public:
		void Reset(std::vector<FunkePackageManifest> manifests) {
			m_Manifests = std::move(manifests);
			m_ByName.clear();
			for (size_t i = 0; i < m_Manifests.size(); ++i) m_ByName.emplace(m_Manifests[i].Name, i);
			m_Requirements = CollectPackageModules(FunkePackageInstaller::ToPackageManifests(m_Manifests));
			m_Installed.clear();
			m_DependentNames.clear();
		}

		const std::vector<FunkePackageManifest>& All() const { return m_Manifests; }

		const FunkePackageManifest* Find(const std::string& name) const {
			const auto it = m_ByName.find(name);
			return it == m_ByName.end() ? nullptr : &m_Manifests[it->second];
		}

		const std::vector<std::string>& RequiredModules(const std::string& name) const {
			static const std::vector<std::string> empty;
			const auto it = m_Requirements.find(name);
			return it == m_Requirements.end() ? empty : it->second;
		}

		// The project selection can change independently of the files on disk.
		void UpdateInstalled(const std::vector<std::string>& installed) {
			if (installed == m_Installed) return;
			m_Installed = installed;
			m_DependentNames.clear();
			for (const std::string& package : installed) {
				for (const std::string& module : RequiredModules(package)) {
					auto& names = m_DependentNames[module];
					if (!names.empty()) names += ", ";
					names += package;
				}
			}
		}

		const std::string& DependentNames(const std::string& module) const {
			static const std::string empty;
			const auto it = m_DependentNames.find(module);
			return it == m_DependentNames.end() ? empty : it->second;
		}

	private:
		std::vector<FunkePackageManifest> m_Manifests;
		std::unordered_map<std::string, size_t> m_ByName;
		std::unordered_map<std::string, std::vector<std::string>> m_Requirements;
		std::vector<std::string> m_Installed;
		std::unordered_map<std::string, std::string> m_DependentNames;
	};

}
