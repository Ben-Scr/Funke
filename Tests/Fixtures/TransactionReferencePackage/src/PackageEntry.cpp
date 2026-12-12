#include "TransactionReference.hpp"

#include "Inspector/PropertyRegistration.hpp"
#include "Packages/PackageApi.hpp"
#include "Packages/PackageRegistration.hpp"
#include "Scene/Entity.hpp"
#include "Serialization/Json.hpp"

#include <cmath>
#include <stdexcept>

namespace Funke::TransactionReference {
	namespace {
		Json::Value Serialize(const BeaconComponent& beacon) {
			auto value = Json::Value::MakeObject();
			value.AddMember("strength", Json::Value(beacon.Strength));
			value.AddMember("channel", Json::Value(beacon.Channel));
			return value;
		}

		void Deserialize(BeaconComponent& beacon, const Json::Value& value) {
			if (Testing::FailRestores > 0) {
				--Testing::FailRestores;
				throw std::runtime_error("injected beacon restore failure");
			}
			const auto* strength = value.FindMember("strength");
			const auto* channel = value.FindMember("channel");
			beacon.Strength = strength ? static_cast<float>(strength->AsDoubleOr(1.0)) : 1.0f;
			beacon.Channel = channel ? channel->AsStringOr("alpha") : "alpha";
			beacon.ChannelHandle = 0;
		}

		// The payload alone cannot recreate the channel, so a snapshot naming a removed one is refused.
		bool Validate(const Json::Value& payload, std::string& error) {
			const auto* strength = payload.FindMember("strength");
			const auto* channel = payload.FindMember("channel");
			if (!payload.IsObject() || !strength || !std::isfinite(strength->AsDoubleOr(NAN)) || !channel || !channel->IsString()) {
				error = "malformed beacon snapshot";
				return false;
			}
			if (!Channels::Exists(channel->AsStringOr())) {
				error = "channel '" + channel->AsStringOr() + "' no longer exists";
				return false;
			}
			return true;
		}

		Json::Value SerializeUncontracted(const UncontractedBeaconComponent& beacon) {
			auto value = Json::Value::MakeObject();
			value.AddMember("strength", Json::Value(beacon.Strength));
			return value;
		}

		void DeserializeUncontracted(UncontractedBeaconComponent& beacon, const Json::Value& value) {
			const auto* strength = value.FindMember("strength");
			beacon.Strength = strength ? static_cast<float>(strength->AsDoubleOr(1.0)) : 1.0f;
		}
	}
}

extern "C" FUNKE_PACKAGE_API int FunkePackage_OnLoad() {
	using namespace Funke;
	using namespace Funke::TransactionReference;
	Package::RegisterSerializableComponent<BeaconComponent>("Reference Beacon", "Transaction Reference", "ReferenceBeacon", nullptr,
		Serialize, Deserialize, ComponentCategory::Component, {
			Properties::Make("Strength", "Strength", &BeaconComponent::Strength),
			Properties::MakeWith<std::string>("Channel", "Channel",
				[](const Entity& entity) { return entity.GetComponent<BeaconComponent>().Channel; },
				[](Entity& entity, const std::string& channel) {
					auto& beacon = entity.GetComponent<BeaconComponent>();
					beacon.Channel = channel;
					beacon.ChannelHandle = Channels::Acquire(channel);
				}) });
	ComponentRestoreContract contract;
	contract.Version = Testing::ContractVersion;
	contract.Validate = Validate;
	contract.OnRestored = [](Entity entity) {
		auto& beacon = entity.GetComponent<BeaconComponent>();
		beacon.ChannelHandle = Channels::Acquire(beacon.Channel);
		++Testing::Restored;
	};
	Package::SetRestoreContract<BeaconComponent>(std::move(contract));

	Package::RegisterSerializableComponent<UncontractedBeaconComponent>("Uncontracted Beacon", "Transaction Reference", "UncontractedBeacon",
		nullptr, SerializeUncontracted, DeserializeUncontracted, ComponentCategory::Component,
		{ Properties::Make("Strength", "Strength", &UncontractedBeaconComponent::Strength) });
	return 0;
}

extern "C" FUNKE_PACKAGE_API void FunkePackage_OnUnload() {}
