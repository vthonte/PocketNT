// Menus as the kernel keeps them (menu.cpp), for the code that follows them (popup.cpp).
#pragma once
#include "window.hpp"

namespace pn::win32k {

constexpr u32 MFT_BITMAP = 0x4, MFT_MENUBARBREAK = 0x20, MFT_MENUBREAK = 0x40, MFT_OWNERDRAW = 0x100,
              MFT_RADIOCHECK = 0x200, MFT_SEPARATOR = 0x800, MFS_GRAYED = 0x3, MFS_CHECKED = 0x8, MFS_HILITE = 0x80,
              MFS_DEFAULT = 0x1000;

struct MenuItem {
    u32 type = 0, state = 0, id = 0;
    u64 sub = 0;  // HMENU
    sstring text;
    u64 data = 0, bmp = 0, checked = 0, unchecked = 0;
    Rect rc;  // relative to the window that shows it
    bool measured = false;
    i32 cx = 0, cy = 0;  // what the owner measured
    bool separator() const { return (type & MFT_SEPARATOR) != 0; }
    bool owner_drawn() const { return (type & MFT_OWNERDRAW) || bmp == ~0ull; }
};

struct Menu {
    u64 h = 0, obj = 0;
    u32 pid = 0;
    bool popup = false;
    svector<MenuItem> items;
    u64 rg = 0;  // ITEM array user32 reads
    svector<u64> strings;
    u32 style = 0;  // MNS_*
    u64 data = 0, brush = 0;
    i32 hot = -1;     // the selected item of a menu bar in use
    u64 system = 0;   // the window whose system menu this is
};

Menu* menu_of(u64 h);
u64 create_menu(u32 tid, bool popup);
void menu_publish(Menu* m);  // rewrites what user32 reads
MenuItem* find_menu_item(Menu* m, u32 item, bool by_pos, Menu** owner = nullptr, size_t* index = nullptr, int depth = 0);
void destroy_menu(u64 h);
void menus_gone(u32 pid);
bool wants_dark_menus(Call& c);  // whether the calling program is to have them (theme.cpp)
// The label without the accelerator marks; mark: the underlined character's index, or -1.
std::u16string item_label(const MenuItem& x, int* mark = nullptr);
char16_t item_mnemonic(const MenuItem& x);  // upper case, or 0
// Lays out the bar's items; relative to the window.
// The ground of a menu in the brush that the program gave it, if it did, and what is seen on it; otherwise nothing is painted.
bool menu_ground(Painter& p, const Menu& m, const Rect& r, u32& ink, u32& gray, u32& hot);
void menu_bar_layout(Window* w, Menu* m, i32 left, i32 top, i32 right);
Rect menu_bar_rect(Window* w);  // screen coordinates

}  // namespace pn::win32k
