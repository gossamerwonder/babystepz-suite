#pragma once
#include <RmlUi/Core.h>
#include <RmlUi/Core/RenderInterface.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <vector>

#include <windows.h>
struct Prof {
	struct E { const char* n; double ms = 0; long calls = 0; };
	static E* tab() { static E t[32]; return t; }
	static int& cnt() { static int c = 0; return c; }
	static E& Get(const char* n)
	{
		for (int i = 0; i < cnt(); i++) if (tab()[i].n == n) return tab()[i];
		if (cnt() == 32) { static E spill{"(more)"}; return spill; }
		tab()[cnt()].n = n; return tab()[cnt()++];
	}
	static void Reset() { for (int i = 0; i < cnt(); i++) { tab()[i].ms = 0; tab()[i].calls = 0; } }
	static void Dump() { for (int i = 0; i < cnt(); i++) printf("    %-18s %8.1f ms  (%ld calls)\n", tab()[i].n, tab()[i].ms, tab()[i].calls); }
	struct T { E& e; LARGE_INTEGER a; T(const char* n) : e(Get(n)) { QueryPerformanceCounter(&a); }
		~T() { LARGE_INTEGER b, f; QueryPerformanceCounter(&b); QueryPerformanceFrequency(&f); e.ms += (b.QuadPart - a.QuadPart) * 1000.0 / f.QuadPart; e.calls++; } };
};

struct Px { uint8_t r, g, b, a; };

struct Image {
	int w = 0, h = 0;
	std::vector<Px> p;
	void Reset(int W, int H) { w = W; h = H; p.assign((size_t)W * H, Px{0, 0, 0, 0}); }
	Px& At(int x, int y) { return p[(size_t)y * w + x]; }
	const Px& At(int x, int y) const { return p[(size_t)y * w + x]; }
};

struct F4 { float r, g, b, a; };

static inline uint8_t To8(float v) { return (uint8_t)(std::min(1.f, std::max(0.f, v)) * 255.f + 0.5f); }

class SoftRender : public Rml::RenderInterface {
public:
	SoftRender(int w, int h) : W(w), H(h)
	{
		layers.emplace_back(new Image);
		layers[0]->Reset(w, h);
		used.assign(1, Full());
		clip.assign((size_t)w * h, 255);
	}

	Image& Base() { return *layers[0]; }
	void Clear()
	{
		Image& B = Base();
		if (!dmgOn || B.w != W || B.h != H) { B.Reset(W, H); return; }
		for (int y = dmg.Top(); y < dmg.Bottom(); y++) memset(&B.p[(size_t)y * W + dmg.Left()], 0, (size_t)dmg.Width() * sizeof(Px));
	}
	void SetDamage(const Rml::Rectanglei* r) { dmgOn = r != nullptr; if (r) dmg = Isect(*r, Rml::Rectanglei::FromPositionSize({0, 0}, {W, H})); }
	void Resize(int w, int h)
	{
		W = w; H = h;
		layers.clear(); layers.emplace_back(new Image); layers[0]->Reset(w, h);
		used.assign(1, Full()); pool.clear();
		clip.assign((size_t)w * h, 255);
	}

	Rml::CompiledGeometryHandle CompileGeometry(Rml::Span<const Rml::Vertex> v, Rml::Span<const int> i) override
	{
		auto* g = new Geo;
		g->v.assign(v.begin(), v.end());
		g->i.assign(i.begin(), i.end());
		return (Rml::CompiledGeometryHandle)g;
	}
	void ReleaseGeometry(Rml::CompiledGeometryHandle g) override { delete (Geo*)g; }

	void RenderGeometry(Rml::CompiledGeometryHandle g, Rml::Vector2f tr, Rml::TextureHandle tex) override
	{
		Prof::T _t("RenderGeometry");
		DrawGeo(*(Geo*)g, tr, (Image*)tex, nullptr);
	}

	Rml::TextureHandle LoadTexture(Rml::Vector2i& dim, const Rml::String& src) override;
	Rml::TextureHandle GenerateTexture(Rml::Span<const Rml::byte> s, Rml::Vector2i d) override
	{
		auto* t = new Image;
		t->w = d.x; t->h = d.y;
		t->p.resize((size_t)d.x * d.y);
		memcpy(t->p.data(), s.data(), (size_t)d.x * d.y * 4);
		return (Rml::TextureHandle)t;
	}
	void ReleaseTexture(Rml::TextureHandle t) override { delete (Image*)t; }

	void EnableScissorRegion(bool e) override { scissorOn = e; }
	void SetScissorRegion(Rml::Rectanglei r) override { scissor = r; }

	void EnableClipMask(bool e) override { clipOn = e; }
	void RenderToClipMask(Rml::ClipMaskOperation op, Rml::CompiledGeometryHandle g, Rml::Vector2f tr) override
	{
		Prof::T _t("RenderToClipMask");
		const Geo& geo = *(Geo*)g;
		const Rml::Rectanglei full = Rml::Rectanglei::FromPositionSize({0, 0}, {W, H});
		if (op == Rml::ClipMaskOperation::Intersect) {
			int bx0 = W, by0 = H, bx1 = 0, by1 = 0;
			ForEachSpan(geo, tr, full, [&](int y, int xs, int xe) { bx0 = std::min(bx0, xs); bx1 = std::max(bx1, xe + 1); by0 = std::min(by0, y); by1 = std::max(by1, y + 1); });
			if (bx0 >= bx1) { std::fill(clip.begin(), clip.end(), 0); return; }
			std::vector<uint8_t> cov((size_t)(bx1 - bx0) * (by1 - by0), 0);
			ForEachSpan(geo, tr, full, [&](int y, int xs, int xe) { memset(&cov[(size_t)(y - by0) * (bx1 - bx0) + (xs - bx0)], 255, xe - xs + 1); });
			for (int y = 0; y < H; y++) {
				uint8_t* row = &clip[(size_t)y * W];
				if (y < by0 || y >= by1) { memset(row, 0, W); continue; }
				memset(row, 0, bx0); memset(row + bx1, 0, W - bx1);
				const uint8_t* c = &cov[(size_t)(y - by0) * (bx1 - bx0)];
				for (int x = bx0; x < bx1; x++) row[x] = (uint8_t)(row[x] & c[x - bx0]);
			}
			return;
		}
		const bool set = op == Rml::ClipMaskOperation::Set;
		std::fill(clip.begin(), clip.end(), set ? 0 : 255);
		ForEachSpan(geo, tr, full, [&](int y, int xs, int xe) { memset(&clip[(size_t)y * W + xs], set ? 255 : 0, xe - xs + 1); });
	}
	void SetTransform(const Rml::Matrix4f* m) override { if (m) { xf = *m; xfOn = true; } else xfOn = false; }

	Rml::LayerHandle PushLayer() override
	{
		Prof::T _t("PushLayer");
		std::unique_ptr<Image> L; Rml::Rectanglei u = None();
		while (!pool.empty() && !L) {
			auto e = std::move(pool.back()); pool.pop_back();
			if (e.first && e.first->w == W && e.first->h == H) { L = std::move(e.first); u = e.second; }
		}
		if (L) {
			const Rml::Rectanglei c = Isect(u, Full());
			for (int y = c.Top(); y < c.Bottom(); y++) memset(&L->p[(size_t)y * W + c.Left()], 0, (size_t)c.Width() * sizeof(Px));
		} else { L.reset(new Image); L->Reset(W, H); }
		layers.push_back(std::move(L)); used.push_back(None());
		return (Rml::LayerHandle)(layers.size() - 1);
	}
	void PopLayer() override
	{
		if (layers.size() <= 1) return;
		if (pool.size() < 4) pool.emplace_back(std::move(layers.back()), used.back());
		layers.pop_back(); used.pop_back();
	}

	void CompositeLayers(Rml::LayerHandle src, Rml::LayerHandle dst, Rml::BlendMode bm, Rml::Span<const Rml::CompiledFilterHandle> filters) override
	{
		Prof::T _t("CompositeLayers");
		if (src >= layers.size() || dst >= layers.size()) return;
		Rml::Rectanglei r = RawRegion();
		if (filters.size() == 1 && filters[0] && ((const Filter*)filters[0])->type == Filter::Blur && bm != Rml::BlendMode::Replace
		    && BlurFactor(((const Filter*)filters[0])->sigma) > 1) {
			BlurComposite(*layers[src], used[src], r, ((const Filter*)filters[0])->sigma, dst);
			return;
		}
		{ Rml::Rectanglei t = Isect(r, Full()); if (dmgOn && dst == 0) t = Isect(t, dmg); Touch(dst, t); }
		Image tmp = CropPadded(*layers[src], r);
		for (auto fh : filters) if (fh) ApplyFilter(*(Filter*)fh, tmp);
		Image& D = *layers[dst];
		const bool dmgBase = dmgOn && dst == 0;
		const bool replace = bm == Rml::BlendMode::Replace;
		for (int y = 0; y < tmp.h; y++) {
			const int dy = r.Top() + y;
			if (dy < 0 || dy >= H || dy >= D.h) continue;
			if (dmgBase && (dy < dmg.Top() || dy >= dmg.Bottom())) continue;
			int x0 = std::max(0, -r.Left()), x1 = std::min(tmp.w, std::min(W, D.w) - r.Left());
			if (dmgBase) { x0 = std::max(x0, dmg.Left() - r.Left()); x1 = std::min(x1, dmg.Right() - r.Left()); }
			const Px* srow = &tmp.p[(size_t)y * tmp.w];
			Px* drow = &D.p[(size_t)dy * D.w];
			const uint8_t* crow = clipOn ? &clip[(size_t)dy * W] : nullptr;
			for (int x = x0; x < x1; x++) {
				const int dx = r.Left() + x;
				const Px& s = srow[x];
				const int cov = crow ? crow[dx] : 255;
				Px& d = drow[dx];
				if (replace) {
					const int k = 255 - cov;
					d = Px{(uint8_t)((s.r * cov + d.r * k + 127) / 255), (uint8_t)((s.g * cov + d.g * k + 127) / 255),
					       (uint8_t)((s.b * cov + d.b * k + 127) / 255), (uint8_t)((s.a * cov + d.a * k + 127) / 255)};
				} else {
					if (!cov || (s.a | s.r | s.g | s.b) == 0) continue;
					if (cov == 255) OverB(d, s.r, s.g, s.b, s.a);
					else OverB(d, s.r * cov / 255, s.g * cov / 255, s.b * cov / 255, s.a * cov / 255);
				}
			}
		}
	}
	Rml::TextureHandle SaveLayerAsTexture() override
	{
		Image t = CropPadded(*layers.back(), RawRegion());
		if (t.w <= 0 || t.h <= 0) return 0;
		return (Rml::TextureHandle) new Image(std::move(t));
	}
	Rml::CompiledFilterHandle SaveLayerAsMaskImage() override
	{
		auto* f = new Filter;
		f->type = Filter::Mask;
		f->mask = CropPadded(*layers.back(), RawRegion());
		return (Rml::CompiledFilterHandle)f;
	}
	Rml::CompiledFilterHandle CompileFilter(const Rml::String& name, const Rml::Dictionary& p) override
	{
		auto* f = new Filter;
		if (name == "opacity")        { f->type = Filter::Opacity; f->value = Rml::Get(p, "value", 1.f); }
		else if (name == "blur")      { f->type = Filter::Blur;    f->sigma = Rml::Get(p, "sigma", 1.f); }
		else if (name == "drop-shadow") {
			f->type = Filter::DropShadow;
			f->sigma = Rml::Get(p, "sigma", 0.f);
			f->color = Rml::Get(p, "color", Rml::Colourb()).ToPremultiplied();
			f->offset = Rml::Get(p, "offset", Rml::Vector2f(0.f));
		} else {
			Rml::Log::Message(Rml::Log::LT_WARNING, "[softrender] unsupported filter '%s'", name.c_str());
			delete f; return 0;
		}
		return (Rml::CompiledFilterHandle)f;
	}
	void ReleaseFilter(Rml::CompiledFilterHandle f) override { delete (Filter*)f; }

	Rml::CompiledShaderHandle CompileShader(const Rml::String& name, const Rml::Dictionary& p) override
	{
		auto* s = new Shader;
		if (name == "linear-gradient") {
			s->fn = Shader::Linear;
			s->p = Rml::Get(p, "p0", Rml::Vector2f(0.f));
			s->v = Rml::Get(p, "p1", Rml::Vector2f(0.f)) - s->p;
		} else if (name == "radial-gradient") {
			s->fn = Shader::Radial;
			s->p = Rml::Get(p, "center", Rml::Vector2f(0.f));
			s->v = Rml::Vector2f(1.f) / Rml::Get(p, "radius", Rml::Vector2f(1.f));
		} else if (name == "conic-gradient") {
			s->fn = Shader::Conic;
			s->p = Rml::Get(p, "center", Rml::Vector2f(0.f));
			float a = Rml::Get(p, "angle", 0.f);
			s->v = {std::cos(a), std::sin(a)};
		} else {
			Rml::Log::Message(Rml::Log::LT_WARNING, "[softrender] unsupported shader '%s'", name.c_str());
			delete s; return 0;
		}
		s->repeating = Rml::Get(p, "repeating", false);
		auto it = p.find("color_stop_list");
		if (it != p.end()) {
			const Rml::ColorStopList& l = it->second.GetReference<Rml::ColorStopList>();
			for (auto& st : l) {
				s->pos.push_back(st.position.number);
				s->col.push_back({st.color.red / 255.f, st.color.green / 255.f, st.color.blue / 255.f, st.color.alpha / 255.f});
			}
		}
		if (s->pos.empty()) { delete s; return 0; }
		return (Rml::CompiledShaderHandle)s;
	}
	void RenderShader(Rml::CompiledShaderHandle s, Rml::CompiledGeometryHandle g, Rml::Vector2f tr, Rml::TextureHandle) override
	{
		Prof::T _t("RenderShader");
		DrawGeo(*(Geo*)g, tr, nullptr, (Shader*)s);
	}
	void ReleaseShader(Rml::CompiledShaderHandle s) override { delete (Shader*)s; }

private:
	struct Geo { std::vector<Rml::Vertex> v; std::vector<int> i; };
	struct Shader {
		enum Fn { Linear, Radial, Conic } fn = Linear;
		bool repeating = false;
		Rml::Vector2f p{0, 0}, v{0, 0};
		std::vector<float> pos;
		std::vector<F4> col;
		F4 Eval(Rml::Vector2f q) const
		{
			float t = 0.f;
			Rml::Vector2f V = q - p;
			if (fn == Linear)      t = (v.x * V.x + v.y * V.y) / (v.x * v.x + v.y * v.y);
			else if (fn == Radial) t = std::sqrt(v.x * V.x * v.x * V.x + v.y * V.y * v.y * V.y);
			else {
				float rx = v.x * V.x + v.y * V.y, ry = -v.y * V.x + v.x * V.y;
				t = 0.5f + std::atan2(-rx, ry) / (2.f * 3.14159265f);
			}
			if (repeating) {
				float t0 = pos.front(), t1 = pos.back(), d = t1 - t0;
				if (d > 0.f) { float m = std::fmod(t - t0, d); if (m < 0) m += d; t = t0 + m; }
			}
			return Lookup(t);
		}
		mutable std::vector<F4> lut;
		F4 Mix(float t) const
		{
			F4 c = col[0];
			for (size_t i = 1; i < col.size(); i++) {
				float e0 = pos[i - 1], e1 = pos[i], k;
				if (e1 <= e0) k = t >= e1 ? 1.f : 0.f;
				else { k = std::min(1.f, std::max(0.f, (t - e0) / (e1 - e0))); k = k * k * (3.f - 2.f * k); }
				c = {c.r + (col[i].r - c.r) * k, c.g + (col[i].g - c.g) * k, c.b + (col[i].b - c.b) * k, c.a + (col[i].a - c.a) * k};
			}
			return c;
		}
		mutable std::vector<Px> lut8; mutable uint32_t lut8Tint = 0; mutable bool lut8Ok = false;
		const Px* Lut8(int cr, int cg, int cb, int ca) const
		{
			const uint32_t key = (uint32_t)cr << 24 | (uint32_t)cg << 16 | (uint32_t)cb << 8 | (uint32_t)ca;
			if (!lut8Ok || key != lut8Tint) {
				if (lut.empty()) Lookup(pos.front());
				lut8.resize(1024);
				for (int i = 0; i < 1024; i++) {
					const F4& q = lut[i];
					lut8[i] = Px{(uint8_t)std::min(255, (int)(cr * q.r + 0.5f)), (uint8_t)std::min(255, (int)(cg * q.g + 0.5f)),
					             (uint8_t)std::min(255, (int)(cb * q.b + 0.5f)), (uint8_t)std::min(255, (int)(ca * q.a + 0.5f))};
				}
				lut8Tint = key; lut8Ok = true;
			}
			return lut8.data();
		}
		F4 Lookup(float t) const
		{
			const float t0 = pos.front(), t1 = pos.back();
			if (t1 <= t0) return Mix(t);
			if (lut.empty()) { lut.resize(1024); for (int i = 0; i < 1024; i++) lut[i] = Mix(t0 + (t1 - t0) * (float)i / 1023.f); }
			const float f = (t - t0) / (t1 - t0) * 1023.f;
			if (!(f == f)) return lut[0];
			return f <= 0.f ? lut[0] : f >= 1023.f ? lut[1023] : lut[(int)(f + 0.5f)];
		}
	};
	struct Filter {
		enum Type { Opacity, Blur, DropShadow, Mask } type = Opacity;
		float value = 1.f, sigma = 0.f;
		Rml::ColourbPremultiplied color;
		Rml::Vector2f offset{0, 0};
		Image mask;
	};

	int W, H;
	std::vector<std::unique_ptr<Image>> layers;
	std::vector<Rml::Rectanglei> used;
	std::vector<std::pair<std::unique_ptr<Image>, Rml::Rectanglei>> pool;
	std::vector<uint8_t> clip;
	bool clipOn = false, scissorOn = false, xfOn = false, dmgOn = false;
	Rml::Rectanglei scissor, dmg;
	Rml::Matrix4f xf = Rml::Matrix4f::Identity();

	static void Over(Px& d, float sr, float sg, float sb, float sa)
	{
		float ia = 1.f - sa;
		d.r = To8(sr + d.r / 255.f * ia); d.g = To8(sg + d.g / 255.f * ia);
		d.b = To8(sb + d.b / 255.f * ia); d.a = To8(sa + d.a / 255.f * ia);
	}
	Rml::Rectanglei Region() const
	{
		Rml::Rectanglei full = Rml::Rectanglei::FromPositionSize({0, 0}, {W, H});
		return scissorOn ? scissor.IntersectIfValid(full) : full;
	}
	Rml::Rectanglei Full() const { return Rml::Rectanglei::FromPositionSize({0, 0}, {W, H}); }
	static Rml::Rectanglei None() { return Rml::Rectanglei::FromPositionSize({0, 0}, {0, 0}); }
	static bool Empty(const Rml::Rectanglei& r) { return r.Width() <= 0 || r.Height() <= 0; }
	static Rml::Rectanglei Union(const Rml::Rectanglei& a, const Rml::Rectanglei& b)
	{
		if (Empty(a)) return b;
		if (Empty(b)) return a;
		return Rml::Rectanglei::FromCorners({std::min(a.Left(), b.Left()), std::min(a.Top(), b.Top())}, {std::max(a.Right(), b.Right()), std::max(a.Bottom(), b.Bottom())});
	}
	void Touch(size_t layer, const Rml::Rectanglei& r) { if (layer < used.size()) used[layer] = Union(used[layer], r); }
	static Rml::Rectanglei Isect(const Rml::Rectanglei& a, const Rml::Rectanglei& b)
	{
		const int l = std::max(a.Left(), b.Left()), t = std::max(a.Top(), b.Top());
		const int r = std::max(l, std::min(a.Right(), b.Right())), bt = std::max(t, std::min(a.Bottom(), b.Bottom()));
		return Rml::Rectanglei::FromCorners({l, t}, {r, bt});
	}
	Rml::Rectanglei RawRegion() const
	{
		return scissorOn ? scissor : Rml::Rectanglei::FromPositionSize({0, 0}, {W, H});
	}
	static Image CropPadded(const Image& s, Rml::Rectanglei r)
	{
		int w = std::min(std::max(0, r.Width()), 1 << 14), h = std::min(std::max(0, r.Height()), 1 << 14);
		Image o; o.Reset(w, h);
		int x0 = std::max(0, -r.Left()), y0 = std::max(0, -r.Top());
		int x1 = std::min(w, s.w - r.Left()), y1 = std::min(h, s.h - r.Top());
		for (int y = y0; y < y1; y++) for (int x = x0; x < x1; x++) o.At(x, y) = s.At(r.Left() + x, r.Top() + y);
		return o;
	}

	static F4 Sample(const Image& t, float u, float v)
	{
		float x = u * t.w - 0.5f, y = v * t.h - 0.5f;
		int x0 = (int)std::floor(x), y0 = (int)std::floor(y);
		float fx = x - x0, fy = y - y0;
		auto at = [&](int xx, int yy) {
			xx = std::min(t.w - 1, std::max(0, xx)); yy = std::min(t.h - 1, std::max(0, yy));
			const Px& p = t.At(xx, yy); return F4{p.r / 255.f, p.g / 255.f, p.b / 255.f, p.a / 255.f};
		};
		F4 a = at(x0, y0), b = at(x0 + 1, y0), c = at(x0, y0 + 1), d = at(x0 + 1, y0 + 1);
		auto L = [&](float A, float B, float C, float D) { return (A * (1 - fx) + B * fx) * (1 - fy) + (C * (1 - fx) + D * fx) * fy; };
		return {L(a.r, b.r, c.r, d.r), L(a.g, b.g, c.g, d.g), L(a.b, b.b, c.b, d.b), L(a.a, b.a, c.a, d.a)};
	}

	struct Tri {
		float px[3], py[3], area;
		int a, b, c, y0, y1;
		const Rml::Vertex* v[3];
	};
	bool SetupTri(const Geo& geo, size_t t, Rml::Vector2f tr, const Rml::Rectanglei& R, Tri& T) const
	{
		for (int k = 0; k < 3; k++) {
			T.v[k] = &geo.v[geo.i[t + k]];
			Rml::Vector2f q = T.v[k]->position + tr;
			if (xfOn) {
				Rml::Vector4f r = xf * Rml::Vector4f(q.x, q.y, 0.f, 1.f);
				q = {r.x / r.w, r.y / r.w};
			}
			T.px[k] = q.x; T.py[k] = q.y;
		}
		T.area = (T.px[1] - T.px[0]) * (T.py[2] - T.py[0]) - (T.py[1] - T.py[0]) * (T.px[2] - T.px[0]);
		if (std::fabs(T.area) < 1e-9f) return false;
		T.a = 0; T.b = 1; T.c = 2;
		if (T.area < 0) { std::swap(T.b, T.c); T.area = -T.area; }
		T.y0 = std::max(R.Top(), (int)std::floor(std::min({T.py[0], T.py[1], T.py[2]})));
		T.y1 = std::min(R.Bottom() - 1, (int)std::ceil(std::max({T.py[0], T.py[1], T.py[2]})));
		return T.y0 <= T.y1;
	}
	static bool RowSpan(const Tri& T, int y, const Rml::Rectanglei& R, int& xs, int& xe, float* ea, float* ec)
	{
		const float sy = y + 0.5f + 3.f / 4096.f;
		const int a = T.a, b = T.b, c = T.c;
		const float* px = T.px; const float* py = T.py;
		ea[a] = py[b] - py[c]; ec[a] = px[b] * (py[c] - sy) - px[c] * (py[b] - sy);
		ea[b] = py[c] - py[a]; ec[b] = px[c] * (py[a] - sy) - px[a] * (py[c] - sy);
		ea[c] = py[a] - py[b]; ec[c] = px[a] * (py[b] - sy) - px[b] * (py[a] - sy);
		float lo = -1e30f, hi = 1e30f;
		for (int k = 0; k < 3; k++) {
			if (std::fabs(ea[k]) < 1e-12f) { if (ec[k] < 0) return false; }
			else if (ea[k] > 0) lo = std::max(lo, -ec[k] / ea[k]);
			else                hi = std::min(hi, -ec[k] / ea[k]);
		}
		if (lo > hi) return false;
		const float off = 0.5f + 1.f / 4096.f;
		xs = std::max(R.Left(), (int)std::ceil(lo - off));
		xe = std::min(R.Right() - 1, (int)std::floor(hi - off));
		return xs <= xe;
	}

	template <class Fn>
	void ForEachSpan(const Geo& geo, Rml::Vector2f tr, const Rml::Rectanglei& R, Fn&& f)
	{
		Tri T; float ea[3], ec[3];
		for (size_t t = 0; t + 2 < geo.i.size(); t += 3) {
			if (!SetupTri(geo, t, tr, R, T)) continue;
			for (int y = T.y0; y <= T.y1; y++) { int xs, xe; if (RowSpan(T, y, R, xs, xe, ea, ec)) f(y, xs, xe); }
		}
	}

	static inline void OverB(Px& d, int sr, int sg, int sb, int sa)
	{
		if (sa == 255) { d = Px{(uint8_t)sr, (uint8_t)sg, (uint8_t)sb, 255}; return; }
		if (sa == 0 && sr == 0 && sg == 0 && sb == 0) return;
		int ia = 255 - sa;
		d.r = (uint8_t)std::min(255, sr + (d.r * ia + 127) / 255); d.g = (uint8_t)std::min(255, sg + (d.g * ia + 127) / 255);
		d.b = (uint8_t)std::min(255, sb + (d.b * ia + 127) / 255); d.a = (uint8_t)std::min(255, sa + (d.a * ia + 127) / 255);
	}

	void DrawGeo(const Geo& geo, Rml::Vector2f tr, const Image* tex, const Shader* sh)
	{
		Prof::T _t(tex ? "  draw textured" : sh ? "  draw gradient" : "  draw colour");
		if (tex && (tex->w <= 0 || tex->h <= 0 || tex->p.empty())) return;
		Image& L = *layers.back();
		Rml::Rectanglei R = Rml::Rectanglei::FromPositionSize({0, 0}, {W, H});
		if (scissorOn) R = scissor.IntersectIfValid(R);
		if (dmgOn && layers.size() == 1) R = Isect(R, dmg);
		Tri T; float ea[3], ec[3];
		int bx0 = W, by0 = H, bx1 = 0, by1 = 0;
		long nFast = 0, nSlow = 0;
		struct CountAtEnd { const Image* t; long &f, &s; ~CountAtEnd() { if (t) { if (f) Prof::Get("  tex px 1:1").calls += f; if (s) Prof::Get("  tex px filtered").calls += s; } } }
			countAtEnd{tex, nFast, nSlow};
		struct TouchAtEnd { SoftRender* s; int &x0, &y0, &x1, &y1; ~TouchAtEnd() { if (x0 < x1 && y0 < y1) s->Touch(s->layers.size() - 1, Rml::Rectanglei::FromCorners({x0, y0}, {x1, y1})); } }
			touchAtEnd{this, bx0, by0, bx1, by1};
		for (size_t t = 0; t + 2 < geo.i.size(); t += 3) {
			if (!SetupTri(geo, t, tr, R, T)) continue;
			const Rml::Vertex* const* vv = T.v;
			const bool flat = !tex && !sh && vv[0]->colour == vv[1]->colour && vv[0]->colour == vv[2]->colour;
			for (int y = T.y0; y <= T.y1; y++) {
				int xs, xe;
				if (!RowSpan(T, y, R, xs, xe, ea, ec)) continue;
				bx0 = std::min(bx0, xs); bx1 = std::max(bx1, xe + 1); by0 = std::min(by0, y); by1 = std::max(by1, y + 1);
				Px* row = &L.p[(size_t)y * W];
				const uint8_t* crow = clipOn ? &clip[(size_t)y * W] : nullptr;
				if (flat) {
					const int cr = vv[0]->colour.red, cg = vv[0]->colour.green, cb = vv[0]->colour.blue, ca = vv[0]->colour.alpha;
					if (!crow && ca == 255) { for (int x = xs; x <= xe; x++) row[x] = Px{(uint8_t)cr, (uint8_t)cg, (uint8_t)cb, 255}; continue; }
					for (int x = xs; x <= xe; x++) {
						int m = crow ? crow[x] : 255; if (!m) continue;
						if (m == 255) OverB(row[x], cr, cg, cb, ca);
						else OverB(row[x], cr * m / 255, cg * m / 255, cb * m / 255, ca * m / 255);
					}
					continue;
				}
				const float inv = 1.f / T.area;
				if (tex && !sh && vv[0]->colour == vv[1]->colour && vv[0]->colour == vv[2]->colour) {
					const int cr = vv[0]->colour.red, cg = vv[0]->colour.green, cb = vv[0]->colour.blue, ca = vv[0]->colour.alpha;
					const bool white = cr == 255 && cg == 255 && cb == 255 && ca == 255;
					const float sx0 = xs + 0.5f + 1.f / 4096.f;
					float dudx = 0, dvdx = 0, u0 = 0, v0 = 0;
					for (int k = 0; k < 3; k++) {
						dudx += ea[k] * vv[k]->tex_coord.x * inv; dvdx += ea[k] * vv[k]->tex_coord.y * inv;
						u0 += (ea[k] * sx0 + ec[k]) * inv * vv[k]->tex_coord.x; v0 += (ea[k] * sx0 + ec[k]) * inv * vv[k]->tex_coord.y;
					}
					float tx = u0 * tex->w - 0.5f, ty = v0 * tex->h - 0.5f;
					const float dtx = dudx * tex->w, dty = dvdx * tex->h;
					const int tw = tex->w, th = tex->h;
					{
						const int ix = (int)std::lround(tx), iy = (int)std::lround(ty);
						if (std::fabs(dtx - 1.f) < 1e-4f && std::fabs(dty) < 1e-4f && std::fabs(tx - ix) < 2.f / 256.f && std::fabs(ty - iy) < 2.f / 256.f
						    && iy >= 0 && iy < th && ix >= 0 && ix + (xe - xs) < tw) {
							nFast += xe - xs + 1;
							const Px* src = &tex->p[(size_t)iy * tw + ix];
							for (int x = xs; x <= xe; x++) {
								const Px s = src[x - xs];
								if (!(s.r | s.g | s.b | s.a)) continue;
								const int m = crow ? crow[x] : 255; if (!m) continue;
								int r = s.r, g = s.g, b = s.b, a = s.a;
								if (!white) { r = r * cr / 255; g = g * cg / 255; b = b * cb / 255; a = a * ca / 255; }
								if (m != 255) { r = r * m / 255; g = g * m / 255; b = b * m / 255; a = a * m / 255; }
								OverB(row[x], r, g, b, a);
							}
							continue;
						}
					}
					nSlow += xe - xs + 1;
					for (int x = xs; x <= xe; x++, tx += dtx, ty += dty) {
						const int m = crow ? crow[x] : 255; if (!m) continue;
						int x0 = (int)std::floor(tx), y0 = (int)std::floor(ty);
						const int fx = (int)((tx - x0) * 256.f), fy = (int)((ty - y0) * 256.f);
						int r, g, b, a;
						auto at = [&](int xx, int yy) -> const Px& { return tex->p[(size_t)std::min(th - 1, std::max(0, yy)) * tw + std::min(tw - 1, std::max(0, xx))]; };
						if (fx < 2 && fy < 2) { const Px& p = at(x0, y0); r = p.r; g = p.g; b = p.b; a = p.a; }
						else {
							const Px &p00 = at(x0, y0), &p10 = at(x0 + 1, y0), &p01 = at(x0, y0 + 1), &p11 = at(x0 + 1, y0 + 1);
							const int w00 = (256 - fx) * (256 - fy), w10 = fx * (256 - fy), w01 = (256 - fx) * fy, w11 = fx * fy;
							r = (p00.r * w00 + p10.r * w10 + p01.r * w01 + p11.r * w11) >> 16; g = (p00.g * w00 + p10.g * w10 + p01.g * w01 + p11.g * w11) >> 16;
							b = (p00.b * w00 + p10.b * w10 + p01.b * w01 + p11.b * w11) >> 16; a = (p00.a * w00 + p10.a * w10 + p01.a * w01 + p11.a * w11) >> 16;
						}
						if (!white) { r = r * cr / 255; g = g * cg / 255; b = b * cb / 255; a = a * ca / 255; }
						if (m != 255) { r = r * m / 255; g = g * m / 255; b = b * m / 255; a = a * m / 255; }
						OverB(row[x], r, g, b, a);
					}
					continue;
				}
				if (sh && !tex && sh->fn == Shader::Linear && !sh->repeating && sh->pos.back() > sh->pos.front()
				    && vv[0]->colour == vv[1]->colour && vv[0]->colour == vv[2]->colour) {
					const float den = sh->v.x * sh->v.x + sh->v.y * sh->v.y;
					if (den > 0.f) {
						const float cr = vv[0]->colour.red, cg = vv[0]->colour.green, cb = vv[0]->colour.blue, ca = vv[0]->colour.alpha;
						const float sx0 = xs + 0.5f + 1.f / 4096.f;
						float dudx = 0, dvdx = 0, u0 = 0, v0 = 0;
						for (int k = 0; k < 3; k++) {
							dudx += ea[k] * vv[k]->tex_coord.x * inv; dvdx += ea[k] * vv[k]->tex_coord.y * inv;
							u0 += (ea[k] * sx0 + ec[k]) * inv * vv[k]->tex_coord.x; v0 += (ea[k] * sx0 + ec[k]) * inv * vv[k]->tex_coord.y;
						}
						sh->Lookup(sh->pos.front());
						const float t0 = sh->pos.front(), sc = 1023.f / (sh->pos.back() - t0);
						float fi = ((sh->v.x * (u0 - sh->p.x) + sh->v.y * (v0 - sh->p.y)) / den - t0) * sc;
						const float dfi = (sh->v.x * dudx + sh->v.y * dvdx) / den * sc;
						if (!(fi == fi) || !(dfi == dfi)) { fi = 0.f; }
						const Px* l8 = sh->Lut8((int)cr, (int)cg, (int)cb, (int)ca);
						if (std::fabs(dfi) * (xe - xs + 1) < 0.5f) {
							const float fm = fi + dfi * 0.5f * (xe - xs);
							const Px c = l8[fm <= 0.f ? 0 : fm >= 1023.f ? 1023 : (int)(fm + 0.5f)];
							if (!crow && c.a == 255) { for (int x = xs; x <= xe; x++) row[x] = c; continue; }
							for (int x = xs; x <= xe; x++) {
								const int m = crow ? crow[x] : 255; if (!m) continue;
								if (m == 255) OverB(row[x], c.r, c.g, c.b, c.a); else OverB(row[x], c.r * m / 255, c.g * m / 255, c.b * m / 255, c.a * m / 255);
							}
							continue;
						}
						int64_t f = (int64_t)std::llround((double)std::max(-1e6f, std::min(1e6f, fi)) * 65536.0);
						const int64_t df = (int64_t)std::llround((double)dfi * 65536.0);
						for (int x = xs; x <= xe; x++, f += df) {
							const Px c = l8[f <= 0 ? 0 : f >= ((int64_t)1023 << 16) ? 1023 : (int)((f + 32768) >> 16)];
							if (!crow) { if (c.a == 255) row[x] = c; else OverB(row[x], c.r, c.g, c.b, c.a); continue; }
							const int m = crow[x]; if (!m) continue;
							if (m == 255) OverB(row[x], c.r, c.g, c.b, c.a); else OverB(row[x], c.r * m / 255, c.g * m / 255, c.b * m / 255, c.a * m / 255);
						}
						continue;
					}
				}
				if (sh && !tex && sh->fn == Shader::Radial && !sh->repeating && sh->pos.back() > sh->pos.front()
				    && vv[0]->colour == vv[1]->colour && vv[0]->colour == vv[2]->colour) {
					const float cr = vv[0]->colour.red, cg = vv[0]->colour.green, cb = vv[0]->colour.blue, ca = vv[0]->colour.alpha;
					const float sx0 = xs + 0.5f + 1.f / 4096.f;
					float dudx = 0, dvdx = 0, u = 0, v = 0;
					for (int k = 0; k < 3; k++) {
						dudx += ea[k] * vv[k]->tex_coord.x * inv; dvdx += ea[k] * vv[k]->tex_coord.y * inv;
						u += (ea[k] * sx0 + ec[k]) * inv * vv[k]->tex_coord.x; v += (ea[k] * sx0 + ec[k]) * inv * vv[k]->tex_coord.y;
					}
					const Px* l8 = sh->Lut8((int)cr, (int)cg, (int)cb, (int)ca);
					const float t0 = sh->pos.front(), t1 = sh->pos.back(), sc = 1023.f / (t1 - t0);
					int i0 = 0, i1 = xe - xs;
					if (!(l8[1023].r | l8[1023].g | l8[1023].b | l8[1023].a)) {
						const double X0 = sh->v.x * (u - sh->p.x), dX = sh->v.x * dudx, Y0 = sh->v.y * (v - sh->p.y), dY = sh->v.y * dvdx;
						const double A = dX * dX + dY * dY, B = 2.0 * (X0 * dX + Y0 * dY), C = X0 * X0 + Y0 * Y0 - (double)t1 * t1;
						if (A < 1e-20) { if (C >= 0) continue; }
						else {
							const double disc = B * B - 4.0 * A * C;
							if (disc < 0) continue;
							const double sq = std::sqrt(disc);
							const double r0 = std::max(-2.0, (-B - sq) / (2.0 * A)), r1 = std::min((double)(xe - xs) + 2.0, (-B + sq) / (2.0 * A));
							i0 = std::max(i0, (int)std::floor(r0) - 1); i1 = std::min(i1, (int)std::ceil(r1) + 1);
							if (i0 > i1) continue;
						}
						u += dudx * i0; v += dvdx * i0;
					}
					for (int x = xs + i0; x <= xs + i1; x++, u += dudx, v += dvdx) {
						const int m = crow ? crow[x] : 255; if (!m) continue;
						const float X = sh->v.x * (u - sh->p.x), Y = sh->v.y * (v - sh->p.y);
						const float fi = (std::sqrt(X * X + Y * Y) - t0) * sc;
						const Px c = l8[!(fi > 0.f) ? 0 : fi >= 1023.f ? 1023 : (int)(fi + 0.5f)];
						if (m == 255) OverB(row[x], c.r, c.g, c.b, c.a); else OverB(row[x], c.r * m / 255, c.g * m / 255, c.b * m / 255, c.a * m / 255);
					}
					continue;
				}
				for (int x = xs; x <= xe; x++) {
					if (crow && !crow[x]) continue;
					const float sx = x + 0.5f + 1.f / 4096.f;
					const float w0 = (ea[0] * sx + ec[0]) * inv, w1 = (ea[1] * sx + ec[1]) * inv, w2 = (ea[2] * sx + ec[2]) * inv;
					F4 col{
						w0 * vv[0]->colour.red + w1 * vv[1]->colour.red + w2 * vv[2]->colour.red,
						w0 * vv[0]->colour.green + w1 * vv[1]->colour.green + w2 * vv[2]->colour.green,
						w0 * vv[0]->colour.blue + w1 * vv[1]->colour.blue + w2 * vv[2]->colour.blue,
						w0 * vv[0]->colour.alpha + w1 * vv[1]->colour.alpha + w2 * vv[2]->colour.alpha};
					const float k = 1.f / 255.f; col.r *= k; col.g *= k; col.b *= k; col.a *= k;
					const float u = w0 * vv[0]->tex_coord.x + w1 * vv[1]->tex_coord.x + w2 * vv[2]->tex_coord.x;
					const float v = w0 * vv[0]->tex_coord.y + w1 * vv[1]->tex_coord.y + w2 * vv[2]->tex_coord.y;
					if (tex) { F4 q = Sample(*tex, u, v); col = {col.r * q.r, col.g * q.g, col.b * q.b, col.a * q.a}; }
					if (sh)  { F4 q = sh->Eval({u, v});   col = {col.r * q.r, col.g * q.g, col.b * q.b, col.a * q.a}; }
					if (crow) { float m = crow[x] * k; col = {col.r * m, col.g * m, col.b * m, col.a * m}; }
					OverB(row[x], (int)(col.r * 255.f + 0.5f), (int)(col.g * 255.f + 0.5f), (int)(col.b * 255.f + 0.5f), (int)(col.a * 255.f + 0.5f));
				}
			}
		}
	}

	static void BoxPass(const float* src, float* dst, int w, int h, int r, bool horiz)
	{
		const int len = horiz ? w : h, lines = horiz ? h : w;
		const size_t step = horiz ? 4 : (size_t)w * 4, lineStep = horiz ? (size_t)w * 4 : 4;
		const float inv = 1.f / (2 * r + 1);
		for (int l = 0; l < lines; l++) {
			const float* s = src + l * lineStep; float* d = dst + l * lineStep;
			float acc[4] = {0, 0, 0, 0};
			for (int i = 0; i <= r && i < len; i++) for (int c = 0; c < 4; c++) acc[c] += s[i * step + c];
			for (int i = 0; i < len; i++) {
				for (int c = 0; c < 4; c++) d[i * step + c] = acc[c] * inv;
				const int add = i + r + 1, rem = i - r;
				if (add < len) for (int c = 0; c < 4; c++) acc[c] += s[add * step + c];
				if (rem >= 0)  for (int c = 0; c < 4; c++) acc[c] -= s[rem * step + c];
			}
		}
	}
	static void BoxBlur3(std::vector<float>& a, int w, int h, float sigma)
	{
		if (sigma < 0.5f) return;
		const int n = 3;
		float wIdeal = std::sqrt(12.f * sigma * sigma / n + 1.f);
		int wl = (int)std::floor(wIdeal); if (wl % 2 == 0) wl--;
		const int wu = wl + 2;
		const int m = (int)std::lround((12.f * sigma * sigma - n * wl * wl - 4.f * n * wl - 3.f * n) / (-4.f * wl - 4.f));
		std::vector<float> b(a.size());
		for (int k = 0; k < n; k++) {
			const int r = ((k < m ? wl : wu) - 1) / 2;
			BoxPass(a.data(), b.data(), w, h, r, true);
			BoxPass(b.data(), a.data(), w, h, r, false);
		}
	}
	static int BlurFactor(float sigma) { return std::max(1, std::min(16, (int)(sigma / 3.f))); }

	void BlurComposite(const Image& S, const Rml::Rectanglei& su, const Rml::Rectanglei& r, float sigma, size_t dst)
	{
		Prof::T _t("Blur");
		const int d = BlurFactor(sigma);
		const int rw = std::max(0, r.Width()), rh = std::max(0, r.Height());
		if (!rw || !rh) return;
		const int sw = (rw + d - 1) / d, sh = (rh + d - 1) / d;
		std::vector<uint32_t> sum((size_t)sw * sh * 4, 0);
		const Rml::Rectanglei rd = Isect(Isect(r, su), Rml::Rectanglei::FromPositionSize({0, 0}, {S.w, S.h}));
		for (int y = rd.Top(); y < rd.Bottom(); y++) {
			const Px* row = &S.p[(size_t)y * S.w];
			uint32_t* srow = &sum[(size_t)((y - r.Top()) / d) * sw * 4];
			for (int x = rd.Left(); x < rd.Right(); x++) {
				const Px p = row[x];
				if (!(p.r | p.g | p.b | p.a)) continue;
				uint32_t* q = srow + (size_t)((x - r.Left()) / d) * 4;
				q[0] += p.r; q[1] += p.g; q[2] += p.b; q[3] += p.a;
			}
		}
		std::vector<float> a(sum.size());
		const float inv = 1.f / (d * d);
		for (size_t i = 0; i < sum.size(); i++) a[i] = sum[i] * inv;
		BoxBlur3(a, sw, sh, std::sqrt(std::max(0.f, sigma * sigma - (d * d - 1) / 12.f)) / d);
		std::vector<uint32_t> q((size_t)sw * sh);
		for (size_t i = 0; i < q.size(); i++) {
			const Px p{To8(a[i * 4] / 255.f), To8(a[i * 4 + 1] / 255.f), To8(a[i * 4 + 2] / 255.f), To8(a[i * 4 + 3] / 255.f)};
			memcpy(&q[i], &p, 4);
		}
		Image& D = *layers[dst];
		Rml::Rectanglei out = Isect(Isect(r, Full()), Rml::Rectanglei::FromPositionSize({0, 0}, {D.w, D.h}));
		if (dmgOn && dst == 0) out = Isect(out, dmg);
		if (Empty(out)) return;
		Touch(dst, out);
		const int ow = out.Width();
		std::vector<int> xa(ow), xb(ow), wx(ow);
		for (int i = 0; i < ow; i++) {
			const float fx = (out.Left() + i - r.Left() + 0.5f) / d - 0.5f; const int x0 = (int)std::floor(fx);
			xa[i] = std::max(0, std::min(sw - 1, x0)); xb[i] = std::max(0, std::min(sw - 1, x0 + 1)); wx[i] = (int)((fx - x0) * 256.f + 0.5f);
		}
		for (int y = out.Top(); y < out.Bottom(); y++) {
			const float fy = (y - r.Top() + 0.5f) / d - 0.5f; const int y0 = (int)std::floor(fy);
			const int wy = (int)((fy - y0) * 256.f + 0.5f);
			const uint32_t* ra = &q[(size_t)std::max(0, std::min(sh - 1, y0)) * sw];
			const uint32_t* rb = &q[(size_t)std::max(0, std::min(sh - 1, y0 + 1)) * sw];
			Px* drow = &D.p[(size_t)y * D.w];
			const uint8_t* crow = clipOn ? &clip[(size_t)y * W] : nullptr;
			for (int i = 0; i < ow; i++) {
				const int x = out.Left() + i;
				const uint32_t v00 = ra[xa[i]], v10 = ra[xb[i]], v01 = rb[xa[i]], v11 = rb[xb[i]];
				int cr, cg, cb, ca;
				if (v00 == v10 && v00 == v01 && v00 == v11) {
					if (!v00) continue;
					Px p; memcpy(&p, &v00, 4); cr = p.r; cg = p.g; cb = p.b; ca = p.a;
				} else {
					Px p00, p10, p01, p11; memcpy(&p00, &v00, 4); memcpy(&p10, &v10, 4); memcpy(&p01, &v01, 4); memcpy(&p11, &v11, 4);
					const int w11 = wx[i] * wy, w10 = wx[i] * (256 - wy), w01 = (256 - wx[i]) * wy, w00 = (256 - wx[i]) * (256 - wy);
					cr = (p00.r * w00 + p10.r * w10 + p01.r * w01 + p11.r * w11 + 32768) >> 16;
					cg = (p00.g * w00 + p10.g * w10 + p01.g * w01 + p11.g * w11 + 32768) >> 16;
					cb = (p00.b * w00 + p10.b * w10 + p01.b * w01 + p11.b * w11 + 32768) >> 16;
					ca = (p00.a * w00 + p10.a * w10 + p01.a * w01 + p11.a * w11 + 32768) >> 16;
				}
				const int m = crow ? crow[x] : 255; if (!m) continue;
				if (m == 255) OverB(drow[x], cr, cg, cb, ca);
				else OverB(drow[x], cr * m / 255, cg * m / 255, cb * m / 255, ca * m / 255);
			}
		}
	}

	static void Blur(Image& im, float sigma)
	{
		Prof::T _t("Blur");
		if (sigma < 0.5f || im.w == 0 || im.h == 0) return;
		const int d = BlurFactor(sigma);
		if (d == 1) {
			std::vector<float> a((size_t)im.w * im.h * 4);
			for (size_t i = 0; i < (size_t)im.w * im.h; i++) { a[i * 4] = im.p[i].r; a[i * 4 + 1] = im.p[i].g; a[i * 4 + 2] = im.p[i].b; a[i * 4 + 3] = im.p[i].a; }
			BoxBlur3(a, im.w, im.h, sigma);
			for (size_t i = 0; i < (size_t)im.w * im.h; i++)
				im.p[i] = Px{To8(a[i * 4] / 255.f), To8(a[i * 4 + 1] / 255.f), To8(a[i * 4 + 2] / 255.f), To8(a[i * 4 + 3] / 255.f)};
			return;
		}
		const int sw = (im.w + d - 1) / d, sh = (im.h + d - 1) / d;
		std::vector<float> a((size_t)sw * sh * 4, 0.f);
		for (int y = 0; y < im.h; y++) {
			const Px* row = &im.p[(size_t)y * im.w];
			float* dst = &a[(size_t)(y / d) * sw * 4];
			for (int x = 0; x < im.w; x++) { float* q = dst + (x / d) * 4; q[0] += row[x].r; q[1] += row[x].g; q[2] += row[x].b; q[3] += row[x].a; }
		}
		const float inv = 1.f / (d * d);
		for (float& v : a) v *= inv;
		BoxBlur3(a, sw, sh, std::sqrt(std::max(0.f, sigma * sigma - (d * d - 1) / 12.f)) / d);
		std::vector<int> xa(im.w), xb(im.w); std::vector<float> xw(im.w);
		for (int x = 0; x < im.w; x++) {
			const float fx = (x + 0.5f) / d - 0.5f; const int x0 = (int)std::floor(fx);
			xa[x] = std::max(0, std::min(sw - 1, x0)) * 4; xb[x] = std::max(0, std::min(sw - 1, x0 + 1)) * 4; xw[x] = fx - x0;
		}
		for (int y = 0; y < im.h; y++) {
			const float fy = (y + 0.5f) / d - 0.5f; const int y0 = (int)std::floor(fy); const float wy = fy - y0;
			const float* ra = &a[(size_t)std::max(0, std::min(sh - 1, y0)) * sw * 4];
			const float* rb = &a[(size_t)std::max(0, std::min(sh - 1, y0 + 1)) * sw * 4];
			Px* out = &im.p[(size_t)y * im.w];
			for (int x = 0; x < im.w; x++) {
				const float wx = xw[x];
				float c[4];
				for (int k = 0; k < 4; k++) {
					const float top = ra[xa[x] + k] + (ra[xb[x] + k] - ra[xa[x] + k]) * wx;
					const float bot = rb[xa[x] + k] + (rb[xb[x] + k] - rb[xa[x] + k]) * wx;
					c[k] = top + (bot - top) * wy;
				}
				out[x] = Px{To8(c[0] / 255.f), To8(c[1] / 255.f), To8(c[2] / 255.f), To8(c[3] / 255.f)};
			}
		}
	}

	void ApplyFilter(const Filter& f, Image& im)
	{
		switch (f.type) {
		case Filter::Opacity:
			for (auto& p : im.p) { p.r = To8(p.r / 255.f * f.value); p.g = To8(p.g / 255.f * f.value); p.b = To8(p.b / 255.f * f.value); p.a = To8(p.a / 255.f * f.value); }
			break;
		case Filter::Blur: Blur(im, f.sigma); break;
		case Filter::DropShadow: {
			Image sh; sh.Reset(im.w, im.h);
			int ox = (int)std::lround(f.offset.x), oy = (int)std::lround(f.offset.y);
			float cr = f.color.red / 255.f, cg = f.color.green / 255.f, cb = f.color.blue / 255.f, ca = f.color.alpha / 255.f;
			for (int y = 0; y < im.h; y++) for (int x = 0; x < im.w; x++) {
				int sx = x - ox, sy = y - oy;
				if (sx < 0 || sy < 0 || sx >= im.w || sy >= im.h) continue;
				float a = im.At(sx, sy).a / 255.f;
				sh.At(x, y) = Px{To8(a * cr), To8(a * cg), To8(a * cb), To8(a * ca)};
			}
			Blur(sh, f.sigma);
			for (int y = 0; y < im.h; y++) for (int x = 0; x < im.w; x++) {
				const Px& s = im.At(x, y);
				Px d = sh.At(x, y);
				Over(d, s.r / 255.f, s.g / 255.f, s.b / 255.f, s.a / 255.f);
				im.At(x, y) = d;
			}
			break;
		}
		case Filter::Mask:
			for (int y = 0; y < im.h && y < f.mask.h; y++) for (int x = 0; x < im.w && x < f.mask.w; x++) {
				float m = f.mask.At(x, y).a / 255.f; Px& p = im.At(x, y);
				p.r = To8(p.r / 255.f * m); p.g = To8(p.g / 255.f * m); p.b = To8(p.b / 255.f * m); p.a = To8(p.a / 255.f * m);
			}
			break;
		}
	}
};
