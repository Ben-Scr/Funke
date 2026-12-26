#include <Funke/Scripting.hpp>
#include "Effects.hpp"

namespace Keller {
	void Effects::Build(Scene& s) {
		const auto make = [&](Fx fx, float life, float speed, float size, float radius, float drag, const Color& color) -> ParticleSystem3DComponent& {
			Entity e = Joint(s, Entity::Null, Vec3(0.0f)); m_Fx[static_cast<size_t>(fx)] = e;
			auto& p = e.AddComponent<ParticleSystem3DComponent>();
			p.EmitOverTime = 0; p.Shape = ParticleShape3D::Sphere; p.Texture = Tex::Glow; p.MaxParticles = 400; p.RandomRotation = true; p.Play();
			p.LifeTime = life; p.Speed = speed; p.Size = size; p.Radius = radius; p.Drag = drag; p.Color = color;
			p.LifeTimeVariation = 0.4f; p.SpeedVariation = 0.6f; p.SizeVariation = 0.45f;
			p.ColorOverLifetimeEnabled = true;
			p.ColorOverLifetime.ColorKeys = Gradient::DefaultColorKeys();
			p.ColorOverLifetime.AlphaKeys = { { 0.0f, 1.0f }, { 0.55f, 0.8f }, { 1.0f, 0.0f } };
			return p;
		};
		{ auto& p = make(Fx::Dust, 1.0f, 1.7f, 0.55f, 0.35f, 2.4f, Hex(0xcdbba4, 0.5f)); p.SoftFadeDistance = 0.3f; }
		{ auto& p = make(Fx::Spark, 0.5f, 7.0f, 0.10f, 0.1f, 1.0f, Hex(0xffd98a)); p.UseGravity = true; p.BlendMode = ParticleBlendMode3D::Additive; p.RenderMode = ParticleRenderMode3D::StretchedBillboard; p.StretchSeconds = 0.05f; p.Collision = ParticleCollision3D::Plane; p.Bounce = 0.5f; }
		{ auto& p = make(Fx::Smoke, 1.3f, 2.1f, 0.95f, 0.5f, 2.2f, Hex(0xc9b7e8, 0.55f)); p.SoftFadeDistance = 0.4f; }
		{ auto& p = make(Fx::Confetti, 2.8f, 6.0f, 0.12f, 0.3f, 0.9f, Hex(0xffffff)); p.UseGravity = true; p.Gravity = { 0, -4.2f, 0 }; p.Texture = 0; p.RenderMode = ParticleRenderMode3D::Mesh; p.ParticleMesh = Mesh::Block; p.UseRandomColors = true; p.AngularVelocity = 420; p.Collision = ParticleCollision3D::Plane; p.Bounce = 0.05f; p.Friction = 0.9f; }
		{ auto& p = make(Fx::Magic, 0.9f, 2.6f, 0.22f, 0.3f, 1.5f, Hex(0xffd36b)); p.BlendMode = ParticleBlendMode3D::Additive; p.UseGravity = true; p.Gravity = { 0, 1.1f, 0 }; }
		{ auto& p = make(Fx::Splinter, 1.5f, 5.2f, 0.26f, 0.35f, 0.4f, Hex(0xb9803f)); p.UseGravity = true; p.Texture = 0; p.RenderMode = ParticleRenderMode3D::Mesh; p.ParticleMesh = Mesh::Shard; p.Lit = true; p.AngularVelocity = 620; p.Shape = ParticleShape3D::Cone; p.ConeAngle = 46; p.Collision = ParticleCollision3D::Plane; p.Bounce = 0.35f; p.Friction = 0.5f; p.ColorOverLifetime.AlphaKeys = { { 0.0f, 1.0f }, { 0.8f, 1.0f }, { 1.0f, 0.0f } }; }
		{ auto& p = make(Fx::Fire, 0.55f, 5.4f, 0.55f, 0.08f, 1.4f, Hex(0xff9a3c, 0.9f)); p.BlendMode = ParticleBlendMode3D::Additive; p.Shape = ParticleShape3D::Cone; p.ConeAngle = 12; p.UseGravity = true; p.Gravity = { 0, 1.5f, 0 }; }
		{ auto& p = make(Fx::Bubble, 1.9f, 0.45f, 0.13f, 0.28f, 0.6f, Hex(0xbfeaff, 0.55f)); p.UseGravity = true; p.Gravity = { 0, 0.55f, 0 }; p.Texture = Tex::Bubble; p.RandomRotation = false; }
		{ auto& p = make(Fx::Steam, 1.5f, 0.5f, 0.36f, 0.06f, 0.7f, Hex(0xe8e2ee, 0.30f)); p.UseGravity = true; p.Gravity = { 0, 0.75f, 0 }; p.SoftFadeDistance = 0.3f; }
		for (auto& r : m_Rings) { r.E = Part(s, Entity::Null, Mesh::Quad, Mat::Shock, 0xffffff, Vec3(0.0f), Vec3(0.01f), {}, false); r.E.SetEnabled(false); }
		for (auto& l : m_Lights) { l.E = Joint(s, Entity::Null, Vec3(0.0f)); auto& p = l.E.AddComponent<PointLightComponent>(); p.Intensity = 0; p.Range = 6; }
		for (auto& b : m_Beams) { b.E = Part(s, Entity::Null, Mesh::Tube, Mat::Beam, 0xffffff, Vec3(0.0f), Vec3(0.01f), {}, false); b.E.SetEnabled(false); }
	}

	void Effects::Burst(Fx fx, const Vec3& at, int count) {
		Entity e = m_Fx[static_cast<size_t>(fx)];
		T(e).Position = at; T(e).Rotation = Vec3(0.0f);
		auto& p = e.GetComponent<ParticleSystem3DComponent>();
		p.SetEmitterWorld(glm::translate(glm::mat4(1.0f), at)); p.Emit(static_cast<size_t>(count));
	}

	void Effects::Jet(Fx fx, const Vec3& at, const Vec3& direction, int count) {
		const Vec3 up = glm::normalize(direction), side = glm::normalize(glm::cross(std::abs(up.y) > 0.9f ? Vec3(1, 0, 0) : Vec3(0, 1, 0), up)), front = glm::cross(side, up);
		auto& p = m_Fx[static_cast<size_t>(fx)].GetComponent<ParticleSystem3DComponent>();
		p.SetEmitterWorld(glm::mat4(glm::vec4(side, 0), glm::vec4(up, 0), glm::vec4(front, 0), glm::vec4(at, 1))); p.Emit(static_cast<size_t>(count));
	}

	void Effects::Ring(const Vec3& at, float radius, uint32_t rgb, float seconds, bool upright, float yaw) {
		Pulse& r = Oldest(m_Rings); r.At = at; r.Age = 0; r.Life = seconds; r.Size = radius * 2;
		r.E.SetEnabled(true); r.E.GetComponent<MeshRendererComponent>().Color = Hex(rgb, 0.9f);
		auto& t = T(r.E); t.Position = upright ? at : Vec3(at.x, 0.035f, at.z); t.Rotation = upright ? Vec3(90, yaw, 0) : Vec3(0.0f); t.Scale = Vec3(0.01f);
	}
	void Effects::Light(const Vec3& at, uint32_t rgb, float intensity, float seconds) {
		Pulse& l = Oldest(m_Lights); l.Age = 0; l.Life = seconds; l.Strength = intensity; T(l.E).Position = at; l.E.GetComponent<PointLightComponent>().Color = Hex(rgb);
	}
	void Effects::Beam(const Vec3& at, uint32_t rgb, float width, float seconds, float strength) {
		Pulse& b = Oldest(m_Beams); b.At = at; b.Age = 0; b.Life = seconds; b.Size = width; b.Strength = strength; b.E.SetEnabled(true); b.E.GetComponent<MeshRendererComponent>().Color = Hex(rgb, 0);
	}

	void Effects::Update(float dt) {
		const auto step = [dt](Pulse& p) { if (p.Age >= p.Life) return false; p.Age += dt; if (p.Age >= p.Life && p.E.HasComponent<MeshRendererComponent>()) p.E.SetEnabled(false); return true; };
		for (auto& r : m_Rings) if (step(r)) { const float k = std::min(1.0f, r.Age / r.Life); T(r.E).Scale = Vec3(r.Size * (1 - (1 - k) * (1 - k) * (1 - k))); r.E.GetComponent<MeshRendererComponent>().Color.a = 0.9f * (1 - k); }
		for (auto& l : m_Lights) if (step(l)) { const float k = 1 - std::min(1.0f, l.Age / l.Life); l.E.GetComponent<PointLightComponent>().Intensity = l.Strength * k * k; }
		for (auto& b : m_Beams) if (step(b)) {
			const float k = std::min(1.0f, b.Age / b.Life), on = Smooth(0, 0.15f, k) * (1 - Smooth(0.6f, 1, k)); auto& t = T(b.E);
			t.Position = b.At + Vec3(0, 2.4f, 0); t.Scale = { b.Size * (0.5f + 0.5f * on), 4.8f, b.Size * (0.5f + 0.5f * on) }; b.E.GetComponent<MeshRendererComponent>().Color.a = b.Strength * on;
		}
	}
}
