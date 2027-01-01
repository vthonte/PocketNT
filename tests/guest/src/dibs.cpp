#include <windows.h>
#include <commctrl.h>
#include <cstdio>
#include <cstring>
#include <initializer_list>
// Bitmaps loaded and copied as DIB sections: a program gets at their pixels through GetObject.
static void show(const char* what, HBITMAP b) {
    if (!b) {
        printf("%s: none, error %lu\n", what, GetLastError());
        return;
    }
    BITMAP m = {};
    DIBSECTION d = {};
    int small = GetObjectW(b, sizeof m, &m), large = GetObjectW(b, sizeof d, &d);
    printf("%s: %ldx%ld, %u bits, line %ld, %s pixels, %s\n", what, m.bmWidth, m.bmHeight, m.bmBitsPixel, m.bmWidthBytes,
           m.bmBits ? "has" : "no", small == sizeof m && large == sizeof d ? "a section" : "a bitmap");
    if (m.bmBits && m.bmBitsPixel >= 24) {
        const BYTE* p = static_cast<const BYTE*>(m.bmBits);
        printf("    first pixel %02x%02x%02x\n", p[2], p[1], p[0]);
    }
}
static void write_bmp(const wchar_t* name, int bpp) {
    const int w = 5, h = 3, line = ((w * bpp + 31) / 32) * 4, n = bpp <= 8 ? 1 << bpp : 0;
    BITMAPFILEHEADER f = {};
    BITMAPINFOHEADER i = {sizeof i, w, h, 1, WORD(bpp), BI_RGB};
    f.bfType = 0x4d42, f.bfOffBits = sizeof f + sizeof i + n * 4, f.bfSize = f.bfOffBits + line * h;
    HANDLE o = CreateFileW(name, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    DWORD got;
    WriteFile(o, &f, sizeof f, &got, nullptr);
    WriteFile(o, &i, sizeof i, &got, nullptr);
    for (int c = 0; c < n; ++c) {
        DWORD rgb = c == 1 ? 0xC0C0C0 : c * 0x010101;
        WriteFile(o, &rgb, 4, &got, nullptr);
    }
    BYTE bits[64];
    memset(bits, 0x11, sizeof bits);
    WriteFile(o, bits, line * h, &got, nullptr);
    CloseHandle(o);
}
int main() {
    wchar_t name[MAX_PATH];
    GetTempPathW(MAX_PATH, name);
    wcscat(name, L"dibs.bmp");
    for (int bpp : {4, 8, 24, 32}) {
        char what[64];
        write_bmp(name, bpp);
        auto load = [&](const char* how, UINT flags) {
            HBITMAP b = static_cast<HBITMAP>(LoadImageW(nullptr, name, IMAGE_BITMAP, 0, 0, LR_LOADFROMFILE | flags));
            sprintf(what, "%d bits, %s", bpp, how);
            show(what, b);
            return b;
        };
        load("loaded", 0);
        load("with mapped colours", LR_CREATEDIBSECTION | LR_LOADMAP3DCOLORS);
        HBITMAP b = load("as a section", LR_CREATEDIBSECTION);
        show("    copied", static_cast<HBITMAP>(CopyImage(b, IMAGE_BITMAP, 0, 0, 0)));
        show("    copied as a section", static_cast<HBITMAP>(CopyImage(b, IMAGE_BITMAP, 0, 0, LR_CREATEDIBSECTION)));
        show("    copied larger", static_cast<HBITMAP>(CopyImage(b, IMAGE_BITMAP, 10, 6, LR_CREATEDIBSECTION)));
    }
    HDC screen = GetDC(nullptr);
    HBITMAP c = CreateCompatibleBitmap(screen, 7, 4);
    show("compatible", c);
    show("    copied as a section", static_cast<HBITMAP>(CopyImage(c, IMAGE_BITMAP, 0, 0, LR_CREATEDIBSECTION)));
    HBITMAP mono = CreateBitmap(7, 4, 1, 1, nullptr);
    show("one bit", mono);
    show("    copied as a section", static_cast<HBITMAP>(CopyImage(mono, IMAGE_BITMAP, 0, 0, LR_CREATEDIBSECTION)));
    // Compatible with a memory DC that has a DIB section: another one with the same colours.
    HDC mem = CreateCompatibleDC(screen);
    show("compatible with an empty memory DC", CreateCompatibleBitmap(mem, 7, 4));
    for (int bpp : {1, 4, 8, 16, 24, 32}) {
        struct {
            BITMAPINFOHEADER h;
            RGBQUAD colors[256];
        } i = {{sizeof i.h, 6, 5, 1, WORD(bpp), BI_RGB}, {}};
        for (int k = 0; k < 256; ++k) i.colors[k] = {BYTE(k), BYTE(255 - k), BYTE(k ^ 0x55), 0};
        void* bits = nullptr;
        HBITMAP from = CreateDIBSection(mem, reinterpret_cast<BITMAPINFO*>(&i), DIB_RGB_COLORS, &bits, nullptr, 0);
        HGDIOBJ old = SelectObject(mem, from);
        HBITMAP to = CreateCompatibleBitmap(mem, 7, 4);
        char what[64];
        sprintf(what, "compatible with a section of %d bits", bpp);
        show(what, to);
        SelectObject(mem, to);
        RGBQUAD t[256] = {};
        UINT n = GetDIBColorTable(mem, 0, 256, t);
        printf("    %u colours, %s\n", n, !memcmp(t, i.colors, n * 4) ? "the same" : "others");
        SelectObject(mem, old);
    }
    // One column of 128 large pictures, as an image list has it, of every kind there is.
    {
        BITMAPINFOHEADER i = {sizeof i, 144, 144 * 128, 1, 32, BI_RGB};
        void* bits = nullptr;
        HDC screen = GetDC(nullptr);
        HBITMAP tall[4] = {CreateBitmap(144, 144 * 128, 1, 1, nullptr), CreateCompatibleBitmap(screen, 144, 144 * 128),
                           CreateDIBSection(mem, reinterpret_cast<BITMAPINFO*>(&i), DIB_RGB_COLORS, &bits, nullptr, 0),
                           CreateDIBitmap(screen, &i, 0, nullptr, nullptr, 0)};
        for (HBITMAP b : tall) {
            HGDIOBJ old = SelectObject(mem, b);
            PatBlt(mem, 0, 0, 144, 144 * 128, BLACKNESS);
            SetPixel(mem, 143, 144 * 128 - 1, RGB(255, 255, 255));
            HDC to = CreateCompatibleDC(mem);
            HBITMAP small = CreateCompatibleBitmap(screen, 144, 144);
            HGDIOBJ old2 = SelectObject(to, small);
            BitBlt(to, 0, 0, 144, 144, mem, 0, 144 * 127, SRCCOPY);
            printf("tall: %s, its last pixel %06lx, the one before %06lx\n", b ? "made" : "none", GetPixel(to, 143, 143), GetPixel(to, 142, 143));
            SelectObject(to, old2), DeleteDC(to), DeleteObject(small), SelectObject(mem, old), DeleteObject(b);
        }
        ReleaseDC(nullptr, screen);
        HIMAGELIST list = ImageList_Create(144, 144, ILC_COLOR32 | ILC_MASK, 128, 1);
        printf("a list of 144: %s\n", list ? "made" : "none");
        ImageList_Destroy(list);
    }
    DeleteFileW(name);
}
