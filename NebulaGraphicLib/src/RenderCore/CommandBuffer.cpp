#include "CommandBuffer.h"

#include <utility>

namespace Nebula
{
    void CommandBuffer::Add(DrawCommand command)
    {
        m_commands.emplace_back(std::move(command));
    }

    void CommandBuffer::Clear()
    {
        m_commands.clear();
    }

    const std::vector<DrawCommand>& CommandBuffer::GetCommands() const
    {
        return m_commands;
    }

    bool CommandBuffer::IsEmpty() const
    {
        return m_commands.empty();
    }
}
