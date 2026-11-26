#ifndef JUAN_TYPES_H
#define JUAN_TYPES_H

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>
#include <memory>
#include <string>
namespace juan {
using s8        = std::int8_t;
using u8        = std::uint8_t;
using u32 = std::uint32_t;
using s64       = std::int64_t;
using timestamp = s64;
using str       = std::string;
template <typename T, typename A = std::allocator<T>>
using vec                       = std::vector<T, A>;
template <typename T> using opt = std::optional<T>;
using path                      = std::filesystem::path;
using std::shared_ptr;
using str_vw = std::string_view;

struct ClienteTCP {

    std::string entrada;

    std::string salida;

    bool cerrarDespuesDeEnviar = false;

    bool protocoloValidado = false;
};
} // namespace juan
#endif /* ifndef JUAN_TYPES_H */
