#include "IndexBuffer.h"
#include "Renderer.h"

IndexBuffer::IndexBuffer(const void* data, unsigned int size)
{
	//Size default olarak data boyutunu alýr, ama biz burada kullanmayacaðýz, çünkü data zaten pointer olarak geliyor ve sizeof(data) ile boyutunu alamayýz. Bu yüzden size parametresini kullanarak buffer data boyutunu belirtiyoruz.
	GlCall(glGenBuffers(1, &m_RendererID));
	GlCall(glBindBuffer(GL_ARRAY_BUFFER, m_RendererID));
	GlCall(glBufferData(GL_ARRAY_BUFFER, sizeof(data), data, GL_STATIC_DRAW));
}

IndexBuffer::~IndexBuffer()
{
	GlCall(glDeleteBuffers(1, &m_RendererID));
}

inline void IndexBuffer::Bind()
{
	GlCall(glBindBuffer(GL_ARRAY_BUFFER, m_RendererID));
}

inline void IndexBuffer::Unbind()
{
	GlCall(glBindBuffer(GL_ARRAY_BUFFER, 0));
}
