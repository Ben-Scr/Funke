#pragma once

#include <initializer_list>
#include <memory>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>

namespace Funke {

	// Most runtime attachments have no authored fields. Allocate each table on its first write.
	class PendingScriptValues {
		using Map = std::unordered_map<std::string, std::string>;
		std::unique_ptr<Map> m_Values;

		Map& Writable() {
			if (!m_Values) m_Values = std::make_unique<Map>();
			return *m_Values;
		}

	public:
		using iterator = Map::iterator;
		using const_iterator = Map::const_iterator;

		PendingScriptValues() = default;
		PendingScriptValues(std::initializer_list<Map::value_type> values) {
			if (values.size()) m_Values = std::make_unique<Map>(values);
		}
		PendingScriptValues(const PendingScriptValues& other) {
			if (!other.empty()) m_Values = std::make_unique<Map>(*other.m_Values);
		}
		PendingScriptValues(PendingScriptValues&&) noexcept = default;
		PendingScriptValues& operator=(PendingScriptValues other) noexcept {
			m_Values.swap(other.m_Values);
			return *this;
		}

		bool empty() const { return !m_Values || m_Values->empty(); }
		size_t size() const { return m_Values ? m_Values->size() : 0; }
		bool contains(const std::string& key) const { return m_Values && m_Values->contains(key); }
		size_t count(const std::string& key) const { return contains(key) ? 1 : 0; }

		// Value-initialized forward iterators form an empty range without a shared table.
		iterator begin() { return m_Values ? m_Values->begin() : iterator{}; }
		iterator end() { return m_Values ? m_Values->end() : iterator{}; }
		const_iterator begin() const { return m_Values ? m_Values->cbegin() : const_iterator{}; }
		const_iterator end() const { return m_Values ? m_Values->cend() : const_iterator{}; }
		iterator find(const std::string& key) { return m_Values ? m_Values->find(key) : iterator{}; }
		const_iterator find(const std::string& key) const { return m_Values ? m_Values->find(key) : const_iterator{}; }

		const std::string& at(const std::string& key) const {
			if (!m_Values) throw std::out_of_range("Unknown pending script field");
			return m_Values->at(key);
		}
		std::string& at(const std::string& key) {
			return const_cast<std::string&>(std::as_const(*this).at(key));
		}
		std::string& operator[](const std::string& key) { return Writable()[key]; }
		std::string& operator[](std::string&& key) { return Writable()[std::move(key)]; }
		auto try_emplace(const std::string& key, const std::string& value) { return Writable().try_emplace(key, value); }
		auto extract(const std::string& key) { return m_Values ? m_Values->extract(key) : Map::node_type{}; }
		auto insert(Map::node_type&& node) { return Writable().insert(std::move(node)); }
		size_t erase(const std::string& key) { return m_Values ? m_Values->erase(key) : 0; }
		iterator erase(const_iterator position) { return m_Values->erase(position); }
		void clear() { m_Values.reset(); }

		bool operator==(const PendingScriptValues& other) const {
			if (!m_Values || !other.m_Values) return empty() && other.empty();
			return *m_Values == *other.m_Values;
		}
	};

}
