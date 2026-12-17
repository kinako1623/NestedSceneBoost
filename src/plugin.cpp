#include <string>

#include "finder.h"
#include "gpu_image.h"
#include "log.h"
#include "plugin2.h"
#include "settings.h"

namespace nsb {
bool installSceneHooks(const Found& found);
void logFallbacks();
}

EXTERN_C __declspec(dllexport) DWORD RequiredVersion() { return 2003300; }

EXTERN_C __declspec(dllexport) void InitializeLogger(LOG_HANDLE* handle) { nsb::logger = handle; }

static std::wstring install() {
	auto img = nsb::Image::fromModule(GetModuleHandleW(nullptr));
	if (!img) return L"exe";
	std::vector<nsb::Step> steps;
	auto found = nsb::findScene(*img, steps);
	wchar_t failAt[64] = L"";
	GetEnvironmentVariableW(L"NSB_FAIL_AT", failAt, 64);
	for (auto& s : steps) {
		const bool forced = s.name == failAt;
		nsb::log(L"NestedSceneBoost: %ls %ls  %ls", s.ok && !forced ? L"成功" : L"失敗", s.name.c_str(),
			forced ? L"NSB_FAIL_AT で失敗とみなす" : s.detail.c_str());
		if (!s.ok || forced) return s.name;
	}
	if (!found) return L"探索";
	return nsb::installSceneHooks(*found) ? L"" : L"差し替え";
}

EXTERN_C __declspec(dllexport) bool InitializePlugin(DWORD) {
	HMODULE self;
	GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_PIN | GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
		reinterpret_cast<LPCWSTR>(&RequiredVersion), &self);
	auto failed = install();
	if (failed.empty()) nsb::log(L"NestedSceneBoost: 有効");
	else nsb::log(L"NestedSceneBoost: 無効（%ls）", failed.c_str());
	return true;
}

EXTERN_C __declspec(dllexport) void UninitializePlugin() { nsb::logFallbacks(); }

static INT_PTR CALLBACK settingsDialog(HWND dlg, UINT message, WPARAM wp, LPARAM) {
	if (message == WM_INITDIALOG) {
		auto bytes = nsb::cacheLimitBytes(nsb::cacheIniPath(), false);
		int mode = !bytes ? IDC_AUTO_LIMIT : *bytes ? IDC_CUSTOM_LIMIT : IDC_NO_CACHE;
		CheckRadioButton(dlg, IDC_AUTO_LIMIT, IDC_NO_CACHE, mode);
		SendDlgItemMessageW(dlg, IDC_LIMIT_MB, EM_SETLIMITTEXT, 10, 0);
		SetDlgItemInt(dlg, IDC_LIMIT_MB, mode == IDC_CUSTOM_LIMIT ? UINT(*bytes >> 20) : 256, FALSE);
		EnableWindow(GetDlgItem(dlg, IDC_LIMIT_MB), mode == IDC_CUSTOM_LIMIT);
		if (GetEnvironmentVariableW(L"NSB_VRAM_LIMIT_MB", nullptr, 0))
			SetDlgItemTextW(dlg, IDC_HELP_TEXT, L"環境変数 NSB_VRAM_LIMIT_MB が設定されている間は、保存した値より環境変数が優先されます。");
		return TRUE;
	}
	if (message != WM_COMMAND) return FALSE;
	int id = LOWORD(wp);
	if (id >= IDC_AUTO_LIMIT && id <= IDC_NO_CACHE) {
		EnableWindow(GetDlgItem(dlg, IDC_LIMIT_MB), id == IDC_CUSTOM_LIMIT);
		return TRUE;
	}
	if (id == IDOK) {
		std::optional<unsigned> limit;
		if (IsDlgButtonChecked(dlg, IDC_NO_CACHE)) limit = 0;
		if (IsDlgButtonChecked(dlg, IDC_CUSTOM_LIMIT)) {
			BOOL valid = FALSE;
			limit = GetDlgItemInt(dlg, IDC_LIMIT_MB, &valid, FALSE);
			if (!valid || !*limit) {
				MessageBoxW(dlg, L"上限には1以上の整数を入力してください。", L"NestedSceneBoost", MB_ICONWARNING);
				SetFocus(GetDlgItem(dlg, IDC_LIMIT_MB));
				return TRUE;
			}
		}
		if (!nsb::saveCacheLimit(limit)) {
			MessageBoxW(dlg, L"設定を保存できません。プラグインのフォルダーへの書き込み権限を確認してください。",
				L"NestedSceneBoost", MB_ICONERROR);
			return TRUE;
		}
	}
	if (id != IDOK && id != IDCANCEL) return FALSE;
	EndDialog(dlg, id);
	return TRUE;
}

static void showSettings(HWND owner, HINSTANCE module) {
	if (DialogBoxW(module, MAKEINTRESOURCEW(IDD_SETTINGS), owner, settingsDialog) == -1)
		MessageBoxW(owner, L"設定画面を開けませんでした。", L"NestedSceneBoost", MB_ICONERROR);
}

EXTERN_C __declspec(dllexport) void RegisterPlugin(HOST_APP_TABLE* host) {
	host->register_config_menu(L"NestedSceneBoost", showSettings);
}
