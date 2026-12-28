#pragma once

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <optional>
#include <span>

namespace netbell {

// Bytes that can be read piece by piece, wherever they are.
class Source {
public:
    virtual ~Source() = default;
    virtual std::size_t size() const = 0;

    // Fills the whole buffer, or returns false.
    bool read(std::size_t offset, std::span<std::uint8_t> buffer) const {
        return offset <= size() && buffer.size() <= size() - offset && do_read(offset, buffer);
    }
    std::optional<std::uint32_t> read_number(std::size_t offset) const;  // 32 bits, lowest byte first

private:
    virtual bool do_read(std::size_t offset, std::span<std::uint8_t> buffer) const = 0;
};

// Memory for a whole file. It comes from malloc(), because that can fail without ending the firmware.
class Bytes {
public:
    Bytes() = default;
    explicit Bytes(std::size_t size) : data_(static_cast<std::uint8_t *>(std::malloc(size))), size_(data_ ? size : 0) {}

    std::span<std::uint8_t> span() { return {data_.get(), size_}; }
    std::span<const std::uint8_t> span() const { return {data_.get(), size_}; }
    bool empty() const { return size_ == 0; }

private:
    struct Free {
        void operator()(std::uint8_t *data) const { std::free(data); }
    };
    std::unique_ptr<std::uint8_t[], Free> data_;
    std::size_t size_ = 0;
};

class MemorySource : public Source {
public:
    explicit MemorySource(std::span<const std::uint8_t> bytes) : bytes_(bytes) {}
    std::size_t size() const override { return bytes_.size(); }

private:
    bool do_read(std::size_t offset, std::span<std::uint8_t> buffer) const override;
    std::span<const std::uint8_t> bytes_;
};

}  // namespace netbell
