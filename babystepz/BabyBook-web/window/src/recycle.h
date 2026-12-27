#pragma once
#include "store.h"
#include <shellapi.h>
#include <shobjidl.h>
#include <wrl.h>

class OnlyRecycle : public Microsoft::WRL::RuntimeClass<Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>, IFileOperationProgressSink> {
	HRESULT __stdcall StartOperations() override { return S_OK; }
	HRESULT __stdcall FinishOperations(HRESULT) override { return S_OK; }
	HRESULT __stdcall PreRenameItem(DWORD, IShellItem *, LPCWSTR) override { return S_OK; }
	HRESULT __stdcall PostRenameItem(DWORD, IShellItem *, LPCWSTR, HRESULT, IShellItem *) override { return S_OK; }
	HRESULT __stdcall PreMoveItem(DWORD, IShellItem *, IShellItem *, LPCWSTR) override { return S_OK; }
	HRESULT __stdcall PostMoveItem(DWORD, IShellItem *, IShellItem *, LPCWSTR, HRESULT, IShellItem *) override { return S_OK; }
	HRESULT __stdcall PreCopyItem(DWORD, IShellItem *, IShellItem *, LPCWSTR) override { return S_OK; }
	HRESULT __stdcall PostCopyItem(DWORD, IShellItem *, IShellItem *, LPCWSTR, HRESULT, IShellItem *) override { return S_OK; }
	HRESULT __stdcall PreDeleteItem(DWORD flags, IShellItem *) override { return flags & TSF_DELETE_RECYCLE_IF_POSSIBLE ? S_OK : E_ABORT; }
	HRESULT __stdcall PostDeleteItem(DWORD, IShellItem *, HRESULT, IShellItem *) override { return S_OK; }
	HRESULT __stdcall PreNewItem(DWORD, IShellItem *, LPCWSTR) override { return S_OK; }
	HRESULT __stdcall PostNewItem(DWORD, IShellItem *, LPCWSTR, LPCWSTR, DWORD, HRESULT, IShellItem *) override { return S_OK; }
	HRESULT __stdcall UpdateProgress(UINT, UINT) override { return S_OK; }
	HRESULT __stdcall ResetTimer() override { return S_OK; }
	HRESULT __stdcall PauseTimer() override { return S_OK; }
	HRESULT __stdcall ResumeTimer() override { return S_OK; }
};

static HRESULT to_recycle_bin(const std::vector<std::wstring> &paths)
{
	using Microsoft::WRL::ComPtr;
	ComPtr<IFileOperation> op; HRESULT hr = CoCreateInstance(CLSID_FileOperation, NULL, CLSCTX_ALL, IID_PPV_ARGS(&op));
	if (FAILED(hr)) return hr;
	auto only = Microsoft::WRL::Make<OnlyRecycle>();
	hr = op->SetOperationFlags(FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_SILENT | FOF_NOERRORUI | FOFX_RECYCLEONDELETE);
	if (FAILED(hr)) return hr;
	for (const auto &p : paths) {
		ComPtr<IShellItem> item;
		if (SUCCEEDED(SHCreateItemFromParsingName(p.c_str(), NULL, IID_PPV_ARGS(&item)))) op->DeleteItem(item.Get(), only.Get());
	}
	return op->PerformOperations();
}

static int empty_deleted(const std::wstring &root, int &stayed)
{
	std::wstring trash = root + L"\\" + SECTIONS[1] + L"\\" + TRASH; int went = 0;
	std::vector<std::wstring> loose, bins;
	stayed = 0;
	if (!is_dir(trash)) return 0;
	names_in(trash, loose, bins);
	std::sort(bins.rbegin(), bins.rend());
	for (const auto &b : bins) {
		std::wstring bin = trash + L"\\" + b; std::vector<std::wstring> files, slots, at, made, homes; std::string text; std::map<std::wstring, std::wstring> where;
		names_in(bin, files, slots);
		read_file(bin + L"\\where.txt", text);
		std::wstring w = wide(text, CP_UTF8);
		for (size_t i = 0; i < w.size();) {
			size_t end = w.find(L"\r\n", i), tab = w.find(L'\t', i);
			if (end == std::wstring::npos) break;
			if (tab < end) where[w.substr(i, tab - i)] = safe_path(root, w.substr(tab + 1, end - tab - 1));
			i = end + 2;
		}
		for (const auto &slot : slots) {
			std::vector<std::wstring> in, dirs;
			names_in(bin + L"\\" + slot, in, dirs);
			for (size_t i = 0; i < in.size() + dirs.size(); i++) {
				bool dir = i >= in.size(); std::wstring name = dir ? dirs[i - in.size()] : in[i], from = bin + L"\\" + slot + L"\\" + name, to = where[slot];
				if (to.empty()) to = root + L"\\" + SECTIONS[1] + L"\\" + name;
				std::wstring ext = dir ? L"" : ext_of(to), stem = to.substr(0, to.size() - ext.size());
				for (int n = 2; exists(to); n++) to = stem + L" (" + std::to_wstring(n) + L")" + ext;
				try { make_dirs(dir_of(to), &made); } catch (DiskError) { stayed++; continue; }
				if (rename_path(from, to)) { homes.push_back(to); at.push_back(from); } else stayed++;
			}
		}
		HRESULT hr = homes.empty() ? S_OK : to_recycle_bin(homes);
		for (size_t i = 0; i < homes.size(); i++) {
			if (!exists(homes[i])) { went++; continue; }
			stayed++;
			wchar_t code[16]; swprintf_s(code, L"0x%08lX", (unsigned long)hr);
			note(L"Windows did not recycle " + homes[i] + L" (" + code + L"): it stays in BabyPix\\.deleted");
			rename_path(homes[i], at[i]);
		}
		for (size_t i = made.size(); i--;) RemoveDirectoryW(lp(made[i]).c_str());
		drop_bin(bin);
	}
	return went;
}
