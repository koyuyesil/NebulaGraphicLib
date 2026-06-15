#include "VertexArray.h"
#include "Renderer.h"
#include "VertexBufferLayout.h"
#include <cstdint>

VertexArray::VertexArray()
{
	GlCall(glGenVertexArrays(1, &m_RendererID));
	GlCall(glBindVertexArray(m_RendererID));
}

VertexArray::~VertexArray()
{
	GlCall(glDeleteVertexArrays(1, &m_RendererID));
}

void VertexArray::AddBuffer(const VertexBuffer& vb, const VertexBufferLayout& layout)
{
	Bind();
	vb.Bind();
	const auto& elements = layout.GetElements();
	//std::size_t offset = 0; //64 bitlik bir adresleme yapısı için uintptr_t kullanmak daha güvenli olabilir
	unsigned int offset= 0;
	for (unsigned int i = 0; i < elements.size(); i++)
	{
		const auto& element = elements[i];
		GlCall(glVertexAttribPointer(i, element.count, element.type,
			element.normalized, layout.GetStride(), (const void*)offset));//warning C4312
		//element.normalized, layout.GetStride(), reinterpret_cast<const void*>(static_cast<std::uintptr_t>(offset)))); //reinterpret_cast ile uintptr_t kullanarak offset'i güvenli bir şekilde dönüştürebilirsiniz
			
		GlCall(glEnableVertexAttribArray(i));
		offset += element.count * VertexBufferElement::GetSizeOfType(element.type);
	}
}

void VertexArray::Bind() const
{
	GlCall(glBindVertexArray(m_RendererID));
}

void VertexArray::Unbind() const
{
	GlCall(glBindVertexArray(0));
}
