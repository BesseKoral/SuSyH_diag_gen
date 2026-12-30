#pragma once

#include <string>

#include "../core/entities.h"

namespace dg::io {

struct SerializeOptions {
    // В боевом выводе для хост-программы qgraf_id НЕ печатается (false).
    // Включается только для трассировки и отладки спариваний ([1], [-3] и т.д.).
    bool include_qgraf_id{false};
};

class Serializer {
public:
    [[nodiscard]] static std::string to_string(
        const core::Component& component,
        SerializeOptions options = {}
    );

    [[nodiscard]] static std::string to_string(
        const core::Expression& expression,
        SerializeOptions options = {}
    );

    [[nodiscard]] static std::string to_string(
        const core::Theory& theory,
        SerializeOptions options = {}
    );
};

} // namespace dg::io
