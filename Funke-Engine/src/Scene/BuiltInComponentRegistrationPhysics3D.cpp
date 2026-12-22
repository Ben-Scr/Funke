#include "pch.hpp"
#include "Scene/BuiltInComponentRegistration.hpp"
#include "Scene/BuiltInComponentRegistrationShared.hpp"

#include "Components/Physics3D/CharacterController3DComponent.hpp"
#include "Components/Physics3D/Collider3DComponents.hpp"
#include "Components/Physics3D/Joint3DComponents.hpp"
#include "Components/Physics3D/Rigidbody3DComponent.hpp"
#include "Assets/AssetKind.hpp"

// Jolt 3D physics: Rigidbody 3D, the four 3D colliders, the Character Controller 3D and the three 3D joints. Registered after Register3D so no
// older typeIdU32 shifts (see BuiltInComponentRegistration.cpp).
namespace Funke::BuiltInComponentRegistrationInternal {
	namespace {
		constexpr const char* k_Category = "Physics 3D";

		Json::Value Vec3ToJson(const Vec3& value) {
			Json::Value v = Json::Value::MakeObject();
			v.AddMember("x", Json::Value(value.x));
			v.AddMember("y", Json::Value(value.y));
			v.AddMember("z", Json::Value(value.z));
			return v;
		}

		Vec3 ReadVec3(const Json::Value& v, const char* key, const Vec3& fallback) {
			const Json::Value* m = v.FindMember(key);
			if (!m || !m->IsObject()) return fallback;
			return { ReadFloat(*m, "x", fallback.x), ReadFloat(*m, "y", fallback.y), ReadFloat(*m, "z", fallback.z) };
		}

		PropertyDescriptor MakeColliderCustomMeshRef() {
			PropertyDescriptor desc;
			desc.Name = "CustomMesh";
			desc.DisplayName = "Custom Mesh";
			desc.Type = PropertyType::AssetRef;
			desc.Metadata.AssetKindFilter = AssetKind::Mesh;
			desc.Metadata.Tooltip = "Use a mesh asset (.obj, .fbx, .gltf, .glb) for collision.";
			desc.Metadata.EnabledIfFn = [](const Entity& e) { return !e.GetComponent<MeshCollider3DComponent>().UseMeshRenderer; };
			desc.Get = [](const Entity& e) -> PropertyValue {
				PropertyValue v;
				v.Type = PropertyType::AssetRef;
				v.UIntValue = e.GetComponent<MeshCollider3DComponent>().CustomMesh;
				return v;
			};
			desc.Set = [](Entity& e, const PropertyValue& v) { e.GetComponent<MeshCollider3DComponent>().CustomMesh = v.UIntValue; };
			return desc;
		}

		const PropertyMetadata k_Positive = Properties::Meta::Clamp(0.0, 1000000.0, 0.01f);

		template <typename T>
		void AddColliderBaseProperties(std::vector<PropertyDescriptor>& properties) {
			properties.push_back(Properties::Make("Center", "Center", static_cast<Vec3 T::*>(&T::Center), Properties::Meta::DragSpeed(0.01f)));
			properties.push_back(Properties::Make("IsTrigger", "Is Trigger", static_cast<bool T::*>(&T::IsTrigger),
				Properties::Meta::Tooltip("Reports OnTriggerEnter3D/Stay/Exit overlaps instead of colliding. A body is a trigger only when all of its colliders are.")));
			properties.push_back(Properties::Make("Friction", "Friction", static_cast<float T::*>(&T::Friction), Properties::Meta::Clamp(0.0, 10.0, 0.01f)));
			properties.push_back(Properties::Make("Bounciness", "Bounciness", static_cast<float T::*>(&T::Bounciness), Properties::Meta::Clamp(0.0, 1.0, 0.01f)));
		}

		void WriteColliderBase(const Collider3DBase& c, Json::Value& v) {
			v.AddMember("center", Vec3ToJson(c.Center));
			v.AddMember("isTrigger", Json::Value(c.IsTrigger));
			v.AddMember("friction", Json::Value(c.Friction));
			v.AddMember("bounciness", Json::Value(c.Bounciness));
		}

		void ReadColliderBase(const Json::Value& v, Collider3DBase& c) {
			const Collider3DBase d{};
			c.Center = ReadVec3(v, "center", d.Center);
			c.IsTrigger = ReadBool(v, "isTrigger", d.IsTrigger);
			c.Friction = ReadFloat(v, "friction", d.Friction);
			c.Bounciness = ReadFloat(v, "bounciness", d.Bounciness);
		}

		constexpr float k_RadToDeg = 57.29577951308232f;
		constexpr float k_DegToRad = 0.017453292519943295f;

		// Stored in radians, edited in degrees.
		template <typename T>
		PropertyDescriptor JointAngle(const std::string& name, const std::string& displayName, float T::* member, PropertyMetadata meta) {
			return Properties::MakeWith<float>(name, displayName,
				[member](const Entity& e) { return e.GetComponent<T>().*member * k_RadToDeg; },
				[member](Entity& e, float degrees) { e.GetComponent<T>().*member = degrees * k_DegToRad; },
				std::move(meta));
		}

		template <typename T>
		std::vector<PropertyDescriptor> JointBaseProperties() {
			return {
				MakeUiEntityRef<T>("ConnectedBody", "Connected Body", static_cast<EntityHandle T::*>(&Joint3DBase::ConnectedBody)),
				Properties::Make("Anchor", "Anchor", static_cast<Vec3 T::*>(&Joint3DBase::Anchor),
					Properties::Meta::DragSpeed(0.01f).WithTooltip("Joint point in this entity's local frame, in meters (rotated with the entity, not scaled).")),
				Properties::Make("AutoConfigureConnectedAnchor", "Auto Connected Anchor", static_cast<bool T::*>(&Joint3DBase::AutoConfigureConnectedAnchor),
					Properties::Meta::Tooltip("Pins the connected anchor where Anchor is when the joint is built.")),
				Properties::Make("ConnectedAnchor", "Connected Anchor", static_cast<Vec3 T::*>(&Joint3DBase::ConnectedAnchor),
					Properties::Meta::EnabledIf<T>([](const T& j) { return !j.AutoConfigureConnectedAnchor; }).WithDragSpeed(0.01f)
						.WithTooltip("In the Connected Body's local frame (meters, not scaled), or world space without a Connected Body.")),
				Properties::Make("CollideConnected", "Collide Connected", static_cast<bool T::*>(&Joint3DBase::CollideConnected),
					Properties::Meta::Tooltip("Lets the two jointed bodies collide with each other.")),
			};
		}

		void WriteJointBase(const Entity& e, const Joint3DBase& j, Json::Value& v) {
			v.AddMember("connectedBody", UIEntityHandleToJson(e, j.ConnectedBody));
			v.AddMember("anchor", Vec3ToJson(j.Anchor));
			v.AddMember("connectedAnchor", Vec3ToJson(j.ConnectedAnchor));
			v.AddMember("autoConfigureConnectedAnchor", Json::Value(j.AutoConfigureConnectedAnchor));
			v.AddMember("collideConnected", Json::Value(j.CollideConnected));
		}

		template <typename T>
		void ReadJointBase(Entity& e, const Json::Value& v, T& j) {
			const T d{};
			j.ConnectedBody = entt::null;
			if (const Json::Value* m = v.FindMember("connectedBody")) UIEntityHandleFromJson(e, *m, j.ConnectedBody);
			j.Anchor = ReadVec3(v, "anchor", d.Anchor);
			j.ConnectedAnchor = ReadVec3(v, "connectedAnchor", d.ConnectedAnchor);
			j.AutoConfigureConnectedAnchor = ReadBool(v, "autoConfigureConnectedAnchor", d.AutoConfigureConnectedAnchor);
			j.CollideConnected = ReadBool(v, "collideConnected", d.CollideConnected);
		}

		void RegisterJoints3D(ComponentRegistry& registry) {
			// ── Fixed Joint 3D ───────────────────────────────────────────
			{
				using T = FixedJoint3DComponent;
				ComponentInfo info{ "Fixed Joint 3D", k_Category, ComponentCategory::Component };
				info.serializedName = "FixedJoint3D";
				info.properties = JointBaseProperties<T>();
				info.serialize = [](Entity e) -> Json::Value {
					Json::Value v = Json::Value::MakeObject();
					WriteJointBase(e, e.GetComponent<T>(), v);
					return v;
				};
				info.deserialize = [](Entity e, const Json::Value& v) { ReadJointBase(e, v, e.GetComponent<T>()); };
				registry.Register<T>(info);
			}

			// ── Hinge Joint 3D ───────────────────────────────────────────
			{
				using T = HingeJoint3DComponent;
				ComponentInfo info{ "Hinge Joint 3D", k_Category, ComponentCategory::Component };
				info.serializedName = "HingeJoint3D";
				info.properties = JointBaseProperties<T>();
				const auto limited = Properties::Meta::EnabledIf<T>([](const T& j) { return j.EnableLimit; });
				const auto motorized = Properties::Meta::EnabledIf<T>([](const T& j) { return j.EnableMotor; });
				const std::vector<PropertyDescriptor> own = {
					Properties::Make("Axis", "Axis", &T::Axis,
						Properties::Meta::DragSpeed(0.01f).WithTooltip("Hinge axis in this entity's local frame (normalized when the joint is built).")),
					Properties::Make("EnableLimit", "Use Limits", &T::EnableLimit),
					JointAngle<T>("LowerAngle", "Lower Angle (deg)", &T::LowerAngle,
						PropertyMetadata(limited).WithClamp(-180.0, 0.0).WithDragSpeed(0.5f).WithTooltip("-180..0 degrees from the pose when the joint was built.")),
					JointAngle<T>("UpperAngle", "Upper Angle (deg)", &T::UpperAngle,
						PropertyMetadata(limited).WithClamp(0.0, 180.0).WithDragSpeed(0.5f).WithTooltip("0..180 degrees from the pose when the joint was built.")),
					Properties::Make("EnableMotor", "Use Motor", &T::EnableMotor),
					JointAngle<T>("MotorSpeed", "Motor Speed (deg/s)", &T::MotorSpeed,
						PropertyMetadata(motorized).WithDragSpeed(1.0f).WithTooltip("Target speed of the connected body around Axis, relative to this body.")),
					Properties::Make("MaxMotorTorque", "Max Motor Torque (Nm)", &T::MaxMotorTorque,
						PropertyMetadata(motorized).WithClamp(0.0, 1000000.0).WithDragSpeed(0.1f).WithTooltip("0 leaves the motor without strength.")),
				};
				info.properties.insert(info.properties.end(), own.begin(), own.end());
				info.serialize = [](Entity e) -> Json::Value {
					const auto& j = e.GetComponent<T>();
					Json::Value v = Json::Value::MakeObject();
					WriteJointBase(e, j, v);
					v.AddMember("axis", Vec3ToJson(j.Axis));
					v.AddMember("enableLimit", Json::Value(j.EnableLimit));
					v.AddMember("lowerAngle", Json::Value(j.LowerAngle));
					v.AddMember("upperAngle", Json::Value(j.UpperAngle));
					v.AddMember("enableMotor", Json::Value(j.EnableMotor));
					v.AddMember("motorSpeed", Json::Value(j.MotorSpeed));
					v.AddMember("maxMotorTorque", Json::Value(j.MaxMotorTorque));
					return v;
				};
				info.deserialize = [](Entity e, const Json::Value& v) {
					auto& j = e.GetComponent<T>();
					const T d{};
					ReadJointBase(e, v, j);
					j.Axis = ReadVec3(v, "axis", d.Axis);
					j.EnableLimit = ReadBool(v, "enableLimit", d.EnableLimit);
					j.LowerAngle = ReadFloat(v, "lowerAngle", d.LowerAngle);
					j.UpperAngle = ReadFloat(v, "upperAngle", d.UpperAngle);
					j.EnableMotor = ReadBool(v, "enableMotor", d.EnableMotor);
					j.MotorSpeed = ReadFloat(v, "motorSpeed", d.MotorSpeed);
					j.MaxMotorTorque = ReadFloat(v, "maxMotorTorque", d.MaxMotorTorque);
				};
				registry.Register<T>(info);
			}

			// ── Distance Joint 3D ────────────────────────────────────────
			{
				using T = DistanceJoint3DComponent;
				ComponentInfo info{ "Distance Joint 3D", k_Category, ComponentCategory::Component };
				info.serializedName = "DistanceJoint3D";
				info.properties = JointBaseProperties<T>();
				const std::vector<PropertyDescriptor> own = {
					Properties::Make("AutoConfigureDistance", "Auto Max Distance", &T::AutoConfigureDistance,
						Properties::Meta::Tooltip("Takes Max Distance from the anchors' distance when the joint is built.")),
					Properties::Make("MinDistance", "Min Distance (m)", &T::MinDistance,
						Properties::Meta::Clamp(0.0, 1000000.0, 0.01f).WithTooltip("0 makes a rope; equal to Max Distance makes a rod.")),
					Properties::Make("MaxDistance", "Max Distance (m)", &T::MaxDistance,
						Properties::Meta::EnabledIf<T>([](const T& j) { return !j.AutoConfigureDistance; }).WithClamp(0.0, 1000000.0).WithDragSpeed(0.01f)),
					Properties::Make("SpringFrequency", "Spring Frequency (Hz)", &T::SpringFrequency,
						Properties::Meta::Clamp(0.0, 1000.0, 0.01f).WithTooltip("0 keeps the limits hard; above 0 they act as a spring.")),
					Properties::Make("SpringDamping", "Spring Damping", &T::SpringDamping,
						Properties::Meta::Clamp(0.0, 100.0, 0.01f).WithTooltip("Damping ratio; 1 is critical damping.")),
				};
				info.properties.insert(info.properties.end(), own.begin(), own.end());
				info.serialize = [](Entity e) -> Json::Value {
					const auto& j = e.GetComponent<T>();
					Json::Value v = Json::Value::MakeObject();
					WriteJointBase(e, j, v);
					v.AddMember("autoConfigureDistance", Json::Value(j.AutoConfigureDistance));
					v.AddMember("minDistance", Json::Value(j.MinDistance));
					v.AddMember("maxDistance", Json::Value(j.MaxDistance));
					v.AddMember("springFrequency", Json::Value(j.SpringFrequency));
					v.AddMember("springDamping", Json::Value(j.SpringDamping));
					return v;
				};
				info.deserialize = [](Entity e, const Json::Value& v) {
					auto& j = e.GetComponent<T>();
					const T d{};
					ReadJointBase(e, v, j);
					j.AutoConfigureDistance = ReadBool(v, "autoConfigureDistance", d.AutoConfigureDistance);
					j.MinDistance = ReadFloat(v, "minDistance", d.MinDistance);
					j.MaxDistance = ReadFloat(v, "maxDistance", d.MaxDistance);
					j.SpringFrequency = ReadFloat(v, "springFrequency", d.SpringFrequency);
					j.SpringDamping = ReadFloat(v, "springDamping", d.SpringDamping);
				};
				registry.Register<T>(info);
			}
		}
	}

	void RegisterPhysics3D(ComponentRegistry& registry) {
		// ── Rigidbody 3D ─────────────────────────────────────────────
		ComponentInfo rigidbodyInfo{ "Rigidbody 3D", k_Category, ComponentCategory::Component };
		rigidbodyInfo.serializedName = "Rigidbody3D";
		const auto isDynamic = [](const Entity& e) { return e.GetComponent<Rigidbody3DComponent>().Type == BodyType::Dynamic; };
		rigidbodyInfo.properties = {
			Properties::Make("Type", "Body Type", &Rigidbody3DComponent::Type),
			Properties::Make("Mass", "Mass", &Rigidbody3DComponent::Mass, Properties::Meta::Clamp(0.0001, 1000000.0, 0.01f).WithEnabledIf(isDynamic)),
			Properties::Make("LinearDrag", "Linear Drag", &Rigidbody3DComponent::LinearDrag, k_Positive),
			Properties::Make("AngularDrag", "Angular Drag", &Rigidbody3DComponent::AngularDrag, k_Positive),
			Properties::Make("GravityScale", "Gravity Scale", &Rigidbody3DComponent::GravityScale, Properties::Meta::DragSpeed(0.01f).WithEnabledIf(isDynamic)),
			Properties::Make("ContinuousCollision", "Continuous Collision", &Rigidbody3DComponent::ContinuousCollision,
				Properties::Meta::Tooltip("Sweeps the body between steps so fast objects don't pass through thin colliders.")),
			Properties::Make("Interpolate", "Interpolate", &Rigidbody3DComponent::Interpolate,
				Properties::Meta::Tooltip("Draws the body between its last two physics steps so it moves smoothly at high frame rates.").WithEnabledIf(isDynamic)),
			Properties::Make("FreezePositionX", "Freeze Position X", &Rigidbody3DComponent::FreezePositionX),
			Properties::Make("FreezePositionY", "Freeze Position Y", &Rigidbody3DComponent::FreezePositionY),
			Properties::Make("FreezePositionZ", "Freeze Position Z", &Rigidbody3DComponent::FreezePositionZ),
			Properties::Make("FreezeRotationX", "Freeze Rotation X", &Rigidbody3DComponent::FreezeRotationX),
			Properties::Make("FreezeRotationY", "Freeze Rotation Y", &Rigidbody3DComponent::FreezeRotationY),
			Properties::Make("FreezeRotationZ", "Freeze Rotation Z", &Rigidbody3DComponent::FreezeRotationZ),
		};
		rigidbodyInfo.serialize = [](Entity e) -> Json::Value {
			const auto& c = e.GetComponent<Rigidbody3DComponent>();
			Json::Value v = Json::Value::MakeObject();
			v.AddMember("type", Json::Value(static_cast<int>(c.Type)));
			v.AddMember("mass", Json::Value(c.Mass));
			v.AddMember("linearDrag", Json::Value(c.LinearDrag));
			v.AddMember("angularDrag", Json::Value(c.AngularDrag));
			v.AddMember("gravityScale", Json::Value(c.GravityScale));
			v.AddMember("continuous", Json::Value(c.ContinuousCollision));
			v.AddMember("interpolate", Json::Value(c.Interpolate));
			v.AddMember("freezePosX", Json::Value(c.FreezePositionX));
			v.AddMember("freezePosY", Json::Value(c.FreezePositionY));
			v.AddMember("freezePosZ", Json::Value(c.FreezePositionZ));
			v.AddMember("freezeRotX", Json::Value(c.FreezeRotationX));
			v.AddMember("freezeRotY", Json::Value(c.FreezeRotationY));
			v.AddMember("freezeRotZ", Json::Value(c.FreezeRotationZ));
			return v;
		};
		rigidbodyInfo.deserialize = [](Entity e, const Json::Value& v) {
			auto& c = e.GetComponent<Rigidbody3DComponent>();
			const Rigidbody3DComponent d{};
			c.Type = ReadEnum(v, "type", d.Type, static_cast<int>(BodyType::Dynamic));
			c.Mass = ReadFloat(v, "mass", d.Mass);
			c.LinearDrag = ReadFloat(v, "linearDrag", d.LinearDrag);
			c.AngularDrag = ReadFloat(v, "angularDrag", d.AngularDrag);
			c.GravityScale = ReadFloat(v, "gravityScale", d.GravityScale);
			c.ContinuousCollision = ReadBool(v, "continuous", d.ContinuousCollision);
			c.Interpolate = ReadBool(v, "interpolate", d.Interpolate);
			c.FreezePositionX = ReadBool(v, "freezePosX", d.FreezePositionX);
			c.FreezePositionY = ReadBool(v, "freezePosY", d.FreezePositionY);
			c.FreezePositionZ = ReadBool(v, "freezePosZ", d.FreezePositionZ);
			c.FreezeRotationX = ReadBool(v, "freezeRotX", d.FreezeRotationX);
			c.FreezeRotationY = ReadBool(v, "freezeRotY", d.FreezeRotationY);
			c.FreezeRotationZ = ReadBool(v, "freezeRotZ", d.FreezeRotationZ);
		};
		registry.Register<Rigidbody3DComponent>(rigidbodyInfo);

		// ── Box Collider 3D ──────────────────────────────────────────
		ComponentInfo boxInfo{ "Box Collider 3D", k_Category, ComponentCategory::Component };
		boxInfo.serializedName = "BoxCollider3D";
		boxInfo.properties = { Properties::Make("Size", "Size", &BoxCollider3DComponent::Size, Properties::Meta::DragSpeed(0.01f)) };
		AddColliderBaseProperties<BoxCollider3DComponent>(boxInfo.properties);
		boxInfo.serialize = [](Entity e) -> Json::Value {
			const auto& c = e.GetComponent<BoxCollider3DComponent>();
			Json::Value v = Json::Value::MakeObject();
			v.AddMember("size", Vec3ToJson(c.Size));
			WriteColliderBase(c, v);
			return v;
		};
		boxInfo.deserialize = [](Entity e, const Json::Value& v) {
			auto& c = e.GetComponent<BoxCollider3DComponent>();
			c.Size = ReadVec3(v, "size", BoxCollider3DComponent{}.Size);
			ReadColliderBase(v, c);
		};
		registry.Register<BoxCollider3DComponent>(boxInfo);

		// ── Sphere Collider 3D ───────────────────────────────────────
		ComponentInfo sphereInfo{ "Sphere Collider 3D", k_Category, ComponentCategory::Component };
		sphereInfo.serializedName = "SphereCollider3D";
		sphereInfo.properties = { Properties::Make("Radius", "Radius", &SphereCollider3DComponent::Radius, k_Positive) };
		AddColliderBaseProperties<SphereCollider3DComponent>(sphereInfo.properties);
		sphereInfo.serialize = [](Entity e) -> Json::Value {
			const auto& c = e.GetComponent<SphereCollider3DComponent>();
			Json::Value v = Json::Value::MakeObject();
			v.AddMember("radius", Json::Value(c.Radius));
			WriteColliderBase(c, v);
			return v;
		};
		sphereInfo.deserialize = [](Entity e, const Json::Value& v) {
			auto& c = e.GetComponent<SphereCollider3DComponent>();
			c.Radius = ReadFloat(v, "radius", SphereCollider3DComponent{}.Radius);
			ReadColliderBase(v, c);
		};
		registry.Register<SphereCollider3DComponent>(sphereInfo);

		// ── Capsule Collider 3D ──────────────────────────────────────
		ComponentInfo capsuleInfo{ "Capsule Collider 3D", k_Category, ComponentCategory::Component };
		capsuleInfo.serializedName = "CapsuleCollider3D";
		capsuleInfo.properties = {
			Properties::Make("Radius", "Radius", &CapsuleCollider3DComponent::Radius, k_Positive),
			Properties::Make("Height", "Height", &CapsuleCollider3DComponent::Height, k_Positive),
			Properties::Make("Direction", "Direction", &CapsuleCollider3DComponent::Direction),
		};
		AddColliderBaseProperties<CapsuleCollider3DComponent>(capsuleInfo.properties);
		capsuleInfo.serialize = [](Entity e) -> Json::Value {
			const auto& c = e.GetComponent<CapsuleCollider3DComponent>();
			Json::Value v = Json::Value::MakeObject();
			v.AddMember("radius", Json::Value(c.Radius));
			v.AddMember("height", Json::Value(c.Height));
			v.AddMember("direction", Json::Value(static_cast<int>(c.Direction)));
			WriteColliderBase(c, v);
			return v;
		};
		capsuleInfo.deserialize = [](Entity e, const Json::Value& v) {
			auto& c = e.GetComponent<CapsuleCollider3DComponent>();
			const CapsuleCollider3DComponent d{};
			c.Radius = ReadFloat(v, "radius", d.Radius);
			c.Height = ReadFloat(v, "height", d.Height);
			c.Direction = ReadEnum(v, "direction", d.Direction, static_cast<int>(CapsuleAxis::Z));
			ReadColliderBase(v, c);
		};
		registry.Register<CapsuleCollider3DComponent>(capsuleInfo);

		// ── Mesh Collider 3D ─────────────────────────────────────────
		ComponentInfo meshInfo{ "Mesh Collider 3D", k_Category, ComponentCategory::Component };
		meshInfo.serializedName = "MeshCollider3D";
		meshInfo.properties = {
			Properties::Make("UseMeshRenderer", "Use Mesh Renderer", &MeshCollider3DComponent::UseMeshRenderer,
				Properties::Meta::Tooltip("Collide with the mesh of this entity's Mesh Renderer.")),
			Properties::Make("Mesh", "Mesh", &MeshCollider3DComponent::Mesh, Properties::Meta::EnabledIf([](const Entity& e) {
				const auto& c = e.GetComponent<MeshCollider3DComponent>();
				return !c.UseMeshRenderer && c.CustomMesh == 0;
			})),
			MakeColliderCustomMeshRef(),
			Properties::Make("Convex", "Convex", &MeshCollider3DComponent::Convex,
				Properties::Meta::Tooltip("Use the convex hull. Required for dynamic bodies; a concave mesh only works on static or kinematic ones.")),
		};
		AddColliderBaseProperties<MeshCollider3DComponent>(meshInfo.properties);
		meshInfo.serialize = [](Entity e) -> Json::Value {
			const auto& c = e.GetComponent<MeshCollider3DComponent>();
			Json::Value v = Json::Value::MakeObject();
			v.AddMember("useMeshRenderer", Json::Value(c.UseMeshRenderer));
			v.AddMember("mesh", Json::Value(static_cast<int>(c.Mesh)));
			if (c.CustomMesh != 0) {
				v.AddMember("customMesh", UIUuidToJson(UUID(c.CustomMesh)));
			}
			v.AddMember("convex", Json::Value(c.Convex));
			WriteColliderBase(c, v);
			return v;
		};
		meshInfo.deserialize = [](Entity e, const Json::Value& v) {
			auto& c = e.GetComponent<MeshCollider3DComponent>();
			const MeshCollider3DComponent d{};
			c.UseMeshRenderer = ReadBool(v, "useMeshRenderer", d.UseMeshRenderer);
			c.Mesh = ReadEnum(v, "mesh", d.Mesh, static_cast<int>(k_PrimitiveMeshTypeCount) - 1);
			const Json::Value* customMesh = v.FindMember("customMesh");
			c.CustomMesh = customMesh ? static_cast<uint64_t>(UIUuidFromJson(*customMesh, UUID(0))) : 0;
			c.Convex = ReadBool(v, "convex", d.Convex);
			ReadColliderBase(v, c);
		};
		registry.Register<MeshCollider3DComponent>(meshInfo);

		// ── Character Controller 3D ──────────────────────────────────
		ComponentInfo characterInfo{ "Character Controller 3D", k_Category, ComponentCategory::Component };
		characterInfo.serializedName = "CharacterController3D";
		characterInfo.properties = {
			Properties::Make("Radius", "Radius", &CharacterController3DComponent::Radius, Properties::Meta::Clamp(0.01, 100.0, 0.01f)),
			Properties::Make("Height", "Height", &CharacterController3DComponent::Height,
				Properties::Meta::Clamp(0.02, 200.0, 0.01f).WithTooltip("End to end, caps included. World units: the entity's scale does not apply.")),
			Properties::Make("Center", "Center", &CharacterController3DComponent::Center,
				Properties::Meta::DragSpeed(0.01f).WithTooltip("Capsule centre relative to the entity origin; (0, Height/2, 0) puts the origin at the feet.")),
			Properties::Make("MaxSlope", "Max Slope", &CharacterController3DComponent::MaxSlope,
				Properties::Meta::Clamp(0.0, 89.0, 0.1f).WithTooltip("Steepest walkable slope in degrees. Steeper ground acts as a wall and is slid down.")),
			Properties::Make("StepHeight", "Step Height", &CharacterController3DComponent::StepHeight,
				Properties::Meta::Clamp(0.0, 10.0, 0.01f).WithTooltip("Highest step walked up without jumping; also how far it snaps down to stay on descending ground.")),
			Properties::Make("SkinWidth", "Skin Width", &CharacterController3DComponent::SkinWidth, Properties::Meta::Clamp(0.001, 1.0, 0.001f)),
			Properties::Make("GravityScale", "Gravity Scale", &CharacterController3DComponent::GravityScale, Properties::Meta::DragSpeed(0.01f)),
			Properties::Make("Interpolate", "Interpolate", &CharacterController3DComponent::Interpolate,
				Properties::Meta::Tooltip("Renders between the last two physics steps for smooth motion at any frame rate (one step of visual latency).")),
			Properties::Make("HasBody", "Has Body", &CharacterController3DComponent::HasBody,
				Properties::Meta::Tooltip("Adds a solid capsule to the physics world: raycasts, triggers, rigidbodies and other controllers meet the character.")),
			Properties::Make("PushStrength", "Push Strength", &CharacterController3DComponent::PushStrength,
				Properties::Meta::Clamp(0.0, 1000000.0, 1.0f).WithTooltip("Largest force in newtons it pushes dynamic rigidbodies with. 0: they block it like walls.")),
		};
		characterInfo.serialize = [](Entity e) -> Json::Value {
			const auto& c = e.GetComponent<CharacterController3DComponent>();
			Json::Value v = Json::Value::MakeObject();
			v.AddMember("radius", Json::Value(c.Radius));
			v.AddMember("height", Json::Value(c.Height));
			v.AddMember("center", Vec3ToJson(c.Center));
			v.AddMember("maxSlope", Json::Value(c.MaxSlope));
			v.AddMember("stepHeight", Json::Value(c.StepHeight));
			v.AddMember("skinWidth", Json::Value(c.SkinWidth));
			v.AddMember("gravityScale", Json::Value(c.GravityScale));
			v.AddMember("interpolate", Json::Value(c.Interpolate));
			v.AddMember("hasBody", Json::Value(c.HasBody));
			v.AddMember("pushStrength", Json::Value(c.PushStrength));
			return v;
		};
		characterInfo.deserialize = [](Entity e, const Json::Value& v) {
			auto& c = e.GetComponent<CharacterController3DComponent>();
			const CharacterController3DComponent d{};
			c.Radius = ReadFloat(v, "radius", d.Radius);
			c.Height = ReadFloat(v, "height", d.Height);
			c.Center = ReadVec3(v, "center", d.Center);
			c.MaxSlope = ReadFloat(v, "maxSlope", d.MaxSlope);
			c.StepHeight = ReadFloat(v, "stepHeight", d.StepHeight);
			c.SkinWidth = ReadFloat(v, "skinWidth", d.SkinWidth);
			c.GravityScale = ReadFloat(v, "gravityScale", d.GravityScale);
			c.Interpolate = ReadBool(v, "interpolate", d.Interpolate);
			c.HasBody = ReadBool(v, "hasBody", d.HasBody);
			c.PushStrength = ReadFloat(v, "pushStrength", d.PushStrength);
		};
		registry.Register<CharacterController3DComponent>(characterInfo);

		RegisterJoints3D(registry);
	}
}
