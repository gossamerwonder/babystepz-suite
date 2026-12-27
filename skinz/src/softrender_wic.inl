#include <wincodec.h>
#include <stdio.h>

static std::string g_fileRoot;
static std::string rooted(const std::string& p)
{
	bool abs = p.size() > 1 && (p[1] == ':' || p[0] == '/' || p[0] == '\\');
	return (abs || g_fileRoot.empty()) ? p : g_fileRoot + "/" + p;
}

static IWICImagingFactory* wic_factory(void)
{
	HRESULT hri = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
	(void)hri;
	IWICImagingFactory* f = nullptr;
	if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f)))) return nullptr;
	return f;
}

static Image* wic_frame_to_image(IWICImagingFactory* f, IWICBitmapDecoder* dec)
{
	IWICBitmapFrameDecode* fr = nullptr; IWICFormatConverter* cv = nullptr;
	Image* out = nullptr;
	if (SUCCEEDED(dec->GetFrame(0, &fr)) && SUCCEEDED(f->CreateFormatConverter(&cv)) &&
		SUCCEEDED(cv->Initialize(fr, GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom))) {
		UINT W = 0, H = 0; cv->GetSize(&W, &H);
		std::vector<uint8_t> buf((size_t)W * H * 4);
		if (W && H && SUCCEEDED(cv->CopyPixels(nullptr, W * 4, (UINT)buf.size(), buf.data()))) {
			out = new Image; out->w = (int)W; out->h = (int)H; out->p.resize((size_t)W * H);
			for (size_t i = 0; i < (size_t)W * H; i++) out->p[i] = Px{buf[i * 4 + 2], buf[i * 4 + 1], buf[i * 4 + 0], buf[i * 4 + 3]};
		}
	}
	if (cv) cv->Release(); if (fr) fr->Release();
	return out;
}

static Image* wic_decode_memory(const void* data, size_t n)
{
	IWICImagingFactory* f = wic_factory();
	if (!f) return nullptr;
	IWICStream* st = nullptr; IWICBitmapDecoder* dec = nullptr; Image* out = nullptr;
	if (SUCCEEDED(f->CreateStream(&st)) && SUCCEEDED(st->InitializeFromMemory((BYTE*)data, (DWORD)n)) &&
		SUCCEEDED(f->CreateDecoderFromStream(st, nullptr, WICDecodeMetadataCacheOnDemand, &dec)))
		out = wic_frame_to_image(f, dec);
	if (dec) dec->Release(); if (st) st->Release(); f->Release();
	return out;
}

static Image* menu_bitmap_image(const std::string& src)
{
	const size_t at = src.rfind(':');
	void* h = nullptr;
	if (at == std::string::npos || sscanf(src.c_str() + at + 1, "%p", &h) != 1 || GetObjectType((HGDIOBJ)h) != OBJ_BITMAP) return nullptr;
	BITMAP bm{};
	if (!GetObjectA((HBITMAP)h, sizeof(bm), &bm) || bm.bmWidth <= 0 || bm.bmHeight == 0 || bm.bmWidth > 4096 || abs(bm.bmHeight) > 4096) return nullptr;
	const int W = bm.bmWidth, H = abs(bm.bmHeight);
	BITMAPINFO bi{}; bi.bmiHeader.biSize = sizeof(bi.bmiHeader); bi.bmiHeader.biWidth = W; bi.bmiHeader.biHeight = -H; bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32;
	std::vector<unsigned> px((size_t)W * H);
	HDC dc = GetDC(nullptr);
	const int got = GetDIBits(dc, (HBITMAP)h, 0, (UINT)H, px.data(), &bi, DIB_RGB_COLORS);
	ReleaseDC(nullptr, dc);
	if (got != H) return nullptr;
	bool alpha = false;
	if (bm.bmBitsPixel == 32) for (unsigned v : px) alpha = alpha || (v >> 24);
	Image* out = new Image; out->w = W; out->h = H; out->p.resize(px.size());
	for (size_t i = 0; i < px.size(); i++) { const unsigned v = px[i]; out->p[i] = Px{(uint8_t)(v >> 16), (uint8_t)(v >> 8), (uint8_t)v, alpha ? (uint8_t)(v >> 24) : (uint8_t)255}; }
	return out;
}

Rml::TextureHandle SoftRender::LoadTexture(Rml::Vector2i& dim, const Rml::String& src_)
{
	if (src_.compare(0, 10, "skinzmenu:") == 0) {
		Image* out = menu_bitmap_image(src_);
		if (out) dim = {out->w, out->h};
		else Rml::Log::Message(Rml::Log::LT_ERROR, "[softrender] a menu line's picture could not be read ('%s')", src_.c_str());
		return (Rml::TextureHandle)out;
	}
	const std::string src = rooted(src_);
	IWICImagingFactory* f = wic_factory();
	if (!f) {
		Rml::Log::Message(Rml::Log::LT_ERROR, "[softrender] WIC factory unavailable for '%s'", src.c_str());
		return 0;
	}
	std::wstring w(src.begin(), src.end());
	IWICBitmapDecoder* dec = nullptr;
	Image* out = nullptr;
	if (SUCCEEDED(f->CreateDecoderFromFilename(w.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &dec)))
		out = wic_frame_to_image(f, dec);
	if (dec) dec->Release(); f->Release();
	if (out) dim = {out->w, out->h};
	else Rml::Log::Message(Rml::Log::LT_ERROR, "[softrender] failed to load image '%s'", src.c_str());
	return (Rml::TextureHandle)out;
}
