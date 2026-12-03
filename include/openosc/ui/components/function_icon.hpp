#pragma once
#include "lvgl.h"
#include "openosc/measurement/dmm/function.hpp"

namespace openosc::ui {
// The decoded function's sign on the DMM's function row (FunctionSymbols at the row's height, bare:
// the unit beside it names the quantity); unknown functions draw a question mark. Over a dangerous
// voltage (GitHub #327) the high-voltage sign follows it (FunctionSymbols::bolt).
class FunctionIcon {
public:
    static constexpr int Width = 56, Height = 26;
    static constexpr int BoltGap = 6; // Between the sign's ink and the bolt.
    lv_obj_t *create(lv_obj_t *parent);
    void show(dmm::Function function, bool beeper, uint32_t color);
    void warning(bool shown, uint32_t color);
    void visible(bool value) { if (object_) lv_obj_set_hidden(object_, !value); }
    void place(int x, int y) { if (object_) lv_obj_set_pos(object_, x, y); }
    lv_obj_t *object() const { return object_; }
    dmm::Function function() const { return function_; }
    bool beeper() const { return beeper_; }
    // The ink's width from the object's left: the sign (at most Width), and the bolt when it shows.
    int ink() const;

private:
    static void draw(lv_event_t *event);
    int sign() const; // The sign's own ink, at most Width.
    lv_obj_t *object_ = nullptr;
    dmm::Function function_ = dmm::Function::Unknown;
    bool beeper_ = false, warning_ = false;
    uint32_t color_ = 0xffffff, warningColor_ = 0xffffff;
};
} // namespace openosc::ui
