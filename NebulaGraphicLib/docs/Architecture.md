# NebulaGraphicLib Refactor Architecture

## Layered structure

- `Engine/Core`: application config, startup defaults, backend selection helpers.
- `Engine/Math`: transform and projection math utilities.
- `Engine/Input`: frame input state model (independent from backend).
- `Engine/Scene`: scene/entity-facing enums and scene-facing data contracts.
- `Engine/Graphics`: renderer + backend abstraction.
- `Game.Runtime`: demo/sandbox composition code only.

## Responsibilities

- Renderer only renders submitted commands/meshes.
- Primitive system only generates reusable mesh data.
- Input system is modeled independently as a state object.
- Scene-facing shape selection is isolated in `SceneTypes`.
- Config parsing and backend runtime reporting moved from demo logic to `Core/AppConfig`.

## Dependency direction

`Game.Runtime -> Engine(Core,Math,Input,Scene,Graphics)`

`Engine/Graphics -> Engine/Graphics/Backends (via IRenderBackend)`

No `Engine/Core` dependency on renderer implementation.

## Old -> New mapping

- `Game.Runtime/Example.cpp` (settings/backend helpers) -> `Engine/Core/AppConfig.h/.cpp`
- `Game.Runtime/Example.cpp` (rotation/projection math) -> `Engine/Math/Transform.h/.cpp`
- Inline input flags -> `Engine/Input/InputState.h`
- Inline shape enum -> `Engine/Scene/SceneTypes.h`

## Backend future-proofing

- Backend selection and reporting are now centralized in `Core/AppConfig`.
- Existing `IRenderBackend` contract remains the extension point for Vulkan/DX/OpenGL implementations.
- Demo code can switch backend without touching renderer internals.
