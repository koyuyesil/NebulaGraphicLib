# Nebula Graphic Lib Rendering Skeleton

This project is intentionally small: it demonstrates a cross-API architecture without building a render graph, ECS, frame allocator, or platform window layer.

## Layers

1. **Application layer** (`src/Application`)
   - Owns the platform window/context.
   - Chooses the backend.
   - Creates resource-level engine objects and submits work.

2. **Renderer API / engine interface** (`src/Renderer`)
   - Public API used by the application.
   - Exposes `Mesh`, `Texture`, `Shader`, `Material`, and `Renderer::Submit(mesh, material)`.
   - Does not expose raw OpenGL or DirectX objects.

3. **Render Core / command system** (`src/RenderCore`)
   - Stores resource-level `DrawCommand` objects in `CommandBuffer`.
   - Commands are recorded first and executed later by the backend.

4. **Backend layer** (`src/Backends`)
   - `OpenGLBackend` consumes GLSL shaders and translates draw commands to OpenGL draw calls.
   - `DirectX11Backend` consumes HLSL shaders and translates draw commands to DirectX 11 draw calls.

## Submission Flow

```cpp
renderer.Submit(mesh, material); // records a DrawCommand
renderer.Flush();                // backend converts queued commands into API draw calls
```

The engine abstracts at the GPU resource level. It does not provide one-to-one wrappers for `glBindBuffer`, `ID3D11Device`, or similar raw API calls.

## Shader Separation

- OpenGL shaders use `ShaderLanguage::GLSL` and are accepted only by `OpenGLBackend`.
- DirectX 11 shaders use `ShaderLanguage::HLSL` and are accepted only by `DirectX11Backend`.

This prevents accidental sharing of backend-specific shader source across APIs.
