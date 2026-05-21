#pragma once

#include "DrawCommand.h"

#include <vector>

namespace Nebula
{
    class CommandBuffer
    {
    public:
        void Add(DrawCommand command);
        void Clear();
        const std::vector<DrawCommand>& GetCommands() const;
        bool IsEmpty() const;

    private:
        std::vector<DrawCommand> m_commands;
    };
}
