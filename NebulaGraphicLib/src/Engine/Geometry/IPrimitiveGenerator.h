#pragma once

#include "PrimitiveData.h"

#include <string>

namespace Nebula::Geometry
{
    class IPrimitiveGenerator
    {
    public:
        virtual ~IPrimitiveGenerator() = default;

        virtual std::string Name() const = 0;
        virtual PrimitiveData Generate() const = 0;
    };
}
