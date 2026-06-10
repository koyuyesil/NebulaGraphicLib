#pragma once

#include <GL/glew.h>
#include "VertexArray.h"
#include "IndexBuffer.h"
#include "Shader.h"

// Taþýnabilir COUNT makrosu
#ifdef _MSC_VER
	// MSVC: Derleyicinin güvenli versiyonunu kullan
#define COUNT(x) _countof(x)
#define ASSERT(x) if(!(x)) __debugbreak();
#define GlCall(x) GLClearError();\
	x;\
	ASSERT(GLLogCall(#x,__FILE__,__LINE__))
#else
	// Diðer derleyiciler (GCC, Clang, MinGW): Standart yöntem
#define COUNT(x) (sizeof(x) / sizeof((x)[0]))
//#define ASSERT(x) if(!(x)) __debugbreak();
#endif



void GLClearError();

bool GLLogCall();

bool GLLogCall(const char* function, const char* file, int line);

class Renderer
{
public:

	void Clear() const;
	void Draw(const VertexArray& va, const IndexBuffer& ib, const Shader& shader) const;

};

