#include "VertexBuffer.h"
#include "Renderer.h"

VertexBuffer::VertexBuffer(const void* data, unsigned int size)
{
	//Size default olarak data boyutunu alýr, ama biz burada kullanmayacaðýz, çünkü data zaten pointer olarak geliyor ve sizeof(data) ile boyutunu alamayýz. Bu yüzden size parametresini kullanarak buffer data boyutunu belirtiyoruz.
	GlCall(glGenBuffers(1, &m_RendererID));
	GlCall(glBindBuffer(GL_ARRAY_BUFFER, m_RendererID));
	GlCall(glBufferData(GL_ARRAY_BUFFER, sizeof(data), data, GL_STATIC_DRAW));
}

VertexBuffer::~VertexBuffer()
{
	GlCall(glDeleteBuffers(1, &m_RendererID));
}

inline void VertexBuffer::Bind() const	
{
	GlCall(glBindBuffer(GL_ARRAY_BUFFER, m_RendererID));
}

inline void VertexBuffer::Unbind() const
{
	GlCall(glBindBuffer(GL_ARRAY_BUFFER, 0));
}
