// Which endpoint a wave device is: programs ask winmm for its name and look for that among the audio devices.
#include <windows.h>
#include <mmsystem.h>
#include <mmddk.h>
#include <mmdeviceapi.h>
#include <stdio.h>

template <typename Handle, typename Ask>
static void names(const char* what, EDataFlow flow, Ask ask, UINT count) {
    printf("%s\n", what);
    DWORD size = 0;
    MMRESULT r = ask(Handle(nullptr), DRV_QUERYFUNCTIONINSTANCEIDSIZE, reinterpret_cast<DWORD_PTR>(&size), 0);
    printf("  size: %u, %s\n", r, size > 40 ? "a name" : "no name");
    wchar_t id[200] = L"";
    r = ask(Handle(nullptr), DRV_QUERYFUNCTIONINSTANCEID, reinterpret_cast<DWORD_PTR>(id), size);
    printf("  name: %u, %s\n", r, (lstrlenW(id) + 1) * sizeof(wchar_t) == size ? "of that size" : "of another size");
    IMMDeviceEnumerator* all = nullptr;
    IMMDevice* device = nullptr;
    IMMEndpoint* end = nullptr;
    EDataFlow is = eAll;
    CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator), reinterpret_cast<void**>(&all));
    HRESULT hr = all ? all->GetDevice(id, &device) : E_FAIL;
    if (device && SUCCEEDED(device->QueryInterface(__uuidof(IMMEndpoint), reinterpret_cast<void**>(&end)))) end->GetDataFlow(&is);
    printf("  the endpoint: %08lx, %s\n", static_cast<unsigned long>(hr), is == flow ? "of this kind" : "of another kind");
    wchar_t cut[200] = L"";
    printf("  room for less: %u\n", ask(Handle(nullptr), DRV_QUERYFUNCTIONINSTANCEID, reinterpret_cast<DWORD_PTR>(cut), size - 2));
    printf("  no room: %u\n", ask(Handle(nullptr), DRV_QUERYFUNCTIONINSTANCEID, 0, size));
    size = 0;
    r = ask(reinterpret_cast<Handle>(static_cast<UINT_PTR>(WAVE_MAPPER)), DRV_QUERYFUNCTIONINSTANCEIDSIZE, reinterpret_cast<DWORD_PTR>(&size), 0);
    printf("  the mapper: %u, %lu\n", r, size);
    r = ask(reinterpret_cast<Handle>(static_cast<UINT_PTR>(count)), DRV_QUERYFUNCTIONINSTANCEIDSIZE, reinterpret_cast<DWORD_PTR>(&size), 0);
    printf("  one that is not there: %u\n", r);
}

int main() {
    setvbuf(stdout, nullptr, _IONBF, 0);
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    names<HWAVEOUT>("play", eRender, waveOutMessage, waveOutGetNumDevs());
    names<HWAVEIN>("record", eCapture, waveInMessage, waveInGetNumDevs());
    WAVEFORMATEX f{WAVE_FORMAT_PCM, 2, 48000, 192000, 4, 16, 0};
    HWAVEOUT h = nullptr;
    MMRESULT opened = waveOutOpen(&h, 0, &f, 0, 0, CALLBACK_NULL);
    DWORD size = 0;
    printf("one that is open: %u, %u\n", opened, waveOutMessage(h, DRV_QUERYFUNCTIONINSTANCEIDSIZE, reinterpret_cast<DWORD_PTR>(&size), 0));
    if (h) waveOutClose(h);
    ExitProcess(0);
}
