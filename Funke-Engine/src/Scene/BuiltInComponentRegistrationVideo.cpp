#include "pch.hpp"
#include "Scene/BuiltInComponentRegistrationShared.hpp"
#include "Components/Graphics/VideoPlayerComponent.hpp"
#include "Video/VideoPlayers.hpp"

#include <algorithm>

namespace Funke::BuiltInComponentRegistrationInternal {
	void RegisterVideo(ComponentRegistry& registry) {
		using Player = VideoPlayerComponent;
		ComponentInfo info{ "Video Player", "Rendering", ComponentCategory::Component };
		info.serializedName = "VideoPlayer";

		PropertyDescriptor video;
		video.Name = "VideoAsset";
		video.DisplayName = "Video";
		video.Type = PropertyType::AssetRef;
		video.Metadata.AssetKindFilter = AssetKind::Video;
		video.Metadata.Tooltip = "Video file to decode during Play mode. Supported formats depend on the platform.";
		video.Get = [](const Entity& e) {
			PropertyValue value;
			value.Type = PropertyType::AssetRef;
			value.UIntValue = e.GetComponent<Player>().VideoAsset;
			return value;
		};
		video.Set = [](Entity& e, const PropertyValue& value) {
			e.GetComponent<Player>().VideoAsset = value.UIntValue;
		};

		auto target = MakeUiEntityRef<Player>("Target", "Target Entity", &Player::Target);
		target.Metadata.Tooltip = "Leave empty to use this entity. Auto prefers Image over Sprite Renderer. Texture Only ignores this field.";
		info.properties = {
			video,
			Properties::Make("PlayOnAwake", "Play On Awake", &Player::PlayOnAwake),
			Properties::Make("Loop", "Loop", &Player::Loop),
			Properties::Make("Volume", "Volume", &Player::Volume, Properties::Meta::Clamp(0.0, 1.0).WithDragSpeed(0.01f)),
			Properties::Make("PlaybackSpeed", "Playback Speed", &Player::PlaybackSpeed,
				Properties::Meta::Clamp(VideoPlayers::MinPlaybackSpeed, VideoPlayers::MaxPlaybackSpeed).WithDragSpeed(0.01f)),
			WithEnumLabels(Properties::Make("RenderTarget", "Render Target", &Player::RenderTarget),
				{ "Auto", "Image", "Sprite Renderer", "Texture Only" }),
			target
		};

		info.serialize = [](Entity e) {
			const auto& player = e.GetComponent<Player>();
			Json::Value v = Json::Value::MakeObject();
			v.AddMember("videoAsset", Json::Value(std::to_string(player.VideoAsset)));
			v.AddMember("playOnAwake", player.PlayOnAwake);
			v.AddMember("loop", player.Loop);
			v.AddMember("volume", player.Volume);
			v.AddMember("playbackSpeed", player.PlaybackSpeed);
			v.AddMember("renderTarget", static_cast<int>(player.RenderTarget));
			v.AddMember("target", UIEntityHandleToJson(e, player.Target));
			return v;
		};
		info.deserialize = [](Entity e, const Json::Value& v) {
			auto& player = e.GetComponent<Player>();
			player = {};
			player.VideoAsset = ReadGuid(v, "videoAsset");
			player.PlayOnAwake = ReadBool(v, "playOnAwake", true);
			player.Loop = ReadBool(v, "loop", false);
			player.Volume = std::clamp(ReadFloat(v, "volume", 1.0f), 0.0f, 1.0f);
			player.PlaybackSpeed = std::clamp(ReadFloat(v, "playbackSpeed", 1.0f), VideoPlayers::MinPlaybackSpeed, VideoPlayers::MaxPlaybackSpeed);
			player.RenderTarget = ReadEnum(v, "renderTarget", VideoRenderTarget::Auto, static_cast<int>(VideoRenderTarget::TextureOnly));
			if (const auto* ref = v.FindMember("target")) UIEntityHandleFromJson(e, *ref, player.Target);
		};
		registry.Register<Player>(info);
	}
}
