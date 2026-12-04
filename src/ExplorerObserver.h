#pragma once

#include <roapi.h>
#undef GetCurrentTime
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.UI.Core.h>
#include <winrt/Windows.UI.Xaml.h>
#include <wrl/implements.h>

#include <cmath>
#include <limits>
#include <memory>
#include <utility>

namespace {
using Microsoft::WRL::ComPtr;
using winrt::Windows::UI::Xaml::FrameworkElement;

}

#include "NativeWidth.h"

namespace {

}

#include "WidthController.h"

namespace {
class FrameObserver final : public Microsoft::WRL::RuntimeClass<
    Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>,
    Microsoft::WRL::ChainInterfaces<IVisualTreeServiceCallback2, IVisualTreeServiceCallback>> {
public:
    HRESULT RuntimeClassInitialize(const ComPtr<IXamlDiagnostics>& diagnostics) noexcept {
        diagnostics_ = diagnostics;
        observed_.attach(CreateEventW(nullptr, TRUE, FALSE, nullptr));
        return observed_ ? S_OK : HRESULT_FROM_WIN32(GetLastError());
    }

    HRESULT STDMETHODCALLTYPE OnVisualTreeChange(
        ParentChildRelation, VisualElement element, VisualMutationType mutation) noexcept override {
        if (mutation != Add || !element.Type) {
            return S_OK;
        }
        const bool taskbarFrame = std::wcscmp(element.Type, L"Taskbar.TaskbarFrame") == 0;
        const bool trayFrame = std::wcscmp(element.Type, L"SystemTray.SystemTrayFrame") == 0;
        if (!taskbarFrame && !trayFrame) return S_OK;

        try {
            winrt::Windows::Foundation::IInspectable object;
            winrt::check_hresult(diagnostics_->GetIInspectableFromHandle(
                element.Handle, reinterpret_cast<IInspectable**>(winrt::put_abi(object))));
            auto frame = object.as<FrameworkElement>();
            ComPtr<FrameObserver> keepAlive(this);
            frame.Dispatcher().RunAsync(winrt::Windows::UI::Core::CoreDispatcherPriority::Normal,
                                        [keepAlive, frame, taskbarFrame] {
                keepAlive->RememberFrame(frame, taskbarFrame);
            });
        } catch (...) {
            // Unrecognized elements never produce a qualified controller.
        }
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE OnElementStateChanged(
        InstanceHandle, VisualElementState, LPCWSTR) noexcept override {
        return S_OK;
    }

    bool WaitForFrame() const noexcept {
        return WaitForSingleObject(observed_.get(), 4000) == WAIT_OBJECT_0;
    }

private:
    void RememberFrame(const FrameworkElement& element, bool taskbarFrame) noexcept {
        DWORD owner = 0;
        HWND bar = FindWindowW(L"Shell_TrayWnd", nullptr);
        if (GetWindowThreadProcessId(bar, &owner) != GetCurrentThreadId() ||
            owner != GetCurrentProcessId() || accepted_) return;

        try {
            if (!layout_.count) {
                if (!ReadTaskbarGeometry(bar, owner, layout_)) return;
                for (size_t index = 0; index < layout_.count; ++index) {
                    if (layout_.bars[index].thread != GetCurrentThreadId()) {
                        accepted_ = true;
                        SetEvent(observed_.get());
                        return;
                    }
                }
            }

            const auto root = element.XamlRoot();
            if (!root) return;
            size_t index = 0;
            while (index < foundPairs_ && pairs_[index].root != root) ++index;
            if (index == foundPairs_) {
                if (foundPairs_ == layout_.count) return;
                pairs_[index].root = root;
                ++foundPairs_;
            }
            auto& property = taskbarFrame ? pairs_[index].frame : pairs_[index].tray;
            if (!property) property = element;

            if (foundPairs_ != layout_.count) return;
            for (size_t pair = 0; pair < foundPairs_; ++pair) {
                if (!pairs_[pair].frame || !pairs_[pair].tray) return;
            }
            accepted_ = true;
            StartWidthController(layout_, std::move(pairs_));
            SetEvent(observed_.get());
        } catch (...) {
            // An unrecognized XAML root must not create a partially qualified controller.
        }
    }

    ComPtr<IXamlDiagnostics> diagnostics_;
    winrt::handle observed_;
    TaskbarGeometry layout_{};
    GuestTaskbarPairs pairs_{};
    size_t foundPairs_ = 0;
    bool accepted_ = false; // Accessed only from the primary taskbar UI thread.
};

void CALLBACK ObserveGuestTaskbar(PTP_CALLBACK_INSTANCE, void* context) noexcept {
    ComPtr<IAgileReference> reference;
    reference.Attach(static_cast<IAgileReference*>(context));
    const HRESULT apartment = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (FAILED(apartment)) return;

    {
        ComPtr<IVisualTreeService3> tree;
        ComPtr<IXamlDiagnostics> diagnostics;
        ComPtr<FrameObserver> observer;
        HRESULT result = reference->Resolve(IID_PPV_ARGS(&tree));
        if (SUCCEEDED(result)) result = tree.As(&diagnostics);
        if (SUCCEEDED(result)) result = Microsoft::WRL::MakeAndInitialize<FrameObserver>(&observer, diagnostics);
        if (SUCCEEDED(result)) result = tree->AdviseVisualTreeChange(observer.Get());

        if (SUCCEEDED(result)) {
            observer->WaitForFrame();
            tree->UnadviseVisualTreeChange(observer.Get());
        }
    }
    reference.Reset();
    CoUninitialize();
}

HRESULT StartExplorerObserver(IUnknown* site) noexcept {
    // Keep callbacks valid until the current Explorer process exits.
    static int moduleAnchor;
    HMODULE module = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
                            reinterpret_cast<PCWSTR>(&moduleAnchor), &module)) {
        return HRESULT_FROM_WIN32(GetLastError());
    }

    ComPtr<IVisualTreeService3> tree;
    HRESULT result = site->QueryInterface(IID_PPV_ARGS(&tree));
    if (FAILED(result)) return result;
    ComPtr<IAgileReference> reference;
    result = RoGetAgileReference(AGILEREFERENCE_DEFAULT, __uuidof(IVisualTreeService3),
                                 tree.Get(), &reference);
    if (FAILED(result)) return result;
    if (!TrySubmitThreadpoolCallback(ObserveGuestTaskbar, reference.Get(), nullptr)) {
        return HRESULT_FROM_WIN32(GetLastError());
    }
    static_cast<void>(reference.Detach());
    return S_OK;
}
}
