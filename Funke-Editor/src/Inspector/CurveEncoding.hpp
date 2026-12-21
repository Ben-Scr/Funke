#pragma once
#include "Collections/Curve.hpp"
#include "Utils/CharConv.hpp"
#include <charconv>
#include <string>

namespace Funke::CurveEncoding {
		inline std::string EncodeCurve(const Curve& c) {
			std::string out;
			char buf[64];
			auto app = [&](float f) {
				auto [p, ec] = std::to_chars(buf, buf + sizeof(buf), f, std::chars_format::general);
				if (ec == std::errc{}) out.append(buf, p); else out.push_back('0');
			};
			for (std::size_t i = 0; i < c.Keys.size(); ++i) {
				if (i) out.push_back(';');
				const Curve::Key& k = c.Keys[i];
				app(k.Pos.x);        out.push_back(',');
				app(k.Pos.y);        out.push_back(',');
				app(k.InTangent.x);  out.push_back(',');
				app(k.InTangent.y);  out.push_back(',');
				app(k.OutTangent.x); out.push_back(',');
				app(k.OutTangent.y);
			}
			return out;
		}

		inline Curve DecodeCurve(const std::string& s) {
			Curve c; // DefaultKeys
			if (s.empty()) return c;

			auto toFloat = [](std::string_view sv) -> float {
				float r = 0.0f;
				CharConv::ParseFloat(sv.data(), sv.data() + sv.size(), r);
				return r;
			};
			std::vector<Curve::Key> keys;
			std::size_t start = 0;
			while (start <= s.size()) {
				const std::size_t semi = s.find(';', start);
				const std::string_view part(s.data() + start,
					(semi == std::string::npos ? s.size() : semi) - start);
				float f[6] = { 0, 0, 0, 0, 0, 0 };
				int n = 0;
				std::size_t fstart = 0;
				while (n < 6) {
					const std::size_t comma = part.find(',', fstart);
					const std::string_view field = part.substr(fstart,
						(comma == std::string_view::npos ? part.size() : comma) - fstart);
					f[n++] = toFloat(field);
					if (comma == std::string_view::npos) break;
					fstart = comma + 1;
				}
				if (n >= 6) {
					keys.push_back(Curve::Key{ Vec2{ f[0], f[1] }, Vec2{ f[2], f[3] }, Vec2{ f[4], f[5] } });
				}
				if (semi == std::string::npos) break;
				start = semi + 1;
			}
			if (keys.size() >= 2) c.Keys = std::move(keys);
			return c;
		}

}
