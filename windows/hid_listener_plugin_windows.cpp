#include "include/hid_listener/hid_listener_plugin_windows.h"

#include <hid_listener_windows.h>
#include <flutter/plugin_registrar_windows.h>
#include <dart-sdk/include/dart_native_api.h>
#include <dart-sdk/include/dart_api_dl.h>

#include <future>
#include <mutex>
#include <thread>
#include "hid_listener_plugin.h"

static thread_local Dart_Port listenerPort = 0;

template <typename Event>
static void NotifyDart(Event* work) {
	const intptr_t workAddr = reinterpret_cast<intptr_t>(work);

	Dart_CObject cObject;
	cObject.type = Dart_CObject_kInt64;
	cObject.value.as_int64 = workAddr;

	if (!Dart_PostCObject_DL(listenerPort, &cObject)) delete work;
}

static LRESULT CALLBACK KeyboardProc(int nCode, WPARAM wParam, LPARAM lParam) {
	if (nCode < 0) return CallNextHookEx(NULL, nCode, wParam, lParam);

	WindowsKeyboardEventType eventType = WindowsKeyboardEventType::WKE_KeyDown;

	if (wParam == WM_SYSKEYUP || wParam == WM_KEYUP) {
		eventType = WindowsKeyboardEventType::WKE_KeyUp;
	}

	KBDLLHOOKSTRUCT* info = reinterpret_cast<KBDLLHOOKSTRUCT*>(lParam);

	WindowsKeyboardEvent* keyboardEvent = new WindowsKeyboardEvent;
	keyboardEvent->eventType = eventType;
	keyboardEvent->vkCode = info->vkCode;
	keyboardEvent->scanCode = info->scanCode;

	NotifyDart(keyboardEvent);

	return CallNextHookEx(NULL, nCode, wParam, lParam);
}

static LRESULT CALLBACK MouseProc(int nCode, WPARAM wParam, LPARAM lParam) {
	if (nCode < 0)
		return CallNextHookEx(NULL, nCode, wParam, lParam);

	MouseEventType eventType = MouseEventType::LeftButtonDown;

	if (wParam == WM_LBUTTONDOWN) {
		eventType = MouseEventType::LeftButtonDown;
	} else if (wParam == WM_LBUTTONUP) {
		eventType = MouseEventType::LeftButtonUp;
	} else if (wParam == WM_RBUTTONDOWN) {
		eventType = MouseEventType::RightButtonDown;
	} else if (wParam == WM_RBUTTONUP) {
		eventType = MouseEventType::RightButtonUp;
	} else if (wParam == WM_MOUSEMOVE) {
		eventType = MouseEventType::MouseMove;
	} else if (wParam == WM_MOUSEWHEEL) {
		eventType = MouseEventType::MouseWheel;
	} else if (wParam == WM_MOUSEHWHEEL) {
		eventType = MouseEventType::MouseHorizontalWheel;
	}

	MSLLHOOKSTRUCT* info = reinterpret_cast<MSLLHOOKSTRUCT*>(lParam);

	MouseEvent *mouseEvent = new MouseEvent;
	mouseEvent->eventType = eventType;
	mouseEvent->x = (double)info->pt.x;
	mouseEvent->y = (double)info->pt.y;
	mouseEvent->wheelDelta = HIWORD(info->mouseData);

	NotifyDart(mouseEvent);

	return CallNextHookEx(NULL, nCode, wParam, lParam);
}

namespace {

// 每种设备只在有订阅时启动消息循环，避免 Flutter 主线程繁忙时阻塞系统输入
class HookThread {
public:
	bool Start(int type, HOOKPROC callback, Dart_Port port) {
		Stop();
		if (!port) return true;
		if (!Dart_PostCObject_DL) return false;

		stop_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
		if (!stop_) return false;
		try {
			std::promise<bool> ready;
			auto installed = ready.get_future();
			thread_ = std::thread([this, type, callback, port, ready = std::move(ready)]() mutable {
				// 在公布注册成功前先建立线程消息队列
				MSG message;
				PeekMessageW(&message, nullptr, 0, 0, PM_NOREMOVE);
				listenerPort = port;
				HHOOK hook = SetWindowsHookExW(type, callback, nullptr, 0);
				ready.set_value(hook != nullptr);
				if (!hook) return;

				// 低级钩子通过发送消息调用，PeekMessage 负责分派这些回调
				while (MsgWaitForMultipleObjectsEx(1, &stop_, INFINITE, QS_ALLINPUT,
				                                   MWMO_INPUTAVAILABLE) == WAIT_OBJECT_0 + 1) {
					PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE);
				}
				UnhookWindowsHookEx(hook);
			});
			if (installed.get()) return true;
		} catch (const std::exception&) {
			// 线程启动失败时通过 FFI 返回注册失败
		}
		Stop();
		return false;
	}

	void Stop() {
		if (!stop_) return;
		SetEvent(stop_);
		if (thread_.joinable()) thread_.join();
		CloseHandle(stop_);
		stop_ = nullptr;
	}

private:
	HANDLE stop_ = nullptr;
	std::thread thread_;
};

std::mutex listenerMutex;
HookThread keyboard;
HookThread mouse;

}  // namespace

HidListener* HidListener::listenerInstance = nullptr;

HidListener::HidListener() {
	std::lock_guard<std::mutex> lock(listenerMutex);
	listenerInstance = this;
}

HidListener::~HidListener() {
	std::lock_guard<std::mutex> lock(listenerMutex);
	keyboard.Stop();
	mouse.Stop();
	listenerInstance = nullptr;
}

bool SetKeyboardListener(Dart_Port port) {
	std::lock_guard<std::mutex> lock(listenerMutex);
	return HidListener::Get() && keyboard.Start(WH_KEYBOARD_LL, KeyboardProc, port);
}

bool SetMouseListener(Dart_Port port) {
	std::lock_guard<std::mutex> lock(listenerMutex);
	return HidListener::Get() && mouse.Start(WH_MOUSE_LL, MouseProc, port);
}

void InitializeDartAPI(void* data) {
	std::lock_guard<std::mutex> lock(listenerMutex);
	if (!Dart_PostCObject_DL) Dart_InitializeApiDL(data);
}

bool InitializeListeners() {
	std::lock_guard<std::mutex> lock(listenerMutex);
	return HidListener::Get() && Dart_PostCObject_DL;
}

void HidListenerPluginWindowsRegisterWithRegistrar(
	FlutterDesktopPluginRegistrarRef registrar) {
	hid_listener::HidListenerPlugin::RegisterWithRegistrar(
		flutter::PluginRegistrarManager::GetInstance()
		->GetRegistrar<flutter::PluginRegistrarWindows>(registrar));
}
