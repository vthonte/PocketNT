# Vulkan for Windows programs

Programs that draw with Vulkan themselves, such as games and emulators, draw with the phone's GPU since 0.6.0: those for ARM64, x64
and x86. The driver is there by itself and nothing has to be turned on ([#132](https://github.com/everettjf/PocketNT/issues/132)).

## How a call gets to the GPU

A Windows program cannot load the host's Vulkan. So there are two halves, which share memory:

```text
program -> vulkan-1.dll -> pntvk.dll  ==shared memory==>  pntvk -> the host's Vulkan
```

- **`pntvk.dll`** (`driver/vulkan/guest.cpp`) is the driver that Khronos' loader, `vulkan-1.dll`, finds through `pntvk.json`. Only
  that loader is not ours: programs bring it, or it comes with Windows. `pntvk64.dll` is for x64 programs, `pntvk32.dll` for x86.
- **`pntvk`** (`driver/vulkan/host.cpp`) has the host's Vulkan. One runs for each program that uses it and ends with it, so what a
  program does wrong stays its own, and all it leaves behind is freed.
- **The kernel** (`kernel/src/win32k/vulkan.cpp`) starts `pntvk`, maps the GPU's memory into the program, and brings finished
  images to the program's window.

The shared memory has 16 channels (`driver/vulkan/protocol.hpp`). A thread takes one, writes its call there and waits for the answer
in the same place, so one that compiles a shader for a second does not hold up the others. The commands of a command buffer stay on
the Windows side until it is complete, and go over at once.

## What is generated

Vulkan has hundreds of calls and structures. The code that carries them is written by `driver/vulkan/generate.py` from `vk.xml`,
Khronos' description of Vulkan, and is in the repository under `driver/vulkan/gen/`. Numbers, sizes and handles have the same form for
32-bit programs as for 64-bit ones (`coder.hpp`). To add an extension, add its name to `EXTENSIONS` in `generate.py` and run it.
What needs more than carrying is by hand in `guest.cpp` and `host.cpp`: memory, command buffers, windows.

## What there is

- Vulkan 1.3, or what the GPU's driver has if that is less, with its features and limits.
- The extensions in `generate.py`, each only if the GPU's driver has it, and windows (`VK_KHR_win32_surface`, `VK_KHR_swapchain`).
- Pipelines that PowerVR's driver refuses are tried again with their shaders in other words (`driver/common/spirv.hpp`).

## What there is not

- Sharing memory or semaphores with other programs or with Direct3D, video, ray tracing.
- Vulkan on a Mac.

## Looking into it

`pntvk --probe` says which GPU there is. The variables are in [development.md](development.md): `POCKETNT_VK_DIAG=1` tells what was found
and which calls fail. The tests are `vk_smoke`, `vk_objects` and `vk_draw`.
