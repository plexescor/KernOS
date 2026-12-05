#pragma once

namespace Utility
{
    template<typename T>
    T&& kmove(T& value)
    {
        return static_cast<T&&>(value);
    }
}
