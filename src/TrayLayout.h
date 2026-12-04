#pragma once

#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.UI.Xaml.Controls.h>
#include <winrt/Windows.UI.Xaml.Media.h>
#include <vector>
#include <algorithm>

namespace {
class TrayGridLayout {
    using WrapGrid = winrt::Windows::UI::Xaml::Controls::WrapGrid;
    using Object = winrt::Windows::Foundation::IInspectable;
    struct SavedGrid {
        winrt::weak_ref<WrapGrid> grid;
        Object width;
        Object columns;
        double appliedWidth = 0;
        int appliedColumns = 0;
        bool written = false;
    };

public:
    TrayGridLayout(FrameworkElement tray, LONG width) : tray_(tray), width_(width) {}
    TrayGridLayout(const TrayGridLayout&) = delete;
    TrayGridLayout& operator=(const TrayGridLayout&) = delete;
    ~TrayGridLayout() { Restore(); }

    void Start() {
        refresh_ = tray_.LayoutUpdated(winrt::auto_revoke, [this](const auto&, const auto&) noexcept {
            try { Refresh(); } catch (...) { failed_ = true; }
        });
        Refresh();
    }

    bool Restore() noexcept {
        refresh_.revoke();
        bool success = true;
        for (auto& saved : grids_) {
            if (!saved.written) continue;
            try {
                if (auto grid = saved.grid.get()) {
                    if (grid.ItemWidth() == saved.appliedWidth) {
                        RestoreValue(grid, WrapGrid::ItemWidthProperty(), saved.width);
                    }
                    if (grid.MaximumRowsOrColumns() == saved.appliedColumns) {
                        RestoreValue(grid, WrapGrid::MaximumRowsOrColumnsProperty(), saved.columns);
                    }
                }
                saved.written = false;
            } catch (...) { success = false; }
        }
        return success;
    }

private:
    static void RestoreValue(const WrapGrid& grid,
                             const winrt::Windows::UI::Xaml::DependencyProperty& property,
                             const Object& value) {
        if (value == winrt::Windows::UI::Xaml::DependencyProperty::UnsetValue()) grid.ClearValue(property);
        else grid.SetValue(property, value);
    }

    void Refresh() {
        if (refreshing_ || failed_) return;
        refreshing_ = true;
        struct Reset { bool& value; ~Reset() { value = false; } } reset{refreshing_};
        unsigned int remaining = 600;
        Visit(tray_, 0, remaining);
    }

    void Visit(const winrt::Windows::UI::Xaml::DependencyObject& object,
               unsigned int depth, unsigned int& remaining) {
        if (!object || !remaining || depth > 24) return;
        --remaining;
        if (auto grid = object.try_as<WrapGrid>()) {
            if (grid.Orientation() == winrt::Windows::UI::Xaml::Controls::Orientation::Horizontal) {
                UpdateGrid(grid);
            }
        }
        const auto count = winrt::Windows::UI::Xaml::Media::VisualTreeHelper::GetChildrenCount(object);
        for (int index = 0; index < count; ++index) {
            Visit(winrt::Windows::UI::Xaml::Media::VisualTreeHelper::GetChild(object, index),
                  depth + 1, remaining);
        }
    }

    void UpdateGrid(const WrapGrid& grid) {
        const auto widthProperty = WrapGrid::ItemWidthProperty();
        const auto columnProperty = WrapGrid::MaximumRowsOrColumnsProperty();
        if (grid.GetBindingExpression(widthProperty) || grid.GetBindingExpression(columnProperty)) return;
        grids_.erase(std::remove_if(grids_.begin(), grids_.end(),
            [](const SavedGrid& saved) { return !saved.grid.get(); }), grids_.end());
        auto found = std::find_if(grids_.begin(), grids_.end(),
            [&](const SavedGrid& saved) { return saved.grid.get() == grid; });
        if (found == grids_.end()) {
            if (grids_.size() == 32) return;
            grids_.push_back({winrt::make_weak(grid), grid.ReadLocalValue(widthProperty),
                              grid.ReadLocalValue(columnProperty)});
            found = std::prev(grids_.end());
        }
        auto& saved = *found;
        if (saved.written && grid.ItemWidth() != saved.appliedWidth) {
            saved.width = grid.ReadLocalValue(widthProperty);
        }
        if (saved.written && grid.MaximumRowsOrColumns() != saved.appliedColumns) {
            saved.columns = grid.ReadLocalValue(columnProperty);
        }
        const auto items = (std::max)(1u, grid.Children().Size());
        // The narrowest preset still fits two 35-DIP cells, above the native
        // 32-DIP icon minimum. Keep the same two-column arrangement across presets.
        const int columns = static_cast<int>((std::min)(items, 2u));
        const double scale = tray_.XamlRoot().RasterizationScale();
        if (!std::isfinite(scale) || scale <= 0) return;
        const double itemWidth = std::floor(width_ * scale / columns) / scale;
        saved.appliedWidth = itemWidth;
        saved.appliedColumns = columns;
        saved.written = true;
        if (grid.MaximumRowsOrColumns() != columns) grid.MaximumRowsOrColumns(columns);
        if (grid.ItemWidth() != itemWidth) grid.ItemWidth(itemWidth);
    }

    FrameworkElement tray_;
    LONG width_;
    bool refreshing_ = false;
    bool failed_ = false;
    std::vector<SavedGrid> grids_;
    winrt::Windows::UI::Xaml::FrameworkElement::LayoutUpdated_revoker refresh_{};
};

}
