# DX12 Lab 4

Rotating cube with Phong lighting on DirectX 12 (based on Frank Luna's framework).

## Build

Open the folder in Visual Studio 2022 (Open → Folder, CMake is picked up
automatically) and run `dx12-lab4`, or from a Developer Command Prompt:

```
cmake -B build
cmake --build build --config Debug
build\Debug\dx12-lab4.exe
```

Shaders are compiled at runtime from `Shaders/`, which is copied next to the exe
on every build.

## Controls

- Left mouse drag: orbit the camera
- Right mouse drag: zoom
- Esc: quit

## Layout

```
src/BoxApp.cpp      application: cube geometry, root signature, PSO, drawing
src/Common/         framework: window, device, swap chain, timer, helpers
Shaders/color.hlsl  vertex + pixel shader
```
