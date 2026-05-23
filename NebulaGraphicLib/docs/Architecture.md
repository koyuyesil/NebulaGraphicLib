# Nebula Graphic Lib - Refactored Architecture

## Layered structure

- `src/Engine/Graphics/*`: low-level backend and render resources (existing API preserved).
- `src/Engine/Renderer/*`: frame pipeline orchestration (`BeginFrame -> Queue -> Draw -> EndFrame`).
- `src/Engine/Geometry/*`: reusable primitive generation and mesh conversion.
- `src/Game.Runtime/*`: demo/sandbox application code and controls.

## Dependency direction

`Game.Runtime` -> `Engine/Renderer` -> `Engine/Graphics`

`Game.Runtime` -> `Engine/Geometry` -> `Engine/Graphics/Renderer/Resources`

No graphics backend depends on game/demo code.

## Scene/System roadmap

The folder scaffolding is now prepared for future modules:

- `Engine/Scene`: entity/component + transform propagation.
- `Engine/Core`: app lifecycle, logger, config, time.
- `Engine/Input`: platform independent keyboard/mouse abstraction.
- `Engine/Resources`: mesh/texture caches and centralized ownership.

## Primitive system

`PrimitiveFactory` centralizes reusable primitive mesh data generation and mesh conversion:

- Icosahedron
- UV sphere
- Cube sphere (mapped to UV sphere as baseline)
- Fibonacci distribution (point cloud)

Extensible through `IPrimitiveGenerator` without modifying render code.

## Backend abstraction readiness

`Renderer` already consumes `IRenderBackend` (OpenGL/DirectX11). With this refactor, render pass orchestration moved to `RenderPipeline`, so future Vulkan/DX12 backends only need to implement `IRenderBackend` while scene/game loops stay unchanged.
