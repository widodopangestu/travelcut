#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>

namespace tc {

// Machine facts that `doctor` needs; injectable so checks can be tested with fake values.
class ISystemProbe {
public:
    ISystemProbe() = default;
    virtual ~ISystemProbe() = default;
    ISystemProbe(const ISystemProbe&) = delete;
    ISystemProbe& operator=(const ISystemProbe&) = delete;
    ISystemProbe(ISystemProbe&&) = delete;
    ISystemProbe& operator=(ISystemProbe&&) = delete;

    [[nodiscard]] virtual std::optional<std::uint64_t> total_ram_bytes() const = 0;
    [[nodiscard]] virtual std::optional<std::uint64_t> free_disk_bytes(const std::filesystem::path& path) const = 0;
};

class SystemProbe final : public ISystemProbe {
public:
    [[nodiscard]] std::optional<std::uint64_t> total_ram_bytes() const override;
    [[nodiscard]] std::optional<std::uint64_t> free_disk_bytes(const std::filesystem::path& path) const override;
};

}  // namespace tc
